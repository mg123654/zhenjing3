#ifndef LOOPBUF_STATIC_H
#define LOOPBUF_STATIC_H

#include "loopbuf.h"
#include <stdbool.h>

/* 静态实例的存储布局。head 只由生产者发布，tail 只由消费者发布。
 * 计数器按两倍容量回绕，使非 2 的幂容量也能长期运行。 */
struct loopbuf {
    uint8_t *buf;
    uint32_t capacity;
    uint32_t head;
    uint32_t tail;
};

bool loopbuf_init_static(loopbuf_t *lb, void *storage, uint32_t capacity);

/* 整条复制，余量/数据不足时返回 false，索引不移动。 */
bool loopbuf_push(loopbuf_t *lb, const void *item, uint32_t bytes);
bool loopbuf_pop(loopbuf_t *lb, void *item, uint32_t bytes);

#endif
