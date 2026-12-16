#include "pram.h"
#include "pram_store.h"
#include "framework.h"
#include "message.h"
#include "app_dma.h"
#include <string.h>

enum { VERSION = 1, WRITE_LEN = 17, REPLY_LEN = 34 };
enum { DEFAULTS = 0, STORED = 1, UNAVAILABLE = 2 };
enum { BAD_LENGTH = 2, BAD_CRC = 6, BAD_VALUE = 7, BUSY = 8, STORAGE = 9 };

static pram_t params = PRAM_DEFAULTS;
const pram_t *const g_pram = &params;
static uint8_t source = UNAVAILABLE;

/* 键名区分版本。两份记录轮流提交，校正表的 cal1.* 键保持独立。 */
typedef struct {
    uint32_t generation;
    float x, y, half;
    uint32_t crc;
} record_t;

_Static_assert(sizeof(float) == 4 && sizeof(record_t) == 20, "pram v1 layout");
static const char *const keys[] = { "pram1.A", "pram1.B" };
static uint32_t generation;
static unsigned active;

static bool valid(const record_t *r)
{
    /* 中心可由 F0 或 F1 坐标表示，工作幅面严格内缩于表幅面。 */
    const float edge = (PRAM_GRID_SIZE - 1U) * 0.5f * params.grid_step_mm;
    return r->x >= -655.36f && r->x <= 1310.70f &&
           r->y >= -655.36f && r->y <= 1310.70f &&
           r->half >= 0.0f && r->half < edge;
}

static void publish(unsigned slot, const record_t *r)
{
    params.center_x_mm = r->x;
    params.center_y_mm = r->y;
    params.work_half_mm = r->half;
    generation = r->generation;
    active = slot;
    source = STORED;
}

bool pram_init(void)
{
    params = (pram_t)PRAM_DEFAULTS;
    source = UNAVAILABLE;
    generation = 0;
    active = 1;
    if (!pram_store_init()) return false;
    source = DEFAULTS;
    for (unsigned slot = 0; slot < 2; ++slot) {
        record_t r;
        if (pram_store_read(keys[slot], &r, sizeof(r)) &&
            r.crc == fdb_calc_crc32(0, &r, offsetof(record_t, crc)) && valid(&r) &&
            (source != STORED || (int32_t)(r.generation - generation) > 0)) {
            publish(slot, &r);
        }
    }
    return true;
}

static uint8_t error(uint8_t *reply, uint8_t code)
{
    reply[0] = code;
    return 1;
}

/* V1 下行写入 3 个 float，上行额外带来源和 4 个只读量。 */
uint8_t pram_read_cmd(uint8_t argc, const uint8_t *argv, uint8_t *reply, uint8_t capacity)
{
    (void)argv;
    if (!reply || !capacity) return 0;
    if (argc || capacity < REPLY_LEN) return error(reply, BAD_LENGTH);
    const float values[] = {
        params.center_x_mm, params.center_y_mm, params.work_half_mm,
        params.z_ref_mm, params.angle_max_deg, params.grid_step_mm, params.delta_lsb_mm
    };
    reply[0] = VERSION;
    reply[1] = source;
    memcpy(reply + 2, values, sizeof(values));
    uint32_t crc = fdb_calc_crc32(0, reply, REPLY_LEN - 4);
    memcpy(reply + REPLY_LEN - 4, &crc, 4);
    return REPLY_LEN;
}

uint8_t pram_write_cmd(uint8_t argc, const uint8_t *argv, uint8_t *reply, uint8_t capacity)
{
    if (!reply || !capacity) return 0;
    if (!argv || argc != WRITE_LEN || capacity < REPLY_LEN) return error(reply, BAD_LENGTH);
    uint32_t crc;
    memcpy(&crc, argv + 13, 4);
    if (crc != fdb_calc_crc32(0, argv, 13)) return error(reply, BAD_CRC);
    record_t r = { .generation = generation + 1U };
    memcpy(&r.x, argv + 1, 4);
    memcpy(&r.y, argv + 5, 4);
    memcpy(&r.half, argv + 9, 4);
    if (argv[0] != VERSION || !valid(&r)) return error(reply, BAD_VALUE);
    if (source == UNAVAILABLE) return error(reply, STORAGE);
    if (source == STORED && r.x == params.center_x_mm && r.y == params.center_y_mm &&
        r.half == params.work_half_mm) return pram_read_cmd(0, NULL, reply, capacity);

    r.crc = fdb_calc_crc32(0, &r, offsetof(record_t, crc));
    unsigned slot = active ^ 1U;
    uint8_t status = BUSY;
    /* 与校正表更新共用空闲条件，禁止在途点跨越配置切换。 */
    vTaskSuspendAll();
    if (message_motion_idle() && app_dma_stable()) {
        record_t check;
        status = STORAGE;
        if (pram_store_write(keys[slot], &r, sizeof(r)) &&
            pram_store_read(keys[slot], &check, sizeof(check)) &&
            !memcmp(&r, &check, sizeof(r))) {
            publish(slot, &r);
            status = 0;
        }
    }
    xTaskResumeAll();
    if (status) return error(reply, status);
    return pram_read_cmd(0, NULL, reply, capacity);
}
