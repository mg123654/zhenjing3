/**
 * @file    drvp_uart.c
 * @brief   drvp_uart 的 STM32F4 实现：寄存器/HAL 操作 + 中断服务。
 *
 * 接收方向说明：
 *   STM32F4 的 USART 没有硬件 FIFO，只有 1 字节 DR + 移位寄存器。
 *   本文件用 DMA 循环模式把 DR 不断搬进一块 256 字节的循环缓冲，并利用
 *   DMA 半传输/传输完成中断 + USART IDLE 中断，把新增字节“批量”取走、
 *   逐字节上抛给 drv 层的环形缓冲。效果等同于给串口加了一个 256 级硬件
 *   FIFO：CPU 不再需要在一个字节时间内响应 RXNE，也就不会因来不及读 DR
 *   而触发 ORE 丢数据。
 *
 * 中断服务函数直接定义在本文件，以保持 drvp 层自包含。注意：若后续用
 * CubeMX 重新生成工程并勾选了串口，stm32f4xx_it.c 中会出现同名函数，
 * 造成重复符号——届时删掉 it.c 里的即可。DMA 流的中断同理。
 */
#include "drvp_uart.h"
#include "stm32f4xx_hal.h"

/* 每个串口的 DMA 循环接收缓冲大小（“硬件 FIFO”深度） */
#define UART_RX_DMA_BUF_SIZE   256U

/* -------------------------------------------------------------------------
 * 每个串口的硬件描述：句柄、实例、中断号、TX/RX 引脚、RX DMA 流
 * 顺序与 drvp_uart_index_t 一一对应（位置初始化）。
 *
 * DMA 流映射（STM32F407，RM0090 DMA 请求映射表，RX 均为 Channel 4）：
 *   USART1_RX -> DMA2 Stream2
 *   USART2_RX -> DMA1 Stream5
 *   USART3_RX -> DMA1 Stream1
 *   UART4_RX  -> DMA1 Stream2
 *   UART5_RX  -> DMA1 Stream0
 * ----------------------------------------------------------------------- */
typedef struct {
    UART_HandleTypeDef *huart;
    USART_TypeDef     *instance;
    IRQn_Type          irqn;
    GPIO_TypeDef      *tx_port;
    uint16_t           tx_pin;
    uint8_t            tx_af;
    GPIO_TypeDef      *rx_port;
    uint16_t           rx_pin;
    uint8_t            rx_af;
    DMA_Stream_TypeDef *rx_dma_stream;
    uint32_t            rx_dma_channel;
    IRQn_Type           rx_dma_irqn;
} uart_hw_t;

static UART_HandleTypeDef g_huart[DRVP_UART_MAX];
static DMA_HandleTypeDef  g_hdma_rx[DRVP_UART_MAX];
static uint8_t            g_rx_dma_buf[DRVP_UART_MAX][UART_RX_DMA_BUF_SIZE];

/* DMA 循环缓冲中的“已上抛位置”，由 USART/DMA 中断共同维护。
   两个中断优先级相同，不会互相抢占，因此可作为单生产者使用。 */
static volatile uint16_t g_rx_dma_pos[DRVP_UART_MAX];

static const uart_hw_t g_uart_map[DRVP_UART_MAX] = {
    /* 0: USART1 */
    { &g_huart[0], USART1, USART1_IRQn, GPIOA, GPIO_PIN_9,  GPIO_AF7_USART1, GPIOA, GPIO_PIN_10, GPIO_AF7_USART1,
      DMA2_Stream2, DMA_CHANNEL_4, DMA2_Stream2_IRQn },
    /* 1: USART2 */
    { &g_huart[1], USART2, USART2_IRQn, GPIOA, GPIO_PIN_2,  GPIO_AF7_USART2, GPIOA, GPIO_PIN_3,  GPIO_AF7_USART2,
      DMA1_Stream5, DMA_CHANNEL_4, DMA1_Stream5_IRQn },
    /* 2: USART3 */
    { &g_huart[2], USART3, USART3_IRQn, GPIOB, GPIO_PIN_10, GPIO_AF7_USART3, GPIOB, GPIO_PIN_11, GPIO_AF7_USART3,
      DMA1_Stream1, DMA_CHANNEL_4, DMA1_Stream1_IRQn },
    /* 3: UART4  */
    { &g_huart[3], UART4,  UART4_IRQn,  GPIOC, GPIO_PIN_10, GPIO_AF8_UART4,  GPIOC, GPIO_PIN_11, GPIO_AF8_UART4,
      DMA1_Stream2, DMA_CHANNEL_4, DMA1_Stream2_IRQn },
    /* 4: UART5  */
    { &g_huart[4], UART5,  UART5_IRQn,  GPIOC, GPIO_PIN_12, GPIO_AF8_UART5,  GPIOD, GPIO_PIN_2,  GPIO_AF8_UART5,
      DMA1_Stream0, DMA_CHANNEL_4, DMA1_Stream0_IRQn },
};

static const uart_hw_t *get_uart(int index)
{
    if (index < 0 || index >= DRVP_UART_MAX) {
        return NULL;
    }
    return &g_uart_map[index];
}

/* huart -> 索引，供 HAL 回调反查 */
static int get_uart_index(const UART_HandleTypeDef *huart)
{
    for (int i = 0; i < DRVP_UART_MAX; i++) {
        if (g_uart_map[i].huart == huart) {
            return i;
        }
    }
    return -1;
}

/* 接收回调表（默认空回调，保证调用安全） */
static void uart_rx_none(int index, uint8_t dat)
{
    (void)index;
    (void)dat;
}
static drvp_uart_rx_cb_t g_rx_cb[DRVP_UART_MAX] = {
    uart_rx_none, uart_rx_none, uart_rx_none, uart_rx_none, uart_rx_none
};

/* 使能所需外设时钟 */
static void enable_periph_clocks(int index)
{
    /* 引脚用到的 GPIO（全打开，简化处理） */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    /* RX DMA 所在的 DMA 控制器 */
    __HAL_RCC_DMA1_CLK_ENABLE();
    __HAL_RCC_DMA2_CLK_ENABLE();

    switch (index) {
        case DRVP_UART_0: __HAL_RCC_USART1_CLK_ENABLE(); break;
        case DRVP_UART_1: __HAL_RCC_USART2_CLK_ENABLE(); break;
        case DRVP_UART_2: __HAL_RCC_USART3_CLK_ENABLE(); break;
        case DRVP_UART_3: __HAL_RCC_UART4_CLK_ENABLE();  break;
        case DRVP_UART_4: __HAL_RCC_UART5_CLK_ENABLE();  break;
        default: break;
    }
}

/* -------------------------------------------------------------------------
 * RX DMA 初始化（只做一次）：循环模式，外设地址固定为 DR，内存地址递增。
 * ----------------------------------------------------------------------- */
static int dma_rx_init(int index)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) {
        return UART_ERR_INVALID;
    }
    DMA_HandleTypeDef *hdma = &g_hdma_rx[index];
    UART_HandleTypeDef *h = hw->huart;

    hdma->Instance                 = hw->rx_dma_stream;
    hdma->Init.Channel             = hw->rx_dma_channel;
    hdma->Init.Direction           = DMA_PERIPH_TO_MEMORY;
    hdma->Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma->Init.MemInc              = DMA_MINC_ENABLE;
    hdma->Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma->Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma->Init.Mode                = DMA_CIRCULAR;
    hdma->Init.Priority            = DMA_PRIORITY_HIGH;
    hdma->Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    hdma->Init.FIFOThreshold       = DMA_FIFO_THRESHOLD_HALFFULL;
    hdma->Init.MemBurst            = DMA_MBURST_SINGLE;
    hdma->Init.PeriphBurst         = DMA_PBURST_SINGLE;

    if (HAL_DMA_Init(hdma) != HAL_OK) {
        return UART_ERR_NOSUPPORT;
    }
    __HAL_LINKDMA(h, hdmarx, *hdma);

    /* 与 USART 中断同优先级：两个生产者不会互相抢占，环形缓冲无需加锁 */
    HAL_NVIC_SetPriority(hw->rx_dma_irqn, 5, 0);
    HAL_NVIC_EnableIRQ(hw->rx_dma_irqn);
    return UART_OK;
}

