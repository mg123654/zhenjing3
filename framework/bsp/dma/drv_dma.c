/**
 * @file    drv_dma.c
 * @brief   drv_dma 公共 API 层实现：在 drvp 之上维护每流状态机，
 *          把 drvp 的硬件事件翻译成 app 回调，对外提供完整生命周期语义。
 */
#include "drv_dma.h"
#include <stddef.h>

#define DRV_DMA_STREAMS   16

typedef struct {
    uint8_t              claimed;
    uint8_t              circular;
    volatile drv_dma_state_t state;
    volatile drv_dma_err_t   err;
    void (*cb_done)(int handle, void *ctx);
    void (*cb_half)(int handle, void *ctx);
    void (*cb_error)(int handle, void *ctx);
    void *cb_ctx;
} drv_dma_st_t;

static drv_dma_st_t g_st[DRV_DMA_STREAMS];

static int valid_handle(int h) { return (h >= 0 && h < DRV_DMA_STREAMS); }

/* drvp 事件回调：运行在中断上下文，只做最小工作——更新状态 + 调 app 回调。 */
static void drv_dma_event_cb(int stream, drvp_dma_evt_t evt, void *ctx)
{
    (void)ctx;
    if (!valid_handle(stream)) {
        return;
    }
    drv_dma_st_t *st = &g_st[stream];

    switch (evt) {
        case DRVP_DMA_EVT_TC:
            if (!st->circular) {
                st->state = DRV_DMA_DONE;   /* 循环模式持续运行，保持 BUSY */
            }
            if (st->cb_done != NULL) {
                st->cb_done(stream, st->cb_ctx);
            }
            break;
        case DRVP_DMA_EVT_HT:
            if (st->cb_half != NULL) {
                st->cb_half(stream, st->cb_ctx);
            }
            break;
        case DRVP_DMA_EVT_ERR:
        default:
            st->state = DRV_DMA_ERROR;
            st->err   = DRV_DMA_ERR_TE;
            if (st->cb_error != NULL) {
                st->cb_error(stream, st->cb_ctx);
            }
            break;
    }
}

static int drv_init(const drv_dma_config_t *cfg)
{
    if (cfg == NULL || cfg->len == 0) {
        return DMA_ERR_INVALID;
    }

    int stream = drvp_dma.map_trigger(cfg->trigger);
    if (stream < 0) {
        return DMA_ERR_NOSUPPORT;
    }
    if (g_st[stream].claimed) {
        return DMA_ERR_BUSY;
    }

    /* 先登记状态与回调，再下发硬件，避免硬件先跑而回调未就绪 */
    drv_dma_st_t *st = &g_st[stream];
    st->claimed  = 1;
    st->circular = cfg->circular;
    st->state    = DRV_DMA_IDLE;
    st->err      = DRV_DMA_ERR_NONE;
    st->cb_done  = cfg->cb_done;
    st->cb_half  = cfg->cb_half;
    st->cb_error = cfg->cb_error;
    st->cb_ctx   = cfg->cb_ctx;

    drvp_dma_config_t pc;
    pc.dir       = cfg->dir;
    pc.trigger   = cfg->trigger;
    pc.src       = cfg->src;
    pc.dst       = cfg->dst;
    pc.len       = cfg->len;
    pc.src_width = cfg->src_width;
    pc.dst_width = cfg->dst_width;
    pc.src_inc   = cfg->src_inc;
    pc.dst_inc   = cfg->dst_inc;
    pc.circular  = cfg->circular;
    pc.half_irq  = (cfg->cb_half != NULL) ? 1 : 0;

    int rc = drvp_dma.init(stream, &pc);
    /* 平台初始化将回调复位为 cb_none，必须在初始化后、开流前绑定。 */
    if (rc == DMA_OK) {
        rc = drvp_dma.set_callback(stream, drv_dma_event_cb, NULL);
        if (rc != DMA_OK) drvp_dma.deinit(stream);
    }
    if (rc != DMA_OK) {
        st->claimed = 0;
        return rc;
    }
    return stream;   /* 句柄 = 流编号 */
}

