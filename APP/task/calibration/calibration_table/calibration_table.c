#include "calibration_table.h"
#include "framework.h"
#include <string.h>

#define SECTOR_BYTES (128U * 1024U)
_Static_assert(sizeof(calibration_delta_t) == 4, "du,dv must be packed int16");
_Static_assert(CAL_POINTS <= 65535 && CAL_POINTS <= 100 * CAL_BLOCK, "grid size");

typedef struct {
    uint32_t generation, crc, saved, prefix_crc;
} manifest_t;

typedef calibration_delta_t grid_t[CAL_GRID_SIZE][CAL_GRID_SIZE];
static struct fdb_kvdb db;
/* CCM 不供 DMA 访问。上电不清零，完整回读校验后才允许发布。 */
static grid_t grids[2] __attribute__((section(".cal_grid"), aligned(4)));
static calibration_config_t *settings;
static unsigned active;
static manifest_t current, stage;
static uint16_t next;
static bool receiving;
static const char *const headers[] = {"cal1.A", "cal1.B"};

static bool read_blob(const char *key, void *data, size_t len)
{
    struct fdb_blob blob;
    struct fdb_kv kv;
    if (!fdb_kv_get_obj(&db, key, &kv) || !kv.crc_is_ok ||
        kv.status != FDB_KV_WRITE || kv.value_len != len) return false;
    fdb_kv_to_blob(&kv, fdb_blob_make(&blob, data, len));
    return fdb_blob_read(&db.parent, &blob) == len;
}

static bool write_blob(const char *key, const void *data, size_t len)
{
    struct fdb_blob blob;
    return fdb_kv_set_blob(&db, key, fdb_blob_make(&blob, data, len)) == FDB_NO_ERR;
}

static void block_key(char key[10], unsigned slot, unsigned start)
{
    unsigned block = start / CAL_BLOCK;
    memcpy(key, "cal1.A.00", 10);
    key[5] += slot;
    key[7] += block / 10;
    key[8] += block % 10;
}

static uint8_t *at(unsigned slot, unsigned index)
{
    return (uint8_t *)&grids[slot] + index * sizeof(calibration_delta_t);
}

static bool restore(unsigned slot, const manifest_t *m)
{
    if (!m->saved || m->saved > CAL_POINTS ||
        (m->saved != CAL_POINTS && m->saved % CAL_BLOCK)) return false;
    for (unsigned i = 0; i < m->saved; i += CAL_BLOCK) {
        char key[10];
        block_key(key, slot, i);
        unsigned count = m->saved - i;
        if (count > CAL_BLOCK) count = CAL_BLOCK;
        if (!read_blob(key, at(slot, i), count * 4)) return false;
    }
    return fdb_calc_crc32(0, grids[slot], m->saved * 4) == m->prefix_crc;
}

/* 只允许空白分区或已有 FlashDB 2.2 (8 bit 写粒度) 的分区自动修复扇区。 */
static bool known_partition(const struct fal_partition *part)
{
    if (!part || part->offset != 2 * SECTOR_BYTES || part->len != 2 * SECTOR_BYTES)
        return false;
    uint32_t words[32];
    for (unsigned i = 0; i < part->len; i += SECTOR_BYTES) {
        if (fal_partition_read(part, i, (uint8_t *)words, 12) != 12) return false;
        if (words[2] == 0x30424446U) return true; /* FDB0 */
    }
    for (unsigned i = 0; i < part->len; i += sizeof(words)) {
        if (fal_partition_read(part, i, (uint8_t *)words, sizeof(words)) != sizeof(words))
            return false;
        for (unsigned j = 0; j < 32; ++j) if (words[j] != UINT32_MAX) return false;
    }
    return true;
}

