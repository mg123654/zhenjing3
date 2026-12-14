#ifndef LOOPBUF_H
#define LOOPBUF_H

#include <stdint.h>
#include <stddef.h>   /* NULL / size_t */

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * 环形缓冲区（loop buffer）— 软件层通用组件
 *
 * 职责：在中断（生产者）与主循环（消费者）之间安全地搬运字节。
 *   - 生产者（如串口接收中断）调用 loopbuf_write 写入
 *   - 消费者（主循环）调用 loopbuf_read 取出
 *
 * 每个实例限一个写者和一个读者。静态存储和整条消息 API 见 loopbuf_static.h。
 * ========================================================================= */

typedef struct loopbuf loopbuf_t;

/* 创建一个容量为 size 字节的环形缓冲区，失败返回 NULL */
loopbuf_t *loopbuf_init(uint32_t size);

/* 仅销毁 loopbuf_init 创建的动态实例 */
void loopbuf_free(loopbuf_t *lb);

/* 写入 len 字节，返回实际写入的字节数（缓冲区满时会少于 len） */
uint32_t loopbuf_write(loopbuf_t *lb, const void *buf, uint32_t len);

/* 读出 len 字节，返回实际读出的字节数（缓冲区空时返回 0） */
uint32_t loopbuf_read(loopbuf_t *lb, void *buf, uint32_t len);

/* 仅在读写双方都停止后清空缓冲区 */
void loopbuf_reset(loopbuf_t *lb);

/* 仅消费者调用，丢弃当前已发布的数据。生产者可继续写入。 */
void loopbuf_discard(loopbuf_t *lb);

/* 当前缓冲区中已存的字节数 */
uint32_t loopbuf_count(const loopbuf_t *lb);

#ifdef __cplusplus
}
#endif

#endif /* LOOPBUF_H */
