#include "pipeline.h"

#include <stddef.h>
#include <string.h>

/* 短临界区与内存屏障：ARM 上用 CMSIS，主机单测时退化为空操作 */
#if defined(__arm__)
#include "cmsis_compiler.h"
#else
#define __DMB()          do { } while (0)
#define __disable_irq()  do { } while (0)
#define __get_PRIMASK()  0U
#define __set_PRIMASK(p) do { (void)(p); } while (0)
#endif

static inline uint32_t irq_lock(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

static inline void irq_unlock(uint32_t primask)
{
    __set_PRIMASK(primask);
}

/* =========================================================================
 * RX_Ring：逐字节接口，生产者只能写 head，消费者只能写 tail
 * ========================================================================= */
static uint8_t s_rx_buf[PIPELINE_RX_RING_SIZE];
static volatile uint32_t s_rx_head;
static volatile uint32_t s_rx_tail;

uint32_t pipeline_rx_count(void)
{
    return s_rx_head - s_rx_tail;
}

bool pipeline_rx_push(uint8_t byte)
{
    uint32_t head = s_rx_head;

    if ((head - s_rx_tail) >= PIPELINE_RX_RING_SIZE) {
        return false;
    }
    s_rx_buf[head % PIPELINE_RX_RING_SIZE] = byte;
    __DMB();
    uint32_t primask = irq_lock();
    s_rx_head = head + 1U;
    irq_unlock(primask);
    return true;
}

bool pipeline_rx_pop(uint8_t *byte)
{
    uint32_t tail = s_rx_tail;

    if (s_rx_head == tail) {
        return false;
    }
    __DMB();
    *byte = s_rx_buf[tail % PIPELINE_RX_RING_SIZE];
    uint32_t primask = irq_lock();
    s_rx_tail = tail + 1U;
    irq_unlock(primask);
    return true;
}

/* =========================================================================
 * 其余三个队列结构相同，用宏生成 push/pop/count
 * ========================================================================= */
#define PIPELINE_DEFINE_RING(prefix, type, capacity)                          \
    static type s_##prefix##_buf[capacity];                                   \
    static volatile uint32_t s_##prefix##_head;                               \
    static volatile uint32_t s_##prefix##_tail;                               \
                                                                              \
    uint32_t pipeline_##prefix##_count(void)                                  \
    {                                                                         \
        return s_##prefix##_head - s_##prefix##_tail;                         \
    }                                                                         \
                                                                              \
    bool pipeline_##prefix##_push(const type *item)                           \
    {                                                                         \
        uint32_t head = s_##prefix##_head;                                    \
        if ((head - s_##prefix##_tail) >= (capacity)) {                       \
            return false;                                                     \
        }                                                                     \
        s_##prefix##_buf[head % (capacity)] = *item;                          \
        __DMB();                                                              \
        uint32_t primask = irq_lock();                                        \
        s_##prefix##_head = head + 1U;                                        \
        irq_unlock(primask);                                                  \
        return true;                                                          \
    }                                                                         \
                                                                              \
    bool pipeline_##prefix##_pop(type *item)                                  \
    {                                                                         \
        uint32_t tail = s_##prefix##_tail;                                    \
        if (s_##prefix##_head == tail) {                                      \
            return false;                                                     \
        }                                                                     \
        __DMB();                                                              \
        *item = s_##prefix##_buf[tail % (capacity)];                          \
        uint32_t primask = irq_lock();                                        \
        s_##prefix##_tail = tail + 1U;                                        \
        irq_unlock(primask);                                                  \
        return true;                                                          \
    }

PIPELINE_DEFINE_RING(cmd,   cmd_msg_t, PIPELINE_CMD_QUEUE_DEPTH)
PIPELINE_DEFINE_RING(point, point_t,   PIPELINE_POINT_QUEUE_DEPTH)
PIPELINE_DEFINE_RING(angle, angle_t,   PIPELINE_ANGLE_QUEUE_DEPTH)

/* =========================================================================
 * FrameBuf：task_encode 发布，DMA ISR 取走
 * ========================================================================= */
static uint32_t s_frame_buf[PIPELINE_FRAME_WORDS];
static volatile uint8_t s_frame_ready;

void pipeline_frame_publish(const uint32_t frame[PIPELINE_FRAME_WORDS])
{
    memcpy(s_frame_buf, frame, sizeof(s_frame_buf));
    __DMB();                 /* 数据先落地，再置标志 */
    s_frame_ready = 1U;
}

const uint32_t *pipeline_frame_take(void)
{
    if (s_frame_ready == 0U) {
        return NULL;
    }
    s_frame_ready = 0U;
    __DMB();
    return s_frame_buf;
}

/* ========================================================================= */
void pipeline_init(void)
{
    uint32_t primask = irq_lock();

    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_cmd_head = 0U;
    s_cmd_tail = 0U;
    s_point_head = 0U;
    s_point_tail = 0U;
    s_angle_head = 0U;
    s_angle_tail = 0U;

    memset(s_frame_buf, 0, sizeof(s_frame_buf));
    s_frame_ready = 0U;

    irq_unlock(primask);
}
