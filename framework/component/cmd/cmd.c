#include "cmd.h"

int cmd_dispatch(const cmd_handler_t *table, size_t count, uint8_t id,
                 uint8_t argc, const uint8_t *argv, uint8_t *reply, uint8_t capacity)
{
    if (!table || id >= count || !table[id] || (argc && !argv) || !reply) return -1;
    uint8_t len = table[id](argc, argv, reply, capacity);
    return len <= capacity ? len : -1;
}
