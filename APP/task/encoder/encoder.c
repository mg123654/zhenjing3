#include "encoder.h"
#include "app_dma.h"
#include "main.h"
#include "framework.h"

#define ENCODE_CENTER_WORD 0x8000U

/*
 * 把一个轴的 16 位偏移二进制角度拼成 20 bit 帧，bit19 为最先发送的位：
 *   bit19..17 = C2 C1 C0 = 0 0 1
 *   bit16..1  = D15..D0（MSB 在前）
 *   bit0      = 偶校验，使 20 bit 中 1 的个数为偶数
 */
static uint32_t axis_frame_bits(uint16_t w)
{
    uint32_t frame = (1U << 17) | ((uint32_t)w << 1); /* 001 + 数据 */

    if (__builtin_parity(frame)) {
        frame |= 1U; /* 补齐偶校验 */
    }
    return frame;
}

/* 一个 bit time 的 BSRR 字：bit=1 置位，bit=0 复位，三个引脚同时驱动 */
static uint32_t bsrr_word(uint32_t x, uint32_t y, uint32_t sync)
{
    return (x ? (1U << ENC_PIN_X) : (1U << (ENC_PIN_X + 16U)))
         | (y ? (1U << ENC_PIN_Y) : (1U << (ENC_PIN_Y + 16U)))
         | (sync ? (1U << ENC_PIN_SYNC) : (1U << (ENC_PIN_SYNC + 16U)));
}

static void encode_frame(uint16_t wx, uint16_t wy, uint32_t out[ENCODE_FRAME_WORDS])
{
    /* 当前振镜安装方向：视平面 X 对应板端 Y_DATA，视平面 Y 对应 X_DATA。 */
    uint32_t xf = axis_frame_bits(wy);
    uint32_t yf = axis_frame_bits(wx);

    for (uint32_t i = 0U; i < ENCODE_FRAME_WORDS; i++) {
        uint32_t shift = (ENCODE_FRAME_WORDS - 1U) - i; /* MSB 先发 */
        uint32_t xb = (xf >> shift) & 1U;
        uint32_t yb = (yf >> shift) & 1U;
        uint32_t sync = (i < (ENCODE_FRAME_WORDS - 1U)) ? 1U : 0U;

        out[i] = bsrr_word(xb, yb, sync);
    }
}

void encode_center(uint32_t out[ENCODE_FRAME_WORDS])
{
    encode_frame(ENCODE_CENTER_WORD, ENCODE_CENTER_WORD, out);
}

typedef enum {
    WAIT_POSITION,
    ENCODE_FRAME,
    SEND_FRAME
} encoder_state_t;

static void encoder_task(void *arg)
{
    (void)arg;
    encoder_state_t state = WAIT_POSITION;
    position_msg_t position;
    frame_msg_t frame;

    /* 调度器启动后再开启 12.5 kHz 的半区中断。失败时仍保留串口诊断。 */
    if (app_dma_init() != 0) {
        vTaskDelete(NULL);
        return;
    }

    for (;;) {
        switch (state) {
        case WAIT_POSITION:
            if (message_receive(calibration_to_encoder, &position, sizeof(position))) {
                state = ENCODE_FRAME;
            } else {
                message_wait(calibration_to_encoder, WAIT_DATA);
            }
            break;

        case ENCODE_FRAME:
            encode_frame(position.wx, position.wy, frame.words);
            state = SEND_FRAME;
            break;

        case SEND_FRAME:
            if (message_send(encoder_to_dma, &frame, sizeof(frame))) {
                state = WAIT_POSITION;
            } else {
                /* 满环保留当前帧，唤醒后只重试发送。 */
                message_wait(encoder_to_dma, WAIT_SPACE);
            }
            break;
        }
    }
}

bool encoder_start(void)
{
    static TaskHandle_t task;
    if (task) return false;
    return xTaskCreate(encoder_task, "encoder", 256, NULL, 2, &task) == pdPASS;
}
