#include "loopbuf_static.h"
#include <stdlib.h>
#include <string.h>

_Static_assert(__atomic_always_lock_free(sizeof(uint32_t), 0),
               "loopbuf requires lock-free 32-bit loads and stores");

bool loopbuf_init_static(loopbuf_t *lb, void *storage, uint32_t capacity)
{
    if (!lb || !storage || !capacity || capacity > UINT32_MAX / 2U) {
        return false;
    }
    lb->buf = storage;
    lb->capacity = capacity;
    loopbuf_reset(lb);
    return true;
}

loopbuf_t *loopbuf_init(uint32_t size)
{
    if (!size || size > UINT32_MAX / 2U) {
        return NULL;
    }
    loopbuf_t *lb = malloc(sizeof(*lb) + size);
    if (lb) {
        loopbuf_init_static(lb, lb + 1, size);
    }
    return lb;
}

void loopbuf_free(loopbuf_t *lb)
{
    free(lb);
}

void loopbuf_reset(loopbuf_t *lb)
{
    if (lb) {
        __atomic_store_n(&lb->head, 0U, __ATOMIC_RELAXED);
        __atomic_store_n(&lb->tail, 0U, __ATOMIC_RELAXED);
    }
}

void loopbuf_discard(loopbuf_t *lb)
{
    if (lb) {
        uint32_t head = __atomic_load_n(&lb->head, __ATOMIC_ACQUIRE);
        __atomic_store_n(&lb->tail, head, __ATOMIC_RELEASE);
    }
}

static uint32_t distance(uint32_t head, uint32_t tail, uint32_t capacity)
{
    return head >= tail ? head - tail : 2U * capacity - tail + head;
}

static uint32_t advance(uint32_t cursor, uint32_t bytes, uint32_t capacity)
{
    uint32_t remaining = 2U * capacity - cursor;
    return bytes >= remaining ? bytes - remaining : cursor + bytes;
}

uint32_t loopbuf_count(const loopbuf_t *lb)
{
    if (!lb) {
        return 0;
    }
    uint32_t tail = __atomic_load_n(&lb->tail, __ATOMIC_ACQUIRE);
    uint32_t head = __atomic_load_n(&lb->head, __ATOMIC_ACQUIRE);
    return distance(head, tail, lb->capacity);
}

static uint32_t write_bytes(loopbuf_t *lb, const uint8_t *src, uint32_t len, bool exact)
{
    if (!lb || !src || !len) {
        return 0;
    }
    uint32_t head = __atomic_load_n(&lb->head, __ATOMIC_RELAXED);
    uint32_t tail = __atomic_load_n(&lb->tail, __ATOMIC_ACQUIRE);
    uint32_t space = lb->capacity - distance(head, tail, lb->capacity);
    if (space == 0 || (exact && len > space)) {
        return 0;
    }
    uint32_t n = len < space ? len : space;
    uint32_t offset = head < lb->capacity ? head : head - lb->capacity;
    uint32_t first = lb->capacity - offset;
    if (n <= first) {
        memcpy(lb->buf + offset, src, n);
    } else {
        memcpy(lb->buf + offset, src, first);
        memcpy(lb->buf, src + first, n - first);
    }
    /* 复制完成后才发布，消费者不会读到半条消息。 */
    __atomic_store_n(&lb->head, advance(head, n, lb->capacity), __ATOMIC_RELEASE);
    return n;
}

/* newlib-nano 的变长 memcpy 逐字节搬运。对齐的大块用固定长度复制，
 * 让编译器生成字访问，保留 memcpy 的别名语义。 */
static void copy_out(uint8_t *dst, const uint8_t *src, uint32_t len)
{
    if (len >= 16U && !(((uintptr_t)dst | (uintptr_t)src) & 3U)) {
        do {
            memcpy(dst, src, 16U);
            dst += 16U;
            src += 16U;
            len -= 16U;
        } while (len >= 16U);
    }
    if (len) memcpy(dst, src, len);
}

static uint32_t read_bytes(loopbuf_t *lb, uint8_t *dst, uint32_t len, bool exact)
{
    if (!lb || !dst || !len) {
        return 0;
    }
    uint32_t tail = __atomic_load_n(&lb->tail, __ATOMIC_RELAXED);
    uint32_t head = __atomic_load_n(&lb->head, __ATOMIC_ACQUIRE);
    uint32_t count = distance(head, tail, lb->capacity);
    if (count == 0 || (exact && len > count)) {
        return 0;
    }
    uint32_t n = len < count ? len : count;
    uint32_t offset = tail < lb->capacity ? tail : tail - lb->capacity;
    uint32_t first = lb->capacity - offset;
    if (n <= first) {
        copy_out(dst, lb->buf + offset, n);
    } else {
        copy_out(dst, lb->buf + offset, first);
        copy_out(dst + first, lb->buf, n - first);
    }
    __atomic_store_n(&lb->tail, advance(tail, n, lb->capacity), __ATOMIC_RELEASE);
    return n;
}

uint32_t loopbuf_write(loopbuf_t *lb, const void *buf, uint32_t len)
{
    return write_bytes(lb, buf, len, false);
}

uint32_t loopbuf_read(loopbuf_t *lb, void *buf, uint32_t len)
{
    return read_bytes(lb, buf, len, false);
}

bool loopbuf_push(loopbuf_t *lb, const void *item, uint32_t bytes)
{
    return write_bytes(lb, item, bytes, true) != 0;
}

bool loopbuf_pop(loopbuf_t *lb, void *item, uint32_t bytes)
{
    return read_bytes(lb, item, bytes, true) != 0;
}
