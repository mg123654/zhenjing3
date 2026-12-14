/**
 * @file    drvp_uart.c
 * @brief   drvp_uart 的 STM32F4 实现：负责寄存器/HAL 操作 + 中断服务。
 *
 * 中断服务函数（USART1_IRQHandler ... UART5_IRQHandler）直接定义在本文件，
 * 以保持 drvp 层自包含。注意：若后续用 CubeMX 重新生成工程并勾选了串口，
 * stm32f4xx_it.c 中会出现同名函数，造成重复符号——届时删掉 it.c 里的即可。
 */
#include "drvp_uart.h"
#include "stm32f4xx_hal.h"

/* -------------------------------------------------------------------------
 * 每个串口的硬件描述：句柄、实例、中断号、TX/RX 引脚
 * 顺序与 drvp_uart_index_t 一一对应（位置初始化）。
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
} uart_hw_t;

static UART_HandleTypeDef g_huart[DRVP_UART_MAX];

static const uart_hw_t g_uart_map[DRVP_UART_MAX] = {
    /* 0: USART1 */
    { &g_huart[0], USART1, USART1_IRQn, GPIOA, GPIO_PIN_9,  GPIO_AF7_USART1, GPIOA, GPIO_PIN_10, GPIO_AF7_USART1 },
    /* 1: USART2 */
    { &g_huart[1], USART2, USART2_IRQn, GPIOA, GPIO_PIN_2,  GPIO_AF7_USART2, GPIOA, GPIO_PIN_3,  GPIO_AF7_USART2 },
    /* 2: USART3 */
    { &g_huart[2], USART3, USART3_IRQn, GPIOB, GPIO_PIN_10, GPIO_AF7_USART3, GPIOB, GPIO_PIN_11, GPIO_AF7_USART3 },
    /* 3: UART4  */
    { &g_huart[3], UART4,  UART4_IRQn,  GPIOC, GPIO_PIN_10, GPIO_AF8_UART4,  GPIOC, GPIO_PIN_11, GPIO_AF8_UART4  },
    /* 4: UART5  */
    { &g_huart[4], UART5,  UART5_IRQn,  GPIOC, GPIO_PIN_12, GPIO_AF8_UART5,  GPIOD, GPIO_PIN_2,  GPIO_AF8_UART5  },
};

static const uart_hw_t *get_uart(int index)
{
    if (index < 0 || index >= DRVP_UART_MAX) {
        return NULL;
    }
    return &g_uart_map[index];
}

/* 接收回调表（默认空回调，保证调用安全） */
static void uart_rx_none(int index, int dat)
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

    switch (index) {
        case DRVP_UART_0: __HAL_RCC_USART1_CLK_ENABLE(); break;
        case DRVP_UART_1: __HAL_RCC_USART2_CLK_ENABLE(); break;
        case DRVP_UART_2: __HAL_RCC_USART3_CLK_ENABLE(); break;
        case DRVP_UART_3: __HAL_RCC_UART4_CLK_ENABLE();  break;
        case DRVP_UART_4: __HAL_RCC_UART5_CLK_ENABLE();  break;
        default: break;
    }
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

    /* 打开接收数据寄存器非空中断 + NVIC */
    __HAL_UART_ENABLE_IT(h, UART_IT_RXNE);
    /* USART1 可被优先级 5 的输出 DMA 抢占。 */
    HAL_NVIC_SetPriority(hw->irqn, hw->irqn == USART1_IRQn ? 6 : 5, 0);
    HAL_NVIC_EnableIRQ(hw->irqn);

    return UART_OK;
}

static int stm32_open(int index)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) return UART_ERR_INVALID;
    __HAL_UART_ENABLE(hw->huart);
    return UART_OK;
}

static int stm32_close(int index)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) return UART_ERR_INVALID;
    __HAL_UART_DISABLE(hw->huart);
    return UART_OK;
}

static int stm32_write(int index, uint8_t dat)
{
    const uart_hw_t *hw = get_uart(index);
    if (hw == NULL) return UART_ERR_INVALID;
    UART_HandleTypeDef *h = hw->huart;

    /* 与教程一致：阻塞等待发送数据寄存器空，再写入 */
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
 * 中断分发：所有串口 ISR 共用，按 index 取数据并上抛回调。
 * RXNE 置位时读 DR（自动清 RXNE）；若有 ORE 溢出，按“读 SR 再读 DR”清除。
 * ----------------------------------------------------------------------- */
static drvp_uart_tx_cb_t tx_next[DRVP_UART_MAX];

static void stm32_start_tx(int index, drvp_uart_tx_cb_t next)
{
    const uart_hw_t *hw = get_uart(index);
    if (!hw || !next) return;
    tx_next[index] = next;
    __HAL_UART_ENABLE_IT(hw->huart, UART_IT_TXE);
}

static void uart_irq_dispatch(int index)
{
    const uart_hw_t *hw = get_uart(index);
    if (!hw) return;
    UART_HandleTypeDef *h = hw->huart;
    uint32_t sr = h->Instance->SR;
    const uint32_t errors = USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE;
    if (sr & (USART_SR_RXNE | errors)) {
        uint8_t byte = (uint8_t)h->Instance->DR;
        g_rx_cb[index](index, (sr & errors) ? -1 : byte);
    }
    if ((sr & USART_SR_TXE) && (h->Instance->CR1 & USART_CR1_TXEIE)) {
        uint8_t byte;
        if (tx_next[index] && tx_next[index](&byte)) {
            h->Instance->DR = byte;
        } else {
            __HAL_UART_DISABLE_IT(h, UART_IT_TXE);
        }
    }
}

void USART1_IRQHandler(void) { uart_irq_dispatch(DRVP_UART_0); }
void USART2_IRQHandler(void) { uart_irq_dispatch(DRVP_UART_1); }
void USART3_IRQHandler(void) { uart_irq_dispatch(DRVP_UART_2); }
void UART4_IRQHandler(void)  { uart_irq_dispatch(DRVP_UART_3); }
void UART5_IRQHandler(void)  { uart_irq_dispatch(DRVP_UART_4); }

/* ------------------------------------------------------------------------- */
const drvp_uart_t drvp_uart = {
    stm32_init,
    stm32_open,
    stm32_close,
    stm32_write,
    stm32_set_rx_callback,
    stm32_irq_enable,
    stm32_start_tx
};
