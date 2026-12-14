/**
 * @file    drvp_dma.c
 * @brief   drvp_dma 的 STM32F4 实现：直接操作 DMA 寄存器 + 流中断分发。
 *
 * 与 drvp_uart 一致：本外设用到的所有流 ISR（DMAx_Streamy_IRQHandler）
 * 直接定义在本文件，保持 drvp 层自包含。若 CubeMX 重新生成并勾选 DMA，
 * stm32f4xx_it.c 会出现同名函数造成重复符号——届时删掉 it.c 里的即可。
 *
 * 当前最小集仅支持 DRVP_DMA_TRIG_* 枚举里列出的触发源，其余不支持。
 */
#include "drvp_dma.h"
#include "stm32f4xx_hal.h"

/* 流编号 0..15 → 寄存器块。顺序：DMA1 S0..S7，DMA2 S0..S7。 */
static DMA_Stream_TypeDef *const s_stream[16] = {
    DMA1_Stream0, DMA1_Stream1, DMA1_Stream2, DMA1_Stream3,
    DMA1_Stream4, DMA1_Stream5, DMA1_Stream6, DMA1_Stream7,
    DMA2_Stream0, DMA2_Stream1, DMA2_Stream2, DMA2_Stream3,
    DMA2_Stream4, DMA2_Stream5, DMA2_Stream6, DMA2_Stream7,
};

static DMA_TypeDef *ctrl_of(int stream) { return (stream < 8) ? DMA1 : DMA2; }
static int local_of(int stream)         { return stream & 7; }

/* -------------------------------------------------------------------------
 * trigger → (stream, channel) 硬件映射。值取自 RM0090 Table 43 / 44。
 *   stream  : 0..15（见 s_stream 顺序约定）
 *   channel : DMA_SxCR.CHSEL（0..7）
 * 扩展支持：往这张表加一行，并补对应流的 ISR 即可。
 * ----------------------------------------------------------------------- */
typedef struct {
    drvp_dma_trig_t trig;
    uint8_t         stream;
    uint8_t         channel;
} dma_map_t;

static const dma_map_t s_map[] = {
    { DRVP_DMA_TRIG_MEM2MEM,  8, 0 },  /* DMA2 Stream0 Ch0（仅 DMA2 支持 M2M） */
    { DRVP_DMA_TRIG_TIM1_UP, 13, 6 },  /* DMA2 Stream5 Ch6 */
    { DRVP_DMA_TRIG_TIM2_UP,  5, 6 },  /* DMA1 Stream5 Ch6 */
    { DRVP_DMA_TRIG_TIM3_UP,  2, 5 },  /* DMA1 Stream2 Ch5 */
};

static const dma_map_t *lookup_map(drvp_dma_trig_t trig)
{
    for (uint32_t i = 0; i < (sizeof(s_map) / sizeof(s_map[0])); i++) {
        if (s_map[i].trig == trig) {
            return &s_map[i];
        }
    }
    return NULL;
}

static int stm32_map_trigger(drvp_dma_trig_t trig)
{
    const dma_map_t *m = lookup_map(trig);
    return (m != NULL) ? (int)m->stream : -1;
}

/* -------------------------------------------------------------------------
 * 每流运行时状态：回调、上下文、缓存的长度（供 start 重装载 NDTR）。
 * ----------------------------------------------------------------------- */
typedef struct {
    drvp_dma_cb_t cb;
    void         *ctx;
    uint32_t      len;
} stream_rt_t;

static stream_rt_t s_rt[16];

static void cb_none(int stream, drvp_dma_evt_t evt, void *ctx)
{
    (void)stream; (void)evt; (void)ctx;
}

/* 每个流在 LISR/HISR 里的标志位起始偏移（5 个标志：FEIF/DMEIF/TEIF/HTIF/TCIF） */
static uint32_t flag_base(int local)
{
    switch (local & 3) {
        case 0: return 0;
        case 1: return 6;
        case 2: return 16;
        default: return 22;
    }
}

