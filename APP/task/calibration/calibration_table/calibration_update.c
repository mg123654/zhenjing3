#include "calibration_update.h"
#include "calibration_table.h"
#include "app_dma.h"
#include "framework.h"
#include <string.h>

uint8_t calibration_update(uint8_t argc, const uint8_t *argv, uint8_t *reply, uint8_t capacity)
{
    if (!reply || capacity < 13) return 0;
    uint32_t id = 0, crc;
    calibration_progress_t progress = {0};
    calibration_result_t status = CAL_LENGTH;
    if (argv && (argc == 8 || (argc >= 14 && argc <= 62 && (argc - 10) % 4 == 0))) {
        memcpy(&id, argv, 4);
        memcpy(&crc, argv + argc - 4, 4);
        if (fdb_calc_crc32(0, argv, argc - 4) != crc) {
            status = CAL_PACKET_CRC;
        } else {
            /* 防止检查空闲后 parser 再入点。DMA 保持两半区相同的末点。 */
            vTaskSuspendAll();
            if (!message_motion_idle() || !app_dma_stable()) {
                status = CAL_BUSY;
            } else if (argc == 8) {
                status = calibration_table_begin(id, &progress);
            } else {
                uint16_t index;
                memcpy(&index, argv + 4, 2);
                status = calibration_table_write(id, index, argv + 6, (argc - 10) / 4, &progress);
            }
            xTaskResumeAll();
        }
    }
    reply[0] = status;
    memcpy(reply + 1, &id, 4);
    memcpy(reply + 5, &progress.next, 2);
    memcpy(reply + 7, &progress.saved, 2);
    crc = fdb_calc_crc32(0, reply, 9);
    memcpy(reply + 9, &crc, 4);
    return 13;
}
