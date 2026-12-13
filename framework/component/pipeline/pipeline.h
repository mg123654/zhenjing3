#ifndef PIPELINE_H
#define PIPELINE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * pipeline —— 点数据流水线的共享缓冲与队列（Component 层，单生产者/单消费者）
 *
 *   任务之间不共享可改全局变量，只通过本模块的队列传递数据：
 *     RX_Ring    : UART ISR/DMA → task_parse   （字节）
 *     CmdQueue   : task_parse   → task_cmd     （cmd_msg_t）
 *     PointQueue : task_cmd     → task_calib   （point_t）
 *     AngleQueue : task_calib   → task_encode  （angle_t）
 *     FrameBuf   : task_encode  → DMA ISR      （PIPELINE_FRAME_WORDS 个 BSRR 字）
 *
 *   所有 push/pop 都不阻塞：满/空只返回 false，丢弃、计数或等待的策略
 *   由调用者决定。缓冲全部静态分配，不使用动态内存。
 *
 *   DmaBuf 的 A/B 双分区和 BSRR 硬件细节不在这里，属于 App 输出层（app_dma）。
 * ========================================================================= */

typedef struct {
    uint16_t x;     /* 0.02 mm/LSB */
    uint16_t y;     /* 0.02 mm/LSB */
    uint16_t h;     /* 0.1 mm/LSB  */
} point_t;

typedef struct {
    float theta_x;  /* rad */
    float theta_y;  /* rad */
} angle_t;

typedef struct {
    uint8_t cmd;
    uint8_t len;                    /* payload 有效字节数 */
    uint8_t payload[64];
} cmd_msg_t;

#define PIPELINE_RX_RING_SIZE        2048U
#define PIPELINE_CMD_QUEUE_DEPTH      100U
#define PIPELINE_POINT_QUEUE_DEPTH   1024U
#define PIPELINE_ANGLE_QUEUE_DEPTH     32U
#define PIPELINE_FRAME_WORDS           20U

/* 初始化：清空所有队列/缓冲，frame_ready 归零 */
void pipeline_init(void);

/* RX_Ring */
bool     pipeline_rx_push(uint8_t byte);
bool     pipeline_rx_pop(uint8_t *byte);
uint32_t pipeline_rx_count(void);

/* CmdQueue */
bool     pipeline_cmd_push(const cmd_msg_t *msg);
bool     pipeline_cmd_pop(cmd_msg_t *msg);
uint32_t pipeline_cmd_count(void);

/* PointQueue */
bool     pipeline_point_push(const point_t *pt);
bool     pipeline_point_pop(point_t *pt);
uint32_t pipeline_point_count(void);

/* AngleQueue */
bool     pipeline_angle_push(const angle_t *a);
bool     pipeline_angle_pop(angle_t *a);
uint32_t pipeline_angle_count(void);

/* FrameBuf：publish 拷入最新一帧并置标志；take 无新帧返回 NULL，
 * 否则返回内部帧指针并清标志。调用者须立即拷走，指针在下一次 publish 后失效。 */
void            pipeline_frame_publish(const uint32_t frame[PIPELINE_FRAME_WORDS]);
const uint32_t *pipeline_frame_take(void);

#ifdef __cplusplus
}
#endif

#endif /* PIPELINE_H */