/* 清除该流的全部中断标志 */
static void clear_all_flags(int stream)
{
    DMA_TypeDef *ctrl = ctrl_of(stream);
    uint32_t base = flag_base(local_of(stream));
    uint32_t msk = (1UL << (base + 0)) | (1UL << (base + 2)) | (1UL << (base + 3))
                 | (1UL << (base + 4)) | (1UL << (base + 5));
    if (local_of(stream) & 4) {
        ctrl->HIFCR = msk;
    } else {
        ctrl->LIFCR = msk;
    }
}

/* 读该流的 ISR 标志汇总 */
static uint32_t read_isr_flags(int stream)
{
    DMA_TypeDef *ctrl = ctrl_of(stream);
    return (local_of(stream) & 4) ? ctrl->HISR : ctrl->LISR;
}

/* ------------------------------------------------------------------------- */
static int stm32_init(int stream, const drvp_dma_config_t *cfg)
{
    if (stream < 0 || stream >= 16 || cfg == NULL || cfg->len == 0) {
        return DMA_ERR_INVALID;
    }

    const dma_map_t *m = lookup_map(cfg->trigger);
    if (m == NULL || m->stream != stream) {
        return DMA_ERR_NOSUPPORT;
    }
    if (cfg->trigger == DRVP_DMA_TRIG_MEM2MEM && stream < 8) {
        return DMA_ERR_NOSUPPORT;   /* M2M 仅 DMA2 */
    }

    DMA_Stream_TypeDef *s = s_stream[stream];

    /* 开控制器时钟 */
    if (stream < 8) {
        __HAL_RCC_DMA1_CLK_ENABLE();
    } else {
        __HAL_RCC_DMA2_CLK_ENABLE();
    }

    /* 参考手册强制：配置前关流并等待 EN 清零 */
    s->CR &= ~DMA_SxCR_EN;
    while (s->CR & DMA_SxCR_EN) {
        ;
    }
    clear_all_flags(stream);

    /* DIR[1:0]：00=P2M，01=M2P，10=M2M */
    uint32_t cr = 0;
    switch (cfg->dir) {
        case DRVP_DMA_M2P: cr |= DMA_SxCR_DIR_0; break;  /* 01 */
        case DRVP_DMA_M2M: cr |= DMA_SxCR_DIR_1; break;  /* 10 */
        case DRVP_DMA_P2M:
        default:           break;                        /* 00 = P2M */
    }

    /* 地址寄存器分工：PAR=外设端，M0AR=内存端。
     *   M2P：src→M0AR，dst→PAR
     *   P2M：src→PAR， dst→M0AR
     *   M2M：src→M0AR，dst→PAR（目的端也挂 PAR，由 PINC 控制其自增）
     * 故 src 是否落在 M0AR 上，等价于 dir != P2M。 */
    uint32_t src_on_m0ar = (cfg->dir != DRVP_DMA_P2M);

    /* 宽度：PSIZE = PAR 端宽度，MSIZE = M0AR 端宽度 */
    uint32_t p_size = src_on_m0ar ? cfg->dst_width : cfg->src_width;
    uint32_t m_size = src_on_m0ar ? cfg->src_width : cfg->dst_width;
    cr |= ((uint32_t)p_size << DMA_SxCR_PSIZE_Pos);
    cr |= ((uint32_t)m_size << DMA_SxCR_MSIZE_Pos);

    /* 自增：MINC 管 M0AR 端，PINC 管 PAR 端 */
    if (cfg->circular) cr |= DMA_SxCR_CIRC;
    if (cfg->src_inc) cr |= src_on_m0ar ? DMA_SxCR_MINC : DMA_SxCR_PINC;
    if (cfg->dst_inc) cr |= src_on_m0ar ? DMA_SxCR_PINC : DMA_SxCR_MINC;

    cr |= DMA_SxCR_TCIE | DMA_SxCR_TEIE | DMA_SxCR_DMEIE;
    if (cfg->half_irq) {
        cr |= DMA_SxCR_HTIE;
    }
    cr |= DMA_SxCR_PL_1;   /* 优先级：高 */
    cr |= ((uint32_t)m->channel << DMA_SxCR_CHSEL_Pos);

    s->CR = cr;

    /* 地址：M2M/P2M/M2P 统一——PAR 放“外设端”，M0AR 放“内存端” */
    if (cfg->dir == DRVP_DMA_P2M) {
        s->PAR  = (uint32_t)cfg->src;
        s->M0AR = (uint32_t)cfg->dst;
    } else {
        s->PAR  = (uint32_t)cfg->dst;
        s->M0AR = (uint32_t)cfg->src;
    }
    s->NDTR = cfg->len;

    /* FIFO 控制：M2M 必须关直接模式（用 FIFO），其它用直接模式即可 */
    s->FCR = (cfg->dir == DRVP_DMA_M2M) ? DMA_SxFCR_DMDIS : 0;

    s_rt[stream].len = cfg->len;
    s_rt[stream].cb  = cb_none;
    s_rt[stream].ctx = NULL;

    /* 优先级 5，允许回调调用 FreeRTOS FromISR 接口。 */
    if (stream == 13) {
        CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
        DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    }
    IRQn_Type irqn;
    switch (stream) {
        case 0:  irqn = DMA1_Stream0_IRQn; break;
        case 1:  irqn = DMA1_Stream1_IRQn; break;
        case 2:  irqn = DMA1_Stream2_IRQn; break;
        case 3:  irqn = DMA1_Stream3_IRQn; break;
        case 4:  irqn = DMA1_Stream4_IRQn; break;
        case 5:  irqn = DMA1_Stream5_IRQn; break;
        case 6:  irqn = DMA1_Stream6_IRQn; break;
        case 7:  irqn = DMA1_Stream7_IRQn; break;
        case 8:  irqn = DMA2_Stream0_IRQn; break;
        case 9:  irqn = DMA2_Stream1_IRQn; break;
        case 10: irqn = DMA2_Stream2_IRQn; break;
        case 11: irqn = DMA2_Stream3_IRQn; break;
        case 12: irqn = DMA2_Stream4_IRQn; break;
        case 13: irqn = DMA2_Stream5_IRQn; break;
        case 14: irqn = DMA2_Stream6_IRQn; break;
        default: irqn = DMA2_Stream7_IRQn; break;
    }
    HAL_NVIC_SetPriority(irqn, 5, 0);
    HAL_NVIC_EnableIRQ(irqn);

    return DMA_OK;
}