/* 启动/重启循环接收（init 和 close 后再 open 都会调用） */
static int dma_rx_arm(int index)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) {
        return UART_ERR_INVALID;
    }

    /* DMA 总是从缓冲区 0 位置重新开始，上抛位置必须同步归零，
       否则重启后第一次中断会把上一轮的旧字节当成新数据抛出去。 */
    g_rx_dma_pos[index] = 0;

    if (HAL_UARTEx_ReceiveToIdle_DMA(hw->huart, g_rx_dma_buf[index],
                                     UART_RX_DMA_BUF_SIZE) != HAL_OK) {
        return UART_ERR_NOSUPPORT;
    }
    return UART_OK;
}

/* ------------------------------------------------------------------------- */
static int stm32_init(int index, uint32_t baudrate)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) {
        return UART_ERR_INVALID;
    }
    UART_HandleTypeDef *h = hw->huart;

    enable_periph_clocks(index);

    /* 配置 TX / RX 引脚为复用推挽 */
    GPIO_InitTypeDef gi;
    gi.Mode      = GPIO_MODE_AF_PP;
    gi.Pull      = GPIO_PULLUP;
    gi.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;

    gi.Alternate = hw->tx_af;
    gi.Pin       = hw->tx_pin;
    HAL_GPIO_Init(hw->tx_port, &gi);

    gi.Alternate = hw->rx_af;
    gi.Pin       = hw->rx_pin;
    HAL_GPIO_Init(hw->rx_port, &gi);

    /* 配置串口参数：8N1 */
    h->Instance          = hw->instance;
    h->Init.BaudRate     = baudrate;
    h->Init.WordLength   = UART_WORDLENGTH_8B;
    h->Init.StopBits     = UART_STOPBITS_1;
    h->Init.Parity       = UART_PARITY_NONE;
    h->Init.Mode         = UART_MODE_TX_RX;
    h->Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    h->Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(h) != HAL_OK) {
        return UART_ERR_NOSUPPORT;
    }

    /* USART 中断用于 IDLE 与错误事件；接收数据由 DMA 搬运 */
    HAL_NVIC_SetPriority(hw->irqn, 5, 0);
    HAL_NVIC_EnableIRQ(hw->irqn);

    /* 配置 DMA 并启动循环接收。注意：这里不能再把 g_rx_cb[index] 重置为
       uart_rx_none——drv 层在调用 init 之前已经注册好接收回调。 */
    int ret = dma_rx_init(index);
    if (ret != UART_OK) {
        return ret;
    }
    return dma_rx_arm(index);
}

static int stm32_open(int index)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) return UART_ERR_INVALID;
    __HAL_UART_ENABLE(hw->huart);

    /* close 过之后 RxState 回到 READY，需要重新武装 DMA 接收 */
    if (hw->huart->RxState == HAL_UART_STATE_READY) {
        return dma_rx_arm(index);
    }
    return UART_OK;
}

static int stm32_close(int index)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) return UART_ERR_INVALID;

    /* 停掉 DMA 与 IDLE 中断，避免关端口后仍有中断写入环形缓冲 */
    (void)HAL_UART_AbortReceive(hw->huart);
    __HAL_UART_DISABLE(hw->huart);
    return UART_OK;
}

static int stm32_write(int index, uint8_t dat)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) return UART_ERR_INVALID;
    UART_HandleTypeDef *h = hw->huart;

    /* 发送方向仍为阻塞单字节：F4 的 DR + 移位寄存器本身就有两级缓冲 */
    while (__HAL_UART_GET_FLAG(h, UART_FLAG_TXE) == RESET) {
        ;
    }
    h->Instance->DR = (uint8_t)dat;
    return UART_OK;
}

