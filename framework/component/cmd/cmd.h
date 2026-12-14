#ifndef COMPONENT_CMD_H
#define COMPONENT_CMD_H
#include <stdint.h>
#include <stddef.h>

/* 同步回调返回实际应答长度。argv 和 reply 只在调用期间有效。 */
typedef uint8_t (*cmd_handler_t)(uint8_t argc, const uint8_t *argv,
                                 uint8_t *reply, uint8_t capacity);

int cmd_dispatch(const cmd_handler_t *table, size_t count, uint8_t id,
                 uint8_t argc, const uint8_t *argv, uint8_t *reply, uint8_t capacity);
#endif
