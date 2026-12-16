#include "calibration.h"
#include "framework.h"
#include <assert.h>
#include <math.h>
#include <setjmp.h>
#include <stdio.h>

static calibration_delta_t grid[CAL_GRID_SIZE][CAL_GRID_SIZE];
static TaskHandle_t run;
static void *context;
static jmp_buf done;
static unsigned received, attempts, waits;

int xTaskCreate(TaskHandle_t entry, const char *name, unsigned depth,
                void *arg, unsigned priority, TaskHandle_t *handle)
{
    (void)name;
    (void)depth;
    (void)priority;
    context = arg;
    run = *handle = entry;
    return pdPASS;
}

bool message_receive(message_handle_t channel, void *item, uint32_t size)
{
    assert(channel == parser_to_calibration && size == sizeof(point_t));
    if (received == 2) return false;
    *(point_t *)item = (point_t){12000, 0, received ? 8000 : 0};
    ++received;
    return true;
}

bool message_send(message_handle_t channel, const void *item, uint32_t size)
{
    const position_msg_t *p = item;
    assert(channel == calibration_to_encoder && size == sizeof(*p));
    assert(p->wx == 57546 && p->wy == 32768);
    return ++attempts > 1;
}

void message_wait(message_handle_t channel, message_event_t event)
{
    if (channel == parser_to_calibration && event == WAIT_DATA) longjmp(done, 1);
    assert(channel == calibration_to_encoder && event == WAIT_SPACE);
    ++waits;
}

static unsigned word(double u)
{
    return 32768 + lround(atan(u) * 32767 / (22 * acos(-1) / 180));
}

int main(void)
{
    pram_t params = PRAM_DEFAULTS;
    params.center_x_mm = params.center_y_mm = 400;
    calibration_config_t cfg = {&params, grid};
    position_msg_t out;
    point_t p = {20000, 20000, 10000};
    assert(calibration_compute(&cfg, &p, &out));
    assert(out.wx == 32768 && out.wy == 32768);
    params.work_half_mm = 200;
    p = (point_t){25000,20000,5000};
    assert(calibration_compute(&cfg, &p, &out));
    ++p.x;
    assert(!calibration_compute(&cfg, &p, &out));
    p.h = 10000;
    assert(calibration_compute(&cfg, &p, &out));
    params.work_half_mm = 0;
    for (int i = 0; i <= 40000; i += 500) {
        p = (point_t){i, 40000 - i, 10000};
        assert(calibration_compute(&cfg, &p, &out));
        assert(out.wx == word((i - 20000) / 50000.0));
        assert(out.wy == word((20000 - i) / 50000.0));
    }

    grid[40][40].du = 1000;
    grid[40][41].dv = -2000;
    grid[41][40].du = -3000;
    grid[41][41].dv = 4000;
    for (int k = 1; k <= 2; ++k) {
        p = (point_t){20000 + 125*k, 20000 + 375*k, 10000*k};
        assert(calibration_compute(&cfg, &p, &out));
        assert(out.wx == word(.0025 + .0015));
        assert(out.wy == word(.0075 - .000625));
    }

    out = (position_msg_t){1, 2};
    p = (point_t){40001, 20000, 10000};
    assert(!calibration_compute(&cfg, &p, &out)); /* outside grid */
    grid[80][80].dv = -5000;
    p = (point_t){40000, 40000, 10000};
    assert(!calibration_compute(&cfg, &p, &out)); /* exceeds 22 degrees */
    assert(out.wx == 1 && out.wy == 2);
    cfg.grid = NULL;
    assert(calibration_compute(&cfg, &p, &out) && out.wx == word(.4));
    p.x = 40500;
    assert(!calibration_compute(&cfg, &p, &out));

    params.center_x_mm = params.center_y_mm = 0;
    cfg.grid = grid;
    grid[40][70].du = 1200;
    assert(calibration_start(&cfg) && !calibration_start(&cfg));
    if (!setjmp(done)) run(context);
    assert(received == 2 && attempts == 2 && waits == 1);
    puts("PASS calibration mapping, interpolation, limits, discard and retry");
}
