#ifndef APP_COMMAND_H
#define APP_COMMAND_H
#include "calibration.h"

enum {
    CMD_ECHO = 0x00,
    CMD_INFO = 0x01,
    CMD_PREVIEW = 0x02,
    CMD_GRID = 0x10,
    CMD_PRAM_READ = 0x11,
    CMD_PRAM_WRITE = 0x12,
    CMD_POINT = 0xF0,
    CMD_POINT_SIGNED = 0xF1
};

enum {
    CMD_UNSUPPORTED = 1,
    CMD_BAD_LENGTH = 2,
    CMD_BUFFER_FULL = 3,
    CMD_INVALID_POINT = 4,
    CMD_OUTPUT_OFF = 5
};

bool command_start(const calibration_config_t *config);
#endif