static void drv_deinit(int handle)
{
    if (!valid_handle(handle)) {
        return;
    }
    drvp_dma.deinit(handle);
    drv_dma_st_t *st = &g_st[handle];
    st->claimed = 0;
    st->state   = DRV_DMA_IDLE;
    st->err     = DRV_DMA_ERR_NONE;
}

static int drv_start(int handle)
{
    if (!valid_handle(handle) || !g_st[handle].claimed) {
        return DMA_ERR_INVALID;
    }
    if (g_st[handle].state == DRV_DMA_BUSY) {
        return DMA_ERR_BUSY;
    }
    g_st[handle].err = DRV_DMA_ERR_NONE;
    int rc = drvp_dma.start(handle);
    if (rc != DMA_OK) {
        return rc;
    }
    g_st[handle].state = DRV_DMA_BUSY;
    return DMA_OK;
}

static int drv_start_wait(int handle, uint32_t timeout)
{
    if (!valid_handle(handle) || !g_st[handle].claimed) {
        return DMA_ERR_INVALID;
    }
    if (g_st[handle].circular) {
        return DMA_ERR_INVALID;   /* 循环模式无“完成”可言，不能等 */
    }
    int rc = drv_start(handle);
    if (rc != DMA_OK) {
        return rc;
    }
    /* 阻塞到状态离开 BUSY（DONE / ERROR）或超时。禁止在中断里调用。 */
    while (timeout--) {
        if (g_st[handle].state != DRV_DMA_BUSY) {
            break;
        }
    }
    if (g_st[handle].state == DRV_DMA_DONE) {
        return DMA_OK;
    }
    if (g_st[handle].state == DRV_DMA_ERROR) {
        return DMA_ERR_INVALID;
    }
    return DMA_ERR_TIMEOUT;
}

static void drv_stop(int handle)
{
    if (!valid_handle(handle) || !g_st[handle].claimed) {
        return;
    }
    drvp_dma.stop(handle);
    g_st[handle].state = DRV_DMA_IDLE;
}

static void drv_stop_wait(int handle)
{
    if (!valid_handle(handle) || !g_st[handle].claimed) {
        return;
    }
    drvp_dma.stop_wait(handle);
    g_st[handle].state = DRV_DMA_IDLE;
}

static drv_dma_state_t drv_get_state(int handle)
{
    if (!valid_handle(handle)) {
        return DRV_DMA_IDLE;
    }
    return g_st[handle].state;
}

static uint32_t drv_remaining(int handle)
{
    if (!valid_handle(handle)) {
        return 0;
    }
    return drvp_dma.remaining(handle);
}

static int drv_is_busy(int handle)
{
    return (valid_handle(handle) && g_st[handle].state == DRV_DMA_BUSY) ? 1 : 0;
}

static drv_dma_err_t drv_get_error(int handle)
{
    if (!valid_handle(handle)) {
        return DRV_DMA_ERR_NONE;
    }
    return g_st[handle].err;
}

static void drv_clear_flag(int handle)
{
    if (!valid_handle(handle)) {
        return;
    }
    /* 错误标志已在 drvp ISR 中清过；这里复位 drv 侧状态，允许重新 start */
    g_st[handle].state = DRV_DMA_IDLE;
    g_st[handle].err   = DRV_DMA_ERR_NONE;
}

/* 封装对外实例 */
static drv_dma_t do_drv_dma = {
    drv_init,
    drv_deinit,
    drv_start,
    drv_start_wait,
    drv_stop,
    drv_stop_wait,
    drv_get_state,
    drv_remaining,
    drv_is_busy,
    drv_get_error,
    drv_clear_flag,
};
drv_dma_t *dma = &do_drv_dma;
