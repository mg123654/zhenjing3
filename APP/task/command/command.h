#ifndef APP_COMMAND_H
#define APP_COMMAND_H
#include <stdbool.h>

enum {
    CMD_ECHO = 0x00,
    CMD_POINT = 0xF0
};

enum {
    CMD_UNSUPPORTED = 1,
    CMD_BAD_LENGTH = 2,
    CMD_BUFFER_FULL = 3
};

bool command_start(void);
#endif
