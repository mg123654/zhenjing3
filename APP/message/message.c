#include "message.h"
#include "main.h"
#include "loopbuf_static.h"
#include "drv_uart.h"
#include "FreeRTOS.h"
#include "task.h"

static uint8_t bytes[2048];
static cmd_msg_t commands[100];
static point_t points[1024];
static position_msg_t positions[32];
static frame_msg_t frames[32];

typedef struct {
    loopbuf_t ring;
    void *storage;
    uint32_t capacity;
    uint32_t item_size;
    bool (*init)(loopbuf_t *, void *, uint32_t);
    TaskHandle_t reader, writer;
} channel_t;

static bool init_uart_rx(loopbuf_t *ring, void *storage, uint32_t capacity)
{
    return loopbuf_init_static(ring, storage, capacity) &&
           uart->bind_rx(0, ring) == UART_OK;
}

#define CHANNEL(array, callback) { .storage = array, .capacity = sizeof(array), \
    .item_size = sizeof(array[0]), .init = callback }

static channel_t channels[MESSAGE_COUNT] = {
    [uart_to_parser]         = CHANNEL(bytes,     init_uart_rx),
    [parser_to_command]      = CHANNEL(commands,  loopbuf_init_static),
    [parser_to_calibration]  = CHANNEL(points,    loopbuf_init_static),
    [calibration_to_encoder] = CHANNEL(positions, loopbuf_init_static),
    [encoder_to_dma]         = CHANNEL(frames,    loopbuf_init_static),
};

bool message_init(void)
{
    for (unsigned i = 0; i < MESSAGE_COUNT; ++i) {
        channel_t *ch = &channels[i];
        if (!ch->init || !ch->init(&ch->ring, ch->storage, ch->capacity)) {
            return false;
        }
    }
    return true;
}

static void notify(TaskHandle_t *waiter)
{
    TaskHandle_t task = __atomic_load_n(waiter, __ATOMIC_SEQ_CST);
    if (!task) return;

    if (__get_IPSR()) {
        BaseType_t wake = pdFALSE;
        vTaskNotifyGiveFromISR(task, &wake);
        portYIELD_FROM_ISR(wake);
    } else {
        xTaskNotifyGive(task);
    }
}

bool message_send(message_handle_t handle, const void *item, uint32_t size)
{
    if ((unsigned)handle >= MESSAGE_COUNT || handle == uart_to_parser || !item) return false;
    channel_t *ch = &channels[handle];
    if (size != ch->item_size) return false;
    if (handle == parser_to_command) {
        const cmd_msg_t *cmd = item;
        if (cmd->len > sizeof(cmd->payload)) return false;
    }
    if (!loopbuf_push(&ch->ring, item, size)) return false;
    notify(&ch->reader);
    return true;
}

bool message_receive(message_handle_t handle, void *item, uint32_t size)
{
    if ((unsigned)handle >= MESSAGE_COUNT) return false;
    channel_t *ch = &channels[handle];
    if (size != ch->item_size || !loopbuf_pop(&ch->ring, item, size)) return false;
    notify(&ch->writer);
    return true;
}

void message_wait(message_handle_t handle, message_event_t event)
{
    if ((unsigned)handle >= MESSAGE_COUNT || handle == uart_to_parser) return;
    channel_t *ch = &channels[handle];
    TaskHandle_t *waiter = event == WAIT_DATA ? &ch->reader : &ch->writer;
    uint32_t blocked = event == WAIT_DATA ? 0U : ch->capacity;

    /* 先登记再复查，避免收发失败到休眠之间丢失唤醒。 */
    __atomic_store_n(waiter, xTaskGetCurrentTaskHandle(), __ATOMIC_SEQ_CST);
    while (loopbuf_count(&ch->ring) == blocked) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    __atomic_store_n(waiter, NULL, __ATOMIC_RELEASE);
}