bool calibration_table_init(calibration_config_t *config)
{
    settings = NULL;
    receiving = false;
    current = (manifest_t){0};
    active = 0;
    if (!config) return false;
    config->grid = NULL;
    if (fal_init() <= 0 || !known_partition(fal_partition_find("fdb"))) return false;
    memset(&db, 0, sizeof(db));
    uint32_t sector = SECTOR_BYTES;
    fdb_kvdb_control(&db, FDB_KVDB_CTRL_SET_SEC_SIZE, &sector);
    if (fdb_kvdb_init(&db, "grid", "fdb", NULL, NULL) != FDB_NO_ERR) return false;
    settings = config;
    for (unsigned slot = 0; slot < 2; ++slot) {
        manifest_t m;
        if (read_blob(headers[slot], &m, sizeof(m)) && m.saved == CAL_POINTS &&
            m.prefix_crc == m.crc && (!current.saved || (int32_t)(m.generation - current.generation) > 0)
            && restore(slot, &m)) {
            current = m;
            active = slot;
            settings->grid = grids[active];
        }
    }
    return true;
}

bool calibration_table_read(uint16_t index, calibration_delta_t *delta)
{
    if (!delta || index >= current.saved) return false;
    *delta = grids[active][index / CAL_GRID_SIZE][index % CAL_GRID_SIZE];
    return true;
}

calibration_result_t calibration_table_begin(uint32_t crc, calibration_progress_t *p)
{
    receiving = false;
    if (!settings || !p) return CAL_STORAGE;
    if (current.saved && current.crc == crc) {
        *p = (calibration_progress_t){CAL_POINTS, CAL_POINTS};
        return CAL_OK;
    }
    unsigned slot = active ^ 1U;
    if (!read_blob(headers[slot], &stage, sizeof(stage)) || stage.crc != crc ||
        stage.generation != current.generation + 1U || stage.saved >= CAL_POINTS ||
        !restore(slot, &stage)) {
        stage = (manifest_t){current.generation + 1U, crc, 0, 0};
    }
    receiving = true;
    next = stage.saved;
    *p = (calibration_progress_t){next, next};
    return CAL_OK;
}

calibration_result_t calibration_table_write(uint32_t crc, uint16_t index,
    const uint8_t *pairs, uint16_t count, calibration_progress_t *p)
{
    if (!settings || !p) return CAL_STORAGE;
    if (!receiving || stage.crc != crc || index != next) return CAL_SEQUENCE;
    if (!pairs || !count || count > CAL_BATCH || index + count > CAL_POINTS ||
        (count != CAL_BATCH && index + count != CAL_POINTS)) return CAL_LENGTH;

    unsigned slot = active ^ 1U;
    memcpy(at(slot, index), pairs, count * 4);
    next += count;
    if (next == CAL_POINTS || next % CAL_BLOCK == 0) {
        /* 先写块并回读，再提交进度。末块提交的清单也是生效标记。 */
        receiving = false;
        char key[10];
        block_key(key, slot, stage.saved);
        uint8_t *data = at(slot, stage.saved);
        size_t len = (next - stage.saved) * 4;
        uint32_t expected = fdb_calc_crc32(stage.prefix_crc, data, len);
        if (!write_blob(key, data, len) || !read_blob(key, data, len) ||
            fdb_calc_crc32(stage.prefix_crc, data, len) != expected) return CAL_STORAGE;
        stage.saved = next;
        stage.prefix_crc = expected;
        if (next == CAL_POINTS) {
            if (expected != crc) {
                /* 拒绝错误整表，下次从零开始。 */
                stage.saved = 0;
                return write_blob(headers[slot], &stage, sizeof(stage)) ? CAL_TABLE_CRC : CAL_STORAGE;
            }
            if (!restore(slot, &stage)) return CAL_STORAGE;
        }
        manifest_t check;
        if (!write_blob(headers[slot], &stage, sizeof(stage)) ||
            !read_blob(headers[slot], &check, sizeof(check)) ||
            memcmp(&check, &stage, sizeof(check))) return CAL_STORAGE;
        if (next == CAL_POINTS) {
            active = slot;
            current = stage;
            settings->grid = grids[active];
        } else receiving = true;
    }
    *p = (calibration_progress_t){next, stage.saved};
    return CAL_OK;
}
