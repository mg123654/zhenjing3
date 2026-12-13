#include "app_dma.h"

#include <string.h>

#include "main.h"
#include "bsp.h"
#include "encode.h"
#include "pipeline.h"

#define FRAME_WORDS PIPELINE_FRAME_WORDS

/* XY2-100 输出暂存区：两个 20 字分区，DMA 循环搬 40 字到 BSRR */
static uint32_t s_dma_buf[2][FRAME_WORDS] __attribute__((aligned(4)));
static int s_dma_handle = -1;

/* 用最新帧补刚发完的分区；没有新帧就 mirror 另一个分区（上一帧） */
static void refill_half(uint32_t half)
{
    const uint32_t *src = pipeline_frame_take();

    if (src != NULL) {
        memcpy(s_dma_buf[half], src, sizeof(s_dma_buf[half]));
    } else {
        memcpy(s_dma_buf[half], s_dma_buf[half ^ 1U], sizeof(s_dma_buf[half]));
    }
    __DMB();   /* 确保 DMA 读到新内容时数据已落地 */
}

/* HT：前 20 字（A 区）发完，DMA 正在读 B 区 */
static void on_dma_half(int handle, void *ctx)
{
    (void)handle;
    (void)ctx;
    refill_half(0U);
}

/* TC：后 20 字（B 区）发完，DMA 即将回到 A 区 */
static void on_dma_done(int handle, void *ctx)
{
    (void)handle;
    (void)ctx;
    refill_half(1U);
}

/* DMA 出错只记录，安全动作由上层 enter_safe_state 统一处理 */
static void on_dma_error(int handle, void *ctx)
{
    (void)handle;
    (void)ctx;
}

int app_dma_init(void)
{
    uint32_t center[FRAME_WORDS];

    /* PB5/PB6/PB7 推挽输出，默认低电平（激光关） */
    gpio->init();
    gpio->set_mode(ENC_GPIO_PIN_X, PIN_MODE_OUTPUT);
    gpio->set_mode(ENC_GPIO_PIN_Y, PIN_MODE_OUTPUT);
    gpio->set_mode(ENC_GPIO_PIN_SYNC, PIN_MODE_OUTPUT);
    gpio->write(ENC_GPIO_PIN_X, PIN_LEVEL_LOW);
    gpio->write(ENC_GPIO_PIN_Y, PIN_LEVEL_LOW);
    gpio->write(ENC_GPIO_PIN_SYNC, PIN_LEVEL_LOW);

    /* 上电预填中心帧，避免先发出未初始化数据 */
    encode_center(center);
    memcpy(s_dma_buf[0], center, sizeof(center));
    memcpy(s_dma_buf[1], center, sizeof(center));
    __DMB();

    drv_dma_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.dir       = DRVP_DMA_M2P;
    cfg.trigger   = DRVP_DMA_TRIG_TIM1_UP;
    cfg.src       = s_dma_buf[0];
    cfg.dst       = (void *)&GPIOB->BSRR;
    cfg.len       = 2U * FRAME_WORDS;       /* NDTR = 40：两个 20 字分区 */
    cfg.src_width = DRVP_DMA_WIDTH_WORD;
    cfg.dst_width = DRVP_DMA_WIDTH_WORD;
    cfg.src_inc   = 1U;
    cfg.dst_inc   = 0U;
    cfg.circular  = 1U;
    cfg.cb_half   = on_dma_half;
    cfg.cb_done   = on_dma_done;
    cfg.cb_error  = on_dma_error;

    s_dma_handle = dma->init(&cfg);
    if (s_dma_handle < 0) {
        return s_dma_handle;
    }
    return dma->start(s_dma_handle);
}

void app_dma_stop(void)
{
    if (s_dma_handle >= 0) {
        dma->stop_wait(s_dma_handle);
        __DMB();
    }
}
