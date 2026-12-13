#include "encode.h"
#include "main.h"

/* X/Y/SYNC 引脚位号在 main.h 的 USER CODE Private defines 中定义 */
#ifndef ENC_PIN_X
#error "ENC_PIN_X must be defined in main.h"
#endif
#ifndef ENC_PIN_Y
#error "ENC_PIN_Y must be defined in main.h"
#endif
#ifndef ENC_PIN_SYNC
#error "ENC_PIN_SYNC must be defined in main.h"
#endif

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

void encode_frame(uint16_t wx, uint16_t wy, uint32_t out[ENCODE_FRAME_WORDS])
{
    uint32_t xf = axis_frame_bits(wx);
    uint32_t yf = axis_frame_bits(wy);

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