static void stm32_deinit(int stream)
{
    if (stream < 0 || stream >= 16) {
        return;
    }
    DMA_Stream_TypeDef *s = s_stream[stream];
    s->CR &= ~DMA_SxCR_EN;
    while (s->CR & DMA_SxCR_EN) {
        ;
    }
    clear_all_flags(stream);
    s->CR = 0;
    s->NDTR = 0;
    s_rt[stream].cb = cb_none;
    s_rt[stream].ctx = NULL;
}

static int stm32_start(int stream)
{
    if (stream < 0 || stream >= 16) {
        return DMA_ERR_INVALID;
    }
    DMA_Stream_TypeDef *s = s_stream[stream];
    if (s->CR & DMA_SxCR_EN) {
        return DMA_ERR_BUSY;
    }
    /* 重装载 NDTR（单次模式完成后会归零，重触发需要重写）并清旧标志 */
    s->NDTR = s_rt[stream].len;
    clear_all_flags(stream);
    s->CR |= DMA_SxCR_EN;
    return DMA_OK;
}

static void stm32_stop(int stream)
{
    if (stream < 0 || stream >= 16) {
        return;
    }
    s_stream[stream]->CR &= ~DMA_SxCR_EN;
}

static void stm32_stop_wait(int stream)
{
    if (stream < 0 || stream >= 16) {
        return;
    }
    DMA_Stream_TypeDef *s = s_stream[stream];
    s->CR &= ~DMA_SxCR_EN;
    while (s->CR & DMA_SxCR_EN) {
        ;
    }
    clear_all_flags(stream);
}