static int stm32_set_rx_callback(int index, drvp_uart_rx_cb_t cb)
{
    if (index < 0 || index >= DRVP_UART_MAX) return UART_ERR_INVALID;
    g_rx_cb[index] = (cb != NULL) ? cb : uart_rx_none;
    return UART_OK;
}

static int stm32_irq_enable(int index, drvp_uart_enable_t enable)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) return UART_ERR_INVALID;
    if (enable == DRVP_UART_ENABLE) {
        HAL_NVIC_EnableIRQ(hw->irqn);
    } else {
        HAL_NVIC_DisableIRQ(hw->irqn);
    }
    return UART_OK;
}

/* -------------------------------------------------------------------------
 * HAL 回调：把 DMA 循环缓冲中新到的字节逐字节上抛。
 *
 * HAL 在以下事件调用本回调，Size 均为“当前写指针位置”（循环缓冲下标）：
 *   - DMA 半传输：Size = N/2
 *   - DMA 传输完成：Size = N（取模后回到 0）
 *   - USART IDLE：Size = N - NDTR
 * 用“上次位置 -> 本次位置”的差值即可只取新增字节。
 * 运行在中断上下文，禁止阻塞。
 * ----------------------------------------------------------------------- */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    int index = get_uart_index(huart);
    if (index < 0) {
        return;
    }

    uint16_t pos  = (uint16_t)(Size % UART_RX_DMA_BUF_SIZE);
    uint16_t last = g_rx_dma_pos[index];

    while (last != pos) {
        g_rx_cb[index](index, g_rx_dma_buf[index][last]);
        last++;
        if (last == UART_RX_DMA_BUF_SIZE) {
            last = 0;
        }
    }
    g_rx_dma_pos[index] = pos;
}

/* 错误回调：ORE/FE/NE 等阻塞性错误会让 HAL 中止 DMA 接收，此处自动重启。
   非阻塞错误（如偶发噪声）时 RxState 仍为 BUSY_RX，接收继续，无需处理。 */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    int index = get_uart_index(huart);
    if (index < 0) {
        return;
    }
    if (huart->RxState == HAL_UART_STATE_READY) {
        (void)dma_rx_arm(index);
    }
}

/* -------------------------------------------------------------------------
 * 中断服务：USART 走 HAL 的状态机（IDLE / 错误），DMA 流走 HAL_DMA_IRQHandler
 * （半传输 / 传输完成 / 错误）。
 * ----------------------------------------------------------------------- */
void USART1_IRQHandler(void) { HAL_UART_IRQHandler(&g_huart[DRVP_UART_0]); }
void USART2_IRQHandler(void) { HAL_UART_IRQHandler(&g_huart[DRVP_UART_1]); }
void USART3_IRQHandler(void) { HAL_UART_IRQHandler(&g_huart[DRVP_UART_2]); }
void UART4_IRQHandler(void)  { HAL_UART_IRQHandler(&g_huart[DRVP_UART_3]); }
void UART5_IRQHandler(void)  { HAL_UART_IRQHandler(&g_huart[DRVP_UART_4]); }

void DMA1_Stream0_IRQHandler(void) { HAL_DMA_IRQHandler(&g_hdma_rx[DRVP_UART_4]); } /* UART5_RX  */
void DMA1_Stream1_IRQHandler(void) { HAL_DMA_IRQHandler(&g_hdma_rx[DRVP_UART_2]); } /* USART3_RX */
void DMA1_Stream2_IRQHandler(void) { HAL_DMA_IRQHandler(&g_hdma_rx[DRVP_UART_3]); } /* UART4_RX  */
void DMA1_Stream5_IRQHandler(void) { HAL_DMA_IRQHandler(&g_hdma_rx[DRVP_UART_1]); } /* USART2_RX */
void DMA2_Stream2_IRQHandler(void) { HAL_DMA_IRQHandler(&g_hdma_rx[DRVP_UART_0]); } /* USART1_RX */

/* ------------------------------------------------------------------------- */
const drvp_uart_t drvp_uart = {
    stm32_init,
    stm32_open,
    stm32_close,
    stm32_write,
    stm32_set_rx_callback,
    stm32_irq_enable
};
