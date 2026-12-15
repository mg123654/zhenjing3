#ifndef APP_CALIBRATION_UPDATE_H
#define APP_CALIBRATION_UPDATE_H
#include <stdint.h>

/* CMD_GRID 回调。8 字节为开始/续传，数据包带节点起始下标。 */
uint8_t calibration_update(uint8_t argc, const uint8_t *argv, uint8_t *reply, uint8_t capacity);
#endif
