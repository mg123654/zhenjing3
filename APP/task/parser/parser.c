#include "parser.h"
#include "app_dma.h"
#include "command.h"
#include "framework.h"
#include <string.h>

#define HEAD 0x55U
#define TAIL 0xAAU

typedef enum { WAIT_HEAD, READ_CMD, READ_LEN, READ_PAYLOAD, READ_CRC, READ_TAIL } parser_state_t;

#if PARSER_CRC_ENABLE
static uint8_t crc8(const cmd_msg_t *msg)
{
    uint8_t crc = 0;
    for (unsigned i = 0; i < msg->len + 2U; ++i) {
        crc ^= i == 0 ? msg->cmd : i == 1 ? msg->len : msg->payload[i - 2];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (uint8_t)((crc << 1) ^ ((crc & 0x80) ? 0x07 : 0));
        }
    }
    return crc;
}
#endif

bool parser_pack(const cmd_msg_t *msg, tx_msg_t *tx)
{
    if (!msg || !tx || msg->len > sizeof(msg->payload)) return false;
    tx->data[0] = HEAD;
    tx->data[1] = msg->cmd;
    tx->data[2] = msg->len;
    memcpy(tx->data + 3, msg->payload, msg->len);
    tx->len = 3 + msg->len;
#if PARSER_CRC_ENABLE
    tx->data[tx->len++] = crc8(msg);
#endif
    tx->data[tx->len++] = TAIL;
    return true;
}

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

point_t parser_decode_point(const uint8_t payload[6], bool signed_xy)
{
    uint16_t x = read_le16(payload), y = read_le16(payload + 2);
    return (point_t){signed_xy ? (int16_t)x : x, signed_xy ? (int16_t)y : y,
                     read_le16(payload + 4)};
}

/* 点直接入校正环。命令环只传该点的入环结果，保证应答顺序。 */
static void forward_frame(cmd_msg_t *msg)
{
    if (msg->cmd == CMD_POINT || msg->cmd == CMD_POINT_SIGNED) {
        uint8_t error = CMD_BAD_LENGTH;
        if (msg->len == 6 && !app_dma_running()) {
            error = CMD_OUTPUT_OFF;
        } else if (msg->len == 6) {
            point_t point = parser_decode_point(msg->payload, msg->cmd == CMD_POINT_SIGNED);
            error = message_send(parser_to_calibration, &point, sizeof(point))
                    ? 0 : CMD_BUFFER_FULL;
        }
        msg->len = error ? 1 : 0;
        msg->payload[0] = error;
    }
    while (!message_send(parser_to_command, msg, sizeof(*msg))) {
        message_wait(parser_to_command, WAIT_SPACE);
    }
}

static void parser_task(void *arg)
{
    (void)arg;
    parser_state_t state = WAIT_HEAD;
    cmd_msg_t msg = {0};
    uint8_t byte, used = 0;
    for (;;) {
        if (message_rx_lost()) state = WAIT_HEAD;
        if (!message_receive(uart_to_parser, &byte, sizeof(byte))) {
            message_wait(uart_to_parser, WAIT_DATA);
            continue;
        }
        if (message_rx_lost()) {
            state = WAIT_HEAD;
            continue;
        }
        switch (state) {
        case WAIT_HEAD:
            if (byte == HEAD) state = READ_CMD;
            break;
        case READ_CMD:
            msg.cmd = byte;
            state = READ_LEN;
            break;
        case READ_LEN:
            used = 0;
            if (byte > sizeof(msg.payload)) {
                state = byte == HEAD ? READ_CMD : WAIT_HEAD;
                break;
            }
            msg.len = byte;
            state = byte ? READ_PAYLOAD : (PARSER_CRC_ENABLE ? READ_CRC : READ_TAIL);
            break;
        case READ_PAYLOAD:
            msg.payload[used++] = byte;
            if (used == msg.len) state = PARSER_CRC_ENABLE ? READ_CRC : READ_TAIL;
            break;
        case READ_CRC:
#if PARSER_CRC_ENABLE
            state = byte == crc8(&msg) ? READ_TAIL : (byte == HEAD ? READ_CMD : WAIT_HEAD);
#endif
            break;
        case READ_TAIL:
            if (byte == TAIL) forward_frame(&msg);
            state = byte == HEAD ? READ_CMD : WAIT_HEAD;
            break;
        }
    }
}

bool parser_start(void)
{
    static TaskHandle_t task;
    return !task && xTaskCreate(parser_task, "parser", 320, NULL, 2, &task) == pdPASS;
}
