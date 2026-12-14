#ifndef DRVP_UART_H
#define DRVP_UART_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * drvp_uart —— 串口硬件抽象层契约
 *   本层只负责寄存器 / HAL 操作。
 *   F4 的 USART 没有硬件 FIFO，接收方向用 DMA 循环缓冲（256 字节）作为
 *   “硬件 FIFO” 暂存，再通过回调逐字节上抛给 drv 层，由 drv 层做环形缓冲。
 * ========================================================================= */

/* 串口索引号（对上层隐藏具体外设名） */
typedef enum {
    DRVP_UART_0 = 0,   /* USART1 : PA9(TX) / PA10(RX) */
    DRVP_UART_1,       /* USART2 : PA2(TX) / PA3(RX)  */
    DRVP_UART_2,       /* USART3 : PB10(TX)/ PB11(RX) */
    DRVP_UART_3,       /* UART4  : PC10(TX)/ PC11(RX) */
    DRVP_UART_4,       /* UART5  : PC12(TX)/ PD2(RX)  */
    DRVP_UART_MAX
} drvp_uart_index_t;

/* 外设 / 中断开关 */
typedef enum {
    DRVP_UART_DISABLE = 0,
    DRVP_UART_ENABLE  = 1
} drvp_uart_enable_t;

/* 错误码 */
enum {
    UART_OK          = 0,
    UART_ERR_INVALID = -1,   /* index 非法等 */
    UART_ERR_NOMEM   = -2,   /* 资源分配失败 */
    UART_ERR_NOSUPPORT = -3  /* 配置不支持 */
};

/* 接收回调：每收到 1 字节调用一次。注意：运行在中断上下文，禁止阻塞。 */
/* dat < 0 表示接收错误，TX 回调返回 false 时关闭 TXE 中断。 */
typedef void (*drvp_uart_rx_cb_t)(int index, int dat);
typedef bool (*drvp_uart_tx_cb_t)(uint8_t *byte);

typedef struct {
    int (*init)(int index, uint32_t baudrate);
    int (*open)(int index);
    int (*close)(int index);
    int (*write)(int index, uint8_t dat);              /* 阻塞发送单字节 */
    int (*set_rx_callback)(int index, drvp_uart_rx_cb_t cb);
    int (*irq_enable)(int index, drvp_uart_enable_t enable);
    void (*start_tx)(int index, drvp_uart_tx_cb_t next);
} drvp_uart_t;

/* 平台实例：drv 层 / 上层通过此对象调用 */
extern const drvp_uart_t drvp_uart;

#ifdef __cplusplus
}
#endif

#endif /* DRVP_UART_H */