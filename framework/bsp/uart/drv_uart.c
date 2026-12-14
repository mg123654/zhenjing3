/**
 * @file    drv_uart.c
 * @brief   drv_uart 公共 API 层实现：把 drvp 的逐字节回调灌入环形缓冲区，
 *          向上层提供 read / clr_rxbuf 等软件语义。
 */
#include "drv_uart.h"
#include "loopbuf.h"

#define DRV_UART_RXBUF_SIZE   1024   /* 每个串口接收缓冲区容量 */

static loopbuf_t *lb_uart_rx[DRVP_UART_MAX];   /* 每个串口一个环形缓冲 */

static void (*rx_event[DRVP_UART_MAX])(bool received);

static int drv_bind_rx(int index, loopbuf_t *buffer, void (*event)(bool received))
{
    if (index < 0 || index >= DRVP_UART_MAX || !buffer || lb_uart_rx[index]) {
        return UART_ERR_INVALID;
    }
    lb_uart_rx[index] = buffer;
    rx_event[index] = event;
    return UART_OK;
}

/* drvp 接收中断回调：把单字节扔进对应串口的环形缓冲。运行在中断上下文。 */
static void recv_callback(int index, int dat)
{
    if (index < 0 || index >= DRVP_UART_MAX) {
        return;
    }
    if (lb_uart_rx[index] != NULL) {
        uint8_t byte = (uint8_t)dat;
        bool received = dat >= 0 && loopbuf_write(lb_uart_rx[index], &byte, 1) == 1;
        if (rx_event[index]) rx_event[index](received);
    }
}

static int drv_init(int index, uint32_t baudrate)
{
    if (index < 0 || index >= DRVP_UART_MAX) {
        return UART_ERR_INVALID;
    }

    /* 懒创建：该串口的接收缓冲区尚未分配时才建 */
    if (lb_uart_rx[index] == NULL) {
        lb_uart_rx[index] = loopbuf_init(DRV_UART_RXBUF_SIZE);
        if (lb_uart_rx[index] == NULL) {
            return UART_ERR_NOMEM;
        }
    }

    /* 先装回调再初始化外设，避免外设已开但回调未就绪丢失首个字节 */
    drvp_uart.set_rx_callback(index, recv_callback);
    return drvp_uart.init(index, baudrate);
}

static int drv_open(int index)
{
    return drvp_uart.open(index);
}

static int drv_close(int index)
{
    return drvp_uart.close(index);
}

static int drv_write(int index, uint8_t dat)
{
    return drvp_uart.write(index, dat);
}

static void drv_start_tx(int index, drvp_uart_tx_cb_t next)
{
    drvp_uart.start_tx(index, next);
}

static int drv_read(int index, void *buf, uint32_t len)
{
    if (index < 0 || index >= DRVP_UART_MAX) {
        return UART_ERR_INVALID;
    }
    if (lb_uart_rx[index] == NULL) {
        return 0;
    }
    return (int)loopbuf_read(lb_uart_rx[index], buf, len);
}

static int drv_clr_rxbuf(int index)
{
    if (index < 0 || index >= DRVP_UART_MAX) {
        return UART_ERR_INVALID;
    }
    loopbuf_discard(lb_uart_rx[index]);
    return UART_OK;
}

static int drv_irq_enable(int index, drvp_uart_enable_t enable)
{
    return drvp_uart.irq_enable(index, enable);
}

/* 封装对外实例 */
static drv_uart_t do_drv_uart = {
    drv_init,
    drv_open,
    drv_close,
    drv_write,
    drv_read,
    drv_clr_rxbuf,
    drv_irq_enable,
    drv_bind_rx,
    drv_start_tx
};
drv_uart_t *uart = &do_drv_uart;
