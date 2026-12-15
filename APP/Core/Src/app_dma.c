#include "app_dma.h"

#include <string.h>

#include "main.h"
#include "framework.h"
#include "message.h"
#include "encoder.h"

#define FRAME_WORDS ENCODE_FRAME_WORDS

#define HALF_FRAMES 8U
#define HALF_WORDS (HALF_FRAMES * FRAME_WORDS)
/* 每半区 8 帧，2 MHz 位时钟下每 80 us 回填一次。 */
static frame_msg_t s_dma_buf[2][HALF_FRAMES] __attribute__((aligned(4)));
static int s_dma_handle = -1;
static volatile bool running;
static volatile unsigned mirror_pending;
static volatile uint32_t deferred_refills;
static volatile uint32_t peak_lag_words;

static void clock_off(void)
{
    TIM1->DIER = 0;
    TIM1->BDTR = TIM_BDTR_OSSI;
    TIM1->CR1 = 0;
    running = false;
}

bool app_dma_running(void)
{
    return running;
}

bool app_dma_stable(void)
{
    return !mirror_pending;
}

static void configure_output(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_TIM1_CLK_ENABLE();
    __HAL_RCC_TIM1_FORCE_RESET();
    __HAL_RCC_TIM1_RELEASE_RESET();

    GPIO_InitTypeDef pins = {
        .Pin = (1U << ENC_PIN_X) | (1U << ENC_PIN_Y) | (1U << ENC_PIN_SYNC),
        .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_VERY_HIGH
    };
    GPIOB->BSRR = pins.Pin << 16;
    HAL_GPIO_Init(GPIOB, &pins);

    /* TIM1 独占，PWM1 高有效。先装载寄存器，UG 不触发 DMA。 */
    TIM1->PSC = 0;
    TIM1->ARR = 83;
    TIM1->CCR1 = 42;
    TIM1->CCMR1 = TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1PE;
    TIM1->EGR = TIM_EGR_UG;
    TIM1->SR = 0;
    TIM1->CNT = TIM1->ARR; /* 初始 CLK 低，首次溢出同时产生上升沿和第一个 DMA 请求 */
    TIM1->CCER = TIM_CCER_CC1E;
    TIM1->BDTR = TIM_BDTR_OSSI;
    pins.Pin = ENC_CLK_PIN;
    pins.Mode = GPIO_MODE_AF_PP;
    pins.Alternate = GPIO_AF1_TIM1;
    HAL_GPIO_Init(GPIOE, &pins);
}

/* 顺序取一批帧填入空闲半区，缺帧时重复最后位置。 */
static void refill_half(uint32_t half)
{
    /* 延迟中断不能改写正在发送的半区。留出至少半个区的时间回填。 */
    if (!(TIM1->CR1 & TIM_CR1_CEN)) return;
    uint32_t left = dma->remaining(s_dma_handle);
    /* 到回填入口时已发送的字数，1 字约 0.5 us。跨半区的迟到另行处理。 */
    uint32_t lag = (half + 1U) * HALF_WORDS - left;
    if (lag < HALF_WORDS && lag > peak_lag_words) peak_lag_words = lag;
    if (left <= half * HALF_WORDS + HALF_WORDS / 2U || left > (half + 1U) * HALF_WORDS) {
        /* 两区一致时可以原样重播，保留队列里的下一帧，等下次中断再取。
         * 两区不一致时不能交替重播新旧位置，仍需停钟。 */
        if (mirror_pending) clock_off();
        else ++deferred_refills;
        return;
    }
    frame_msg_t *out = s_dma_buf[half];
    const frame_msg_t *last = &s_dma_buf[half ^ 1U][HALF_FRAMES - 1U];
    unsigned count = message_receive_batch(encoder_to_dma, out, sizeof(*out), HALF_FRAMES);
    if (count) last = &out[count - 1U];
    if (count || mirror_pending) {
        for (unsigned i = count; i < HALF_FRAMES; ++i) {
            #pragma GCC unroll 20
            for (unsigned j = 0; j < FRAME_WORDS; ++j) out[i].words[j] = last->words[j];
        }
        __DMB();
    }
    /* 单点已铺满本半区，只需再同步另一区；多点还要覆盖原轨迹。 */
    if (count) mirror_pending = count == 1U ? 1U : 2U;
    else if (mirror_pending) --mirror_pending;
    running = true;
}

/* HT：A 区发完，DMA 正在读 B 区 */
static void on_dma_half(int handle, void *ctx)
{
    (void)handle;
    (void)ctx;
    refill_half(0U);
}

/* TC：B 区发完，DMA 即将回到 A 区 */
static void on_dma_done(int handle, void *ctx)
{
    (void)handle;
    (void)ctx;
    refill_half(1U);
}

/* 传输异常时停止输出时钟，不在 ISR 中等待 DMA 停止。 */
static void on_dma_error(int handle, void *ctx)
{
    (void)handle;
    (void)ctx;
    clock_off();
}

int app_dma_init(void)
{
    frame_msg_t center;

    if (s_dma_handle >= 0 || HAL_RCC_GetPCLK2Freq() != 84000000U ||
        (RCC->CFGR & RCC_CFGR_PPRE2) != RCC_CFGR_PPRE2_DIV2) return -1;
    configure_output();

    /* 上电预填中心帧，避免先发出未初始化数据 */
    encode_center(center.words);
    for (unsigned i = 0; i < HALF_FRAMES; ++i) {
        s_dma_buf[0][i] = center;
        s_dma_buf[1][i] = center;
    }
    __DMB();

    drv_dma_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.dir       = DRVP_DMA_M2P;
    cfg.trigger   = DRVP_DMA_TRIG_TIM1_UP;
    cfg.src       = s_dma_buf[0];
    cfg.dst       = (void *)&GPIOB->BSRR;
    cfg.len       = 2U * HALF_WORDS;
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
    /* 仅 XY2 输出使用高于内核 API 阈值的优先级，写者唤醒由 TIM7 负责。 */
    HAL_NVIC_SetPriority(DMA2_Stream5_IRQn, configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY - 1U, 0);
    int rc = dma->start(s_dma_handle);
    if (rc != DMA_OK) {
        dma->deinit(s_dma_handle);
        s_dma_handle = -1;
        return rc;
    }
    TIM1->DIER = TIM_DIER_UDE;
    TIM1->BDTR = TIM_BDTR_OSSI | TIM_BDTR_MOE;
    TIM1->CR1 = TIM_CR1_CEN;
    return 0;
}

void app_dma_stop(void)
{
    if (s_dma_handle >= 0) {
        clock_off();
        dma->stop_wait(s_dma_handle);
        __DMB();
    }
}
