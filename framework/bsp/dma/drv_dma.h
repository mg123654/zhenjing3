#ifndef DRV_DMA_H
#define DRV_DMA_H

#include "drvp_dma.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * drv_dma —— DMA 公共 API 层（芯片无关，通用化）
 *
 *   把 drvp 的寄存器级操作封装成“配置 + 生命周期 + 状态查询”的完整语义，
 *   内部维护每流的状态机与 app 回调。drv 层不出现 GPIO / BSRR / TIM2 等
 *   具体硬件字样——dst 传 &GPIOB->BSRR 还是 &SPI1->DR，对本层完全透明。
 *
 *   实例模型：与 uart/gpio 的全局单例不同，DMA 可同时跑多个流，因此
 *   app 用“句柄”引用一次传输：init 返回句柄（>=0），其余 API 传句柄。
 *   句柄值即底层流编号，但 app 不应依赖该事实。
 *
 *   注意：带 _wait 后缀的接口内部轮询，禁止在中断上下文调用。
 * ========================================================================= */

/* 一次传输的 app 配置（全逻辑字段，不含硬件三元组） */
typedef struct {
    drvp_dma_dir_t    dir;
    drvp_dma_trig_t   trigger;
    void             *src;
    void             *dst;
    uint32_t          len;
    drvp_dma_width_t  src_width;
    drvp_dma_width_t  dst_width;
    uint8_t           src_inc;
    uint8_t           dst_inc;
    uint8_t           circular;

    /* 事件回调（均运行在中断上下文，禁止阻塞；可置 NULL） */
    void (*cb_done)(int handle, void *ctx);
    void (*cb_half)(int handle, void *ctx);
    void (*cb_error)(int handle, void *ctx);
    void *cb_ctx;
} drv_dma_config_t;

/* 状态机 */
typedef enum {
    DRV_DMA_IDLE = 0,   /* 未启动 / 已停止 */
    DRV_DMA_BUSY,       /* 传输中 */
    DRV_DMA_DONE,       /* 单次传输完成（循环模式不会进入此态） */
    DRV_DMA_ERROR       /* 出错，需 clear_flag 后才能再次 start */
} drv_dma_state_t;

/* 错误原因 */
typedef enum {
    DRV_DMA_ERR_NONE = 0,
    DRV_DMA_ERR_TE,     /* 传输错误 Transfer Error */
    DRV_DMA_ERR_DME,    /* 直接模式错误 Direct Mode Error */
    DRV_DMA_ERR_FE      /* FIFO 错误 FIFO Error */
} drv_dma_err_t;

typedef struct {
    /* 返回句柄（>=0）成功；<0 失败（参见 DMA_ERR_*） */
    int  (*init)(const drv_dma_config_t *cfg);
    void (*deinit)(int handle);

    /* 启动：异步（完成靠回调）/ 同步（阻塞到完成或超时，timeout 单位为循环次数） */
    int  (*start)(int handle);
    int  (*start_wait)(int handle, uint32_t timeout);

    /* 停止：立即 / 等硬件完全停下（EN 清零） */
    void (*stop)(int handle);
    void (*stop_wait)(int handle);

    /* 查询 */
    drv_dma_state_t (*get_state)(int handle);
    uint32_t        (*remaining)(int handle);   /* 剩余未传输项数 */
    int             (*is_busy)(int handle);      /* 0=空闲，1=忙 */
    drv_dma_err_t   (*get_error)(int handle);
    void            (*clear_flag)(int handle);   /* 清错误标志，ERROR→IDLE */
} drv_dma_t;

/* 对外实例：dma->init(&cfg) / dma->start(h) …… */
extern drv_dma_t *dma;

#ifdef __cplusplus
}
#endif

#endif /* DRV_DMA_H */