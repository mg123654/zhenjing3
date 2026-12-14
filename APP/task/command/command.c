#include "command.h"
#include "parser.h"
#include "framework.h"
#include <string.h>

/* 回显用于联调。POINT 的 argv 已由 parser 替换为入环结果。 */
static uint8_t copy_reply(uint8_t argc, const uint8_t *argv,
                          uint8_t *reply, uint8_t capacity)
{
    if (argc > capacity) return 0;
    memcpy(reply, argv, argc);
    return argc;
}

static const cmd_handler_t command_table[] = {
    [CMD_ECHO]  = copy_reply,
    [CMD_POINT] = copy_reply,
};

static void command_task(void *arg)
{
    (void)arg;
    enum { WAIT_COMMAND, EXECUTE_COMMAND, SEND_REPLY } state = WAIT_COMMAND;
    cmd_msg_t request, reply = {0};
    tx_msg_t tx = {0};

    for (;;) {
        switch (state) {
        case WAIT_COMMAND:
            if (message_receive(parser_to_command, &request, sizeof(request))) {
                state = EXECUTE_COMMAND;
            } else {
                message_wait(parser_to_command, WAIT_DATA);
            }
            break;
        case EXECUTE_COMMAND: {
            reply.cmd = request.cmd;
            int len = cmd_dispatch(command_table, sizeof(command_table) / sizeof(command_table[0]),
                                   request.cmd, request.len, request.payload,
                                   reply.payload, sizeof(reply.payload));
            if (len < 0) {
                reply.payload[0] = CMD_UNSUPPORTED;
                len = 1;
            }
            reply.len = (uint8_t)len;
            if (parser_pack(&reply, &tx)) state = SEND_REPLY;
            break;
        }
        case SEND_REPLY:
            if (message_send(command_to_uart, &tx, sizeof(tx))) {
                state = WAIT_COMMAND;
            } else {
                /* 只重试入环，不重复执行业务回调。 */
                message_wait(command_to_uart, WAIT_SPACE);
            }
            break;
        }
    }
}

bool command_start(void)
{
    static TaskHandle_t task;
    return !task && xTaskCreate(command_task, "command", 384, NULL, 2, &task) == pdPASS;
}
