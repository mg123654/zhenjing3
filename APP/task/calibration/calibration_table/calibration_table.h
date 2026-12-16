#ifndef APP_CALIBRATION_TABLE_H
#define APP_CALIBRATION_TABLE_H
#include "calibration.h"

#define CAL_POINTS (CAL_GRID_SIZE * CAL_GRID_SIZE)
#define CAL_BATCH 13U
#define CAL_BLOCK (16U * CAL_BATCH)

typedef struct {
    uint16_t next, saved; /* 下一个节点、断电后可恢复的节点 */
} calibration_progress_t;

typedef enum {
    CAL_OK, CAL_LENGTH, CAL_PACKET_CRC, CAL_SEQUENCE, CAL_STORAGE, CAL_TABLE_CRC, CAL_BUSY
} calibration_result_t;

/* 在 pram_init() 挂载共享库后加载。之后由命令任务独占，写表时运动通道必须空闲。 */
bool calibration_table_init(calibration_config_t *config);
bool calibration_table_read(uint16_t index, calibration_delta_t *delta);
calibration_result_t calibration_table_begin(uint32_t crc, calibration_progress_t *progress);
calibration_result_t calibration_table_write(uint32_t crc, uint16_t index,
    const uint8_t *pairs, uint16_t count, calibration_progress_t *progress);
#endif
