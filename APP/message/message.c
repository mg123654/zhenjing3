#include "message.h"
#include "main.h"
#include "framework.h"

static uint8_t bytes[2048];
static tx_msg_t replies[16];
static uint32_t rx_lost;
static void uart_rx_event(bool received);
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
           uart->bind_rx(0, ring, uart_rx_event) == UART_OK;
}

#define CHANNEL(array, callback) { .storage = array, .capacity = sizeof(array), \
    .item_size = sizeof(array[0]), .init = callback }

static channel_t channels[MESSAGE_COUNT] = {
    [uart_to_parser]         = CHANNEL(bytes,     init_uart_rx),
    [command_to_uart]        = CHANNEL(replies,   loopbuf_init_static),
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

static void uart_rx_event(bool received)
{
    if (!received) __atomic_store_n(&rx_lost, 1U, __ATOMIC_RELEASE);
    notify(&channels[uart_to_parser].reader);
}

bool message_rx_lost(void)
{
    if (!__atomic_load_n(&rx_lost, __ATOMIC_ACQUIRE)) return false;
    if (!__atomic_exchange_n(&rx_lost, 0U, __ATOMIC_ACQ_REL)) return false;
    loopbuf_discard(&channels[uart_to_parser].ring);
    return true;
}

static bool uart_tx_next(uint8_t *byte)
{
    static tx_msg_t tx;
    static uint8_t offset;
    if (offset == tx.len) {
        if (!message_receive(command_to_uart, &tx, sizeof(tx))) return false;
        offset = 0;
    }
    *byte = tx.data[offset++];
    return true;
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
    if (handle == command_to_uart) {
        const tx_msg_t *tx = item;
        if (!tx->len || tx->len > sizeof(tx->data)) return false;
    }
    if (!loopbuf_push(&ch->ring, item, size)) return false;
    if (handle == command_to_uart) uart->start_tx(0, uart_tx_next);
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
    if ((unsigned)handle >= MESSAGE_COUNT || (handle == uart_to_parser && event == WAIT_SPACE)) return;
    channel_t *ch = &channels[handle];
    TaskHandle_t *waiter = event == WAIT_DATA ? &ch->reader : &ch->writer;
    uint32_t blocked = event == WAIT_DATA ? 0U : ch->capacity;

    /* 先登记再复查，避免收发失败到休眠之间丢失唤醒。 */
    __atomic_store_n(waiter, xTaskGetCurrentTaskHandle(), __ATOMIC_SEQ_CST);
    while (loopbuf_count(&ch->ring) == blocked) {
        if (handle == uart_to_parser && __atomic_load_n(&rx_lost, __ATOMIC_ACQUIRE)) break;
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    __atomic_store_n(waiter, NULL, __ATOMIC_RELEASE);
}
