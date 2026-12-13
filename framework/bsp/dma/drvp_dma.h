#ifndef DRVP_DMA_H
#define DRVP_DMA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * drvp_dma —— DMA 硬件抽象层契约（STM32F4 专属）
 *
 *   本层只负责 DMA 控制器寄存器操作 + 流中断分发，不关心数据搬去哪里、
 *   由谁触发。上层（drv_dma）把“配置结构体 + 回调”翻译成对本层的调用。
 *
 *   流编号约定：0..7 = DMA1 Stream0..7，8..15 = DMA2 Stream0..7。
 *   “trigger → (流, 通道)” 的硬件映射在 drvp_dma.c 中静态查表，
 *   移植到其它 F4 子型号时只改那张表。
 * ========================================================================= */

/* 传输方向 */
typedef enum {
    DRVP_DMA_P2M = 0,   /* 外设 → 内存（收） */
    DRVP_DMA_M2P = 1,   /* 内存 → 外设（发） */
    DRVP_DMA_M2M = 2    /* 内存 → 内存（自由跑，仅 DMA2） */
} drvp_dma_dir_t;

/* 数据宽度（源 / 目的各自独立） */
typedef enum {
    DRVP_DMA_WIDTH_BYTE = 0,
    DRVP_DMA_WIDTH_HALF = 1,
    DRVP_DMA_WIDTH_WORD = 2
} drvp_dma_width_t;

/* 触发源：决定走哪个流 / 通道（硬件映射写死）。
 * 最小集先支持自由跑 + 常用定时器更新事件；
 * 未列出的 trigger，drv_dma_init 返回 -2（不支持）。 */
typedef enum {
    DRVP_DMA_TRIG_MEM2MEM = 0,  /* 无触发，MEM2MEM 全速搬（仅 DMA2） */
    DRVP_DMA_TRIG_TIM1_UP,      /* TIM1 更新事件触发 → DMA2 Stream5 Ch6 */
    DRVP_DMA_TRIG_TIM2_UP,      /* TIM2 更新事件触发 */
    DRVP_DMA_TRIG_TIM3_UP,      /* TIM3 更新事件触发 */
    DRVP_DMA_TRIG_MAX
} drvp_dma_trig_t;

/* 中断事件（drvp 上报给 drv） */
typedef enum {
    DRVP_DMA_EVT_TC,    /* 传输完成 Transfer Complete */
    DRVP_DMA_EVT_HT,    /* 半传输 Half Transfer */
    DRVP_DMA_EVT_ERR    /* 错误（TE / DME / FE 任一） */
} drvp_dma_evt_t;

/* 错误码（drv / drvp 共用） */
enum {
    DMA_OK            = 0,
    DMA_ERR_INVALID   = -1,   /* 句柄 / 参数非法 */
    DMA_ERR_NOSUPPORT = -2,   /* trigger 不支持 / 配置不支持 */
    DMA_ERR_BUSY      = -3,   /* 流被占用或正在传输 */
    DMA_ERR_TIMEOUT   = -4    /* 同步等待超时 */
};

/* 一次传输的底层配置（drv 填好后整体下发） */
typedef struct {
    drvp_dma_dir_t    dir;
    drvp_dma_trig_t   trigger;
    void             *src;
    void             *dst;
    uint32_t          len;         /* 要传输的数据项数（= NDTR） */
    drvp_dma_width_t  src_width;
    drvp_dma_width_t  dst_width;
    uint8_t           src_inc;     /* 源地址自增 */
    uint8_t           dst_inc;     /* 目的地址自增 */
    uint8_t           circular;    /* 循环模式 */
    uint8_t           half_irq;    /* 是否开半传输中断 */
} drvp_dma_config_t;

/* 事件回调：运行在中断上下文，禁止阻塞。 */
typedef void (*drvp_dma_cb_t)(int stream, drvp_dma_evt_t evt, void *ctx);

typedef struct {
    /* 查表：trigger 映射到流编号（0..15），不支持返回 -1 */
    int  (*map_trigger)(drvp_dma_trig_t trig);
    /* 配置寄存器（不开流）；返回 0 成功，<0 失败 */
    int  (*init)(int stream, const drvp_dma_config_t *cfg);
    /* 释放流（关流 + 关 NVIC） */
    void (*deinit)(int stream);
    /* 开流（重装载 NDTR，可重复触发）；返回 0 成功 */
    int  (*start)(int stream);
    /* 立即关流（不等硬件收尾） */
    void (*stop)(int stream);
    /* 关流并轮询到 EN 位清零，保证可重新配置 */
    void (*stop_wait)(int stream);
    /* 读剩余未传输项数（NDTR） */
    uint32_t (*remaining)(int stream);
    /* 注册该流的事件回调 */
    int  (*set_callback)(int stream, drvp_dma_cb_t cb, void *ctx);
} drvp_dma_t;

/* 平台实例：drv 层通过此对象调用 */
extern const drvp_dma_t drvp_dma;

#ifdef __cplusplus
}
#endif

#endif /* DRVP_DMA_H */