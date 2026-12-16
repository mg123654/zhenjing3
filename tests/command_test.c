/* Run real parser and command task state machines against in-memory channels. */
#include "framework.h"
#include "parser.h"
#include "command.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

uint8_t calibration_update(uint8_t len, const uint8_t *data, uint8_t *reply, uint8_t capacity)
{
    assert(len == 1 && data[0] == 7 && capacity == 64);
    reply[0] = 9;
    return 1;
}

uint8_t pram_read_cmd(uint8_t len, const uint8_t *data, uint8_t *reply, uint8_t capacity)
{
    (void)data;
    assert(!len && capacity == 64);
    reply[0] = 17;
    return 1;
}
uint8_t pram_write_cmd(uint8_t len, const uint8_t *data, uint8_t *reply, uint8_t capacity)
{
    assert(len == 1 && data[0] == 7 && capacity == 64);
    reply[0] = 18;
    return 1;
}

static TaskHandle_t parser, command;
static jmp_buf idle;
static tx_msg_t input, output;
static unsigned cursor, points;
static point_t last;
static cmd_msg_t request;
static bool queued;
static bool running;
bool app_dma_running(void) { return running; }

int xTaskCreate(TaskHandle_t entry, const char *name, unsigned depth,
                void *arg, unsigned priority, TaskHandle_t *handle)
{
    (void)depth;
    (void)arg;
    (void)priority;
    if (!strcmp(name, "parser")) parser = entry;
    else command = entry;
    *handle = entry;
    return pdPASS;
}

bool message_rx_lost(void) { return false; }

bool message_receive(message_handle_t ch, void *data, uint32_t size)
{
    if (ch == uart_to_parser) {
        assert(size == 1);
        if (cursor == input.len) return false;
        *(uint8_t *)data = input.data[cursor++];
        return true;
    }
    assert(ch == parser_to_command && size == sizeof(request));
    if (!queued) return false;
    memcpy(data, &request, size);
    queued = false;
    return true;
}

bool message_send(message_handle_t ch, const void *data, uint32_t size)
{
    if (ch == parser_to_calibration) {
        assert(size == sizeof(last));
        memcpy(&last, data, size);
        ++points;
    } else if (ch == parser_to_command) {
        assert(!queued && size == sizeof(request));
        memcpy(&request, data, size);
        queued = true;
    } else {
        assert(ch == command_to_uart && size == sizeof(output));
        memcpy(&output, data, size);
    }
    return true;
}

void message_wait(message_handle_t ch, message_event_t event)
{
    assert(event == WAIT_DATA && (ch == parser_to_command || ch == uart_to_parser));
    longjmp(idle, 1);
}

static void exchange(cmd_msg_t msg, cmd_msg_t expected)
{
    tx_msg_t reply;
    expected.cmd = msg.cmd;
    assert(parser_pack(&msg, &input) && parser_pack(&expected, &reply));
    output.len = cursor = 0;
    if (!setjmp(idle)) parser(NULL);
    if (!setjmp(idle)) command(NULL);
    assert(output.len == reply.len && !memcmp(output.data, reply.data, reply.len));
}

int main(void)
{
    static const pram_t params = PRAM_DEFAULTS;
    static const calibration_config_t config = {&params, NULL};
    assert(parser_start() && command_start(&config));
    exchange((cmd_msg_t){.cmd=1}, (cmd_msg_t){0,18,{1,0,0,0,0,0,0,0,0,0,0,1,2,16,17,18,240,241}});
    exchange((cmd_msg_t){.cmd=17}, (cmd_msg_t){0,1,{17}});
    exchange((cmd_msg_t){18,1,{7}}, (cmd_msg_t){0,1,{18}});
    exchange((cmd_msg_t){16,1,{7}}, (cmd_msg_t){0,1,{9}});
    exchange((cmd_msg_t){0,2,{85,170}}, (cmd_msg_t){0,2,{85,170}});
    exchange((cmd_msg_t){.cmd=2}, (cmd_msg_t){0,1,{2}});
    exchange((cmd_msg_t){2,6,{0}}, (cmd_msg_t){0,1,{4}});
    exchange((cmd_msg_t){2,6,{0,0,0,0,16,39}}, (cmd_msg_t){0,4,{0,128,0,128}});
    assert(points == 0);
    cmd_msg_t p = {241,6,{0x20,0xd1,0,0,0x40,0x1f}};
    exchange(p, (cmd_msg_t){0,1,{5}});
    assert(points == 0);
    running = true;
    exchange((cmd_msg_t){.cmd=1}, (cmd_msg_t){0,18,{1,2,0,0,0,0,0,0,0,0,0,1,2,16,17,18,240,241}});
    exchange(p, (cmd_msg_t){0});
    assert(points == 1 && last.x == -12000 && last.y == 0 && last.h == 8000);
    p.cmd = 240;
    exchange(p, (cmd_msg_t){0});
    assert(points == 2 && last.x == 53536);
    puts("PASS command discovery, preview, F0/F1 and echo");
}