static uint32_t stm32_remaining(int stream)
{
    if (stream < 0 || stream >= 16) {
        return 0;
    }
    return s_stream[stream]->NDTR;
}

static int stm32_set_callback(int stream, drvp_dma_cb_t cb, void *ctx)
{
    if (stream < 0 || stream >= 16) {
        return DMA_ERR_INVALID;
    }
    s_rt[stream].cb  = (cb != NULL) ? cb : cb_none;
    s_rt[stream].ctx = ctx;
    return DMA_OK;
}

/* -------------------------------------------------------------------------
 * 中断分发：错误优先，否则分别处理 HT 和 TC。流号由中断入口常量传入。
 * 仅当前支持的流（s_map 里用到的）才定义具体 IRQHandler。
 * ----------------------------------------------------------------------- */
static inline __attribute__((always_inline)) void dma_stream_irq(int stream)
{
    if (stream < 0 || stream >= 16) {
        return;
    }
    uint32_t base = flag_base(local_of(stream));
    uint32_t flags = read_isr_flags(stream);
    uint32_t f_err = (1UL << (base + 3)) | (1UL << (base + 2)) | (1UL << (base + 0));
    uint32_t f_tc  = (1UL << (base + 5));
    uint32_t f_ht  = (1UL << (base + 4));

    /* 只清除本次读到的标志，避免抹掉读寄存器后到达的另一类事件。 */
    flags &= f_err | f_tc | f_ht;
    if (local_of(stream) & 4) ctrl_of(stream)->HIFCR = flags;
    else ctrl_of(stream)->LIFCR = flags;

    /* 错误独占：流可能已不可用，不再回填 */
    if (flags & f_err) {
        s_rt[stream].cb(stream, DRVP_DMA_EVT_ERR, s_rt[stream].ctx);
        return;
    }

    /* HT 与 TC 分别判断：CPU 被长时间占用（如 UPDATE 擦 Flash）后，
     * 两个标志会同时挂起。只处理 TC 会丢掉 HT 那一次回填，输出多重复
     * 一帧旧数据。同一循环内 HT 必然先发生，所以先处理 HT。 */
    if (flags & f_ht) {
        s_rt[stream].cb(stream, DRVP_DMA_EVT_HT, s_rt[stream].ctx);
    }
    if (flags & f_tc) {
        s_rt[stream].cb(stream, DRVP_DMA_EVT_TC, s_rt[stream].ctx);
    }
}

/* s_map 实际用到的流：2 (TIM3_UP)、5 (TIM2_UP)、8 (MEM2MEM)、13 (TIM1_UP)。
 * 若往 s_map 加了别的流，记得在这里补对应 ISR。 */
void DMA1_Stream2_IRQHandler(void) { dma_stream_irq(2); }
void DMA1_Stream5_IRQHandler(void) { dma_stream_irq(5); }
void DMA2_Stream0_IRQHandler(void) { dma_stream_irq(8); }
/* 仅记录峰值，不在中断中打印。无符号减法允许周期计数器回绕。 */
static volatile uint32_t dma2_s5_peak_cycles;
void DMA2_Stream5_IRQHandler(void)
{
    uint32_t start = DWT->CYCCNT;
    dma_stream_irq(13);
    uint32_t elapsed = DWT->CYCCNT - start;
    if (elapsed > dma2_s5_peak_cycles) dma2_s5_peak_cycles = elapsed;
}

/* ------------------------------------------------------------------------- */
const drvp_dma_t drvp_dma = {
    stm32_map_trigger,
    stm32_init,
    stm32_deinit,
    stm32_start,
    stm32_stop,
    stm32_stop_wait,
    stm32_remaining,
    stm32_set_callback,
};
