/* Host-only SPSC test. Simulate one DMA callback while the writer waits. */
#include "message.h"
#include "framework.h"
#include "loopbuf_static.h"
#include <assert.h>
#include <stdio.h>

typedef int BaseType_t;
#define pdTRUE 1
#define pdFALSE 0
#define UART_OK 0
#define portMAX_DELAY 0xffffffffU
#define __get_IPSR() 1
#define portYIELD_FROM_ISR(wake) assert(wake)
#define xTaskNotifyGive(task) assert(0)
static unsigned notifications;
static bool pending, enabled;
void HAL_NVIC_SetPriority(int irq, unsigned priority, unsigned sub)
{
    assert(irq == 55 && priority == 5 && !sub);
}
void HAL_NVIC_EnableIRQ(int irq) { assert(irq == 55); enabled = true; }
void NVIC_ClearPendingIRQ(int irq) { assert(irq == 55); pending = false; }
void NVIC_SetPendingIRQ(int irq) { assert(irq == 55 && enabled); pending = true; }
static void writer(void *arg) { (void)arg; }
#define xTaskGetCurrentTaskHandle() writer
static void vTaskNotifyGiveFromISR(TaskHandle_t task, int *wake)
{
    assert(task == writer);
    ++notifications;
    *wake = 1;
}
static void ulTaskNotifyTake(int clear, unsigned timeout);
static int bind_rx(int id, loopbuf_t *ring, void (*event)(bool))
{
    (void)id; (void)ring; (void)event;
    return UART_OK;
}
static struct {
    int (*bind_rx)(int, loopbuf_t *, void (*)(bool));
    void (*start_tx)(int, bool (*)(uint8_t *));
} mock = {bind_rx, NULL}, *uart = &mock;
#include "../APP/message/message.c"

static unsigned next;
static void receive_frames(unsigned expected)
{
    frame_msg_t out[8];
    assert(message_receive_batch(encoder_to_dma, out, sizeof(*out), 8) == expected);
    for (unsigned i = 0; i < expected; ++i, ++next)
        for (unsigned j = 0; j < 20; ++j) assert(out[i].words[j] == 20*next+j);
}

static void ulTaskNotifyTake(int clear, unsigned timeout)
{
    assert(clear && timeout == portMAX_DELAY);
    receive_frames(8);
    assert(pending && !notifications);
    /* A second callback while BASEPRI masks TIM7 coalesces into one wake. */
    receive_frames(8);
    assert(pending && !notifications);
    pending = false;
    TIM7_IRQHandler();
    assert(notifications == 1);
}

int main(void)
{
    assert(message_init());
    assert(!message_motion_idle());
    channels[parser_to_calibration].reader = writer;
    channels[calibration_to_encoder].reader = writer;
    assert(message_motion_idle());
    frame_msg_t f;
    for (unsigned i = 0; i < 61; ++i) {
        if (i == 29) {
            for (unsigned k = 0; k < 3; ++k) receive_frames(8);
            receive_frames(5);
        }
        for (unsigned j = 0; j < 20; ++j) f.words[j] = i*20+j;
        assert(message_send(encoder_to_dma, &f, sizeof(f)));
    }
    assert(!message_motion_idle());
    assert(!message_send(encoder_to_dma, &f, sizeof(f)));
    assert(!message_receive_batch(encoder_to_dma, &f, 1, 1));
    message_wait(encoder_to_dma, WAIT_SPACE); /* Read slots 29..31 and 0..4. */
    TIM7_IRQHandler(); /* No stale wake after writer has unregistered. */
    for (unsigned k = 0; k < 2; ++k) receive_frames(8);
    receive_frames(0);
    assert(next == 61 && notifications == 1 && !pending);
    puts("PASS full/partial/empty, wraparound, order and one ISR notification");
}
