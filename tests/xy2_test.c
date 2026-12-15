/* Mock just the platform DMA operations. Exercise drv_dma, app_dma and encoder. */
#include "main.h"
#include "app_dma.h"
#include "encoder.h"
#include "framework.h"
#include <setjmp.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

Timer timer;
Port port_b, port_e;
Clock clock_cfg;
static drvp_dma_cb_t event;
static unsigned left;
static uint32_t *words;
static unsigned queued;
static jmp_buf idle;
static TaskHandle_t run;
static bool dma_priority_set;
/* Decode physical pins independently of the firmware's pin macros. */
static const position_msg_t targets[] = {{0x9234,0x8000}, {0x8000,0x6789}};
static unsigned sent;
static uint16_t decode_pin(const frame_msg_t *frame, unsigned pin)
{
    uint32_t bits = 0;
    for (unsigned i = 0; i < 20; ++i) {
        uint32_t w = frame->words[i];
        unsigned high = (w >> pin) & 1U;
        assert(high != ((w >> (pin+16)) & 1U));
        assert(((w >> 7) & 1U) == (i < 19));
        bits = (bits << 1) | high;
    }
    assert((bits >> 17) == 1 && !__builtin_parity(bits));
    return (uint16_t)(bits >> 1);
}
void HAL_NVIC_SetPriority(int irq, unsigned priority, unsigned sub)
{
    assert(irq == DMA2_Stream5_IRQn && priority == 4 && !sub);
    dma_priority_set = true;
}
int xTaskCreate(TaskHandle_t entry, const char *name, unsigned depth, void *arg,
                unsigned priority, TaskHandle_t *handle)
{
    (void)name; (void)depth; (void)arg; (void)priority;
    run = *handle = entry;
    return pdPASS;
}
void vTaskDelete(void *task) { (void)task; assert(0); }
void message_wait(message_handle_t h, message_event_t e)
{
    assert(h == calibration_to_encoder && e == WAIT_DATA);
    longjmp(idle,1);
}
bool message_send(message_handle_t h, const void *data, uint32_t n)
{
    assert(h == encoder_to_dma && n == sizeof(frame_msg_t) && sent < 2);
    assert(decode_pin(data,6) == targets[sent].wx);
    assert(decode_pin(data,5) == targets[sent].wy);
    ++sent;
    return true;
}

void HAL_GPIO_Init(Port *p, GPIO_InitTypeDef *pins)
{
    assert(pins->Speed == GPIO_SPEED_FREQ_VERY_HIGH);
    if (p == GPIOB) assert(pins->Mode == GPIO_MODE_OUTPUT_PP && pins->Pin == 0xe0);
    else assert(p == GPIOE && pins->Pin == 512 && pins->Alternate == 1 && pins->Mode == GPIO_MODE_AF_PP);
}

static int map(drvp_dma_trig_t trigger)
{
    assert(trigger == DRVP_DMA_TRIG_TIM1_UP);
    return 13;
}
static int init(int h, const drvp_dma_config_t *c)
{
    assert(h == 13 && c->dst == &GPIOB->BSRR && c->circular && c->len == 320 && c->half_irq);
    words = c->src;
    event = NULL; /* Platform init clears any earlier callback. */
    return DMA_OK;
}
static int bind_event(int h, drvp_dma_cb_t cb, void *ctx)
{
    assert(h == 13 && !ctx);
    event = cb;
    return DMA_OK;
}
static int start(int h)
{
    assert(h == 13 && event && dma_priority_set && !timer.DIER && !timer.CR1);
    return DMA_OK;
}
static uint32_t remaining(int h) { assert(h == 13); return left; }
const drvp_dma_t drvp_dma = {.map_trigger=map,.init=init,.set_callback=bind_event,
                              .start=start,.remaining=remaining};

bool message_receive(message_handle_t h, void *dst, uint32_t n)
{
    if (h == calibration_to_encoder) {
        if (sent == 2) return false;
        assert(n == sizeof(position_msg_t));
        memcpy(dst, &targets[sent], n);
        return true;
    }
    assert(h == encoder_to_dma && n == 80);
    if (!queued) return false;
    memset(dst,queued == 2 ? 0x33 : 0x55,n);
    --queued;
    return true;
}

uint32_t message_receive_batch(message_handle_t h, void *dst, uint32_t n, uint32_t limit)
{
    unsigned count = 0;
    assert(limit == 8);
    while (count < limit && message_receive(h, (uint8_t *)dst + count*n, n)) ++count;
    return count;
}

int main(int argc, char **argv)
{
    (void)argv;
    assert(app_dma_init() < 0 && !app_dma_running());
    clock_cfg.CFGR = RCC_CFGR_PPRE2_DIV2;
    assert(encoder_start());
    if (!setjmp(idle)) run(NULL);
    assert(sent == 2);
    assert(!app_dma_running());
    assert(timer.CR1 == TIM_CR1_CEN && timer.DIER == TIM_DIER_UDE && (timer.BDTR & TIM_BDTR_MOE));
    assert(timer.PSC == 0 && timer.ARR == 83 && timer.CCR1 == 42 && timer.CNT == 83);
    assert(!memcmp(words,words+20,80));
    assert(words[0] == ((0x60u<<16) | 0x80u) && words[2] == 0xe0 && words[3] == 0xe0);
    queued = 2;
    left = 7;
    event(13,DRVP_DMA_EVT_HT,NULL);
    assert(timer.CR1 && queued && !memcmp(words,words+20,80));
    left = 150;
    event(13,DRVP_DMA_EVT_HT,NULL);
    assert(!app_dma_stable());
    assert(app_dma_running() && words[0] == 0x33333333 && !queued);
    for (unsigned i=20; i<160; ++i) assert(words[i] == 0x55555555);
    left = 310;
    event(13,DRVP_DMA_EVT_TC,NULL);
    left = 150;
    event(13,DRVP_DMA_EVT_HT,NULL);
    assert(app_dma_stable());
    for (unsigned i=0; i<320; ++i) assert(words[i] == 0x55555555);
    left = 8;
    event(13,DRVP_DMA_EVT_HT,NULL);
    assert(app_dma_running() && timer.CR1);
    queued = true;
    left = 310;
    event(13,DRVP_DMA_EVT_TC,NULL);
    left = 8;
    event(13,argc == 1 ? DRVP_DMA_EVT_HT : DRVP_DMA_EVT_ERR,NULL);
    assert(!app_dma_running() && !timer.CR1 && !timer.DIER && !(timer.BDTR & TIM_BDTR_MOE));
    puts("PASS XY2 clock, DMA binding, half/full refill and output shutdown");
}
