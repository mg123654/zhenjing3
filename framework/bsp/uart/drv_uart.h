#ifndef DRV_UART_H
#define DRV_UART_H

#include "drvp_uart.h"
#include "loopbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * drv_uart —— 串口公共 API 层
 *   在 drvp_uart 之上叠加环形缓冲区：接收中断把字节写入 ring buffer，
 *   上层调用 read 从 ring buffer 取数据，实现“中断收 / 主循环读”的解耦。
 *
 *   注意：与 GPIO 不同，drv_uart_t 与 drvp_uart_t 不是同一个类型——
 *   drv 多了 read / clr_rxbuf（软件能力），少了 set_rx_callback（内部用）。
 *   这正是 drv 层存在价值的体现：它提供了硬件层不具备的软件语义。
 * ========================================================================= */

typedef struct {
    int (*init)(int index, uint32_t baudrate);
    int (*open)(int index);
    int (*close)(int index);
    int (*write)(int index, uint8_t dat);
    int (*read)(int index, void *buf, uint32_t len);  /* 返回实际读到的字节数 */
    int (*clr_rxbuf)(int index);                       /* 清空接收环形缓冲 */
    int (*irq_enable)(int index, drvp_uart_enable_t enable);
    /* 初始化前可绑定调用方持有的接收环。 */
    int (*bind_rx)(int index, loopbuf_t *buffer, void (*event)(bool received));
    void (*start_tx)(int index, drvp_uart_tx_cb_t next);
} drv_uart_t;

/* 对外实例：uart->read(0, buf, 100); */
extern drv_uart_t *uart;

#ifdef __cplusplus
}
#endif

#endif /* DRV_UART_H */
