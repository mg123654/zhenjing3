#ifndef ENCODE_H
#define ENCODE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * encode —— XY2-100 帧编码服务（Component 层，无状态）
 *
 *   输入是已经量化好的两个 16 位偏移二进制角度 wx / wy（0x8000 为中心），
 *   输出 20 个 32 位 BSRR 字，供 DMA 按 2 MHz 循环搬运到 GPIOB->BSRR。
 *
 *   每轴 20 bit 帧（表 26）：
 *     bit 1-3   C2 C1 C0 = 0 0 1
 *     bit 4-19  D15..D0（MSB 先发）
 *     bit 20    偶校验 P（使该轴 20 bit 中 1 的个数为偶数）
 *   X、Y 两轴并行，SYNC 前 19 bit 为高、第 20 bit 为低。X/Y/SYNC 的引脚
 *   位号来自 main.h；bit=1 写 BSRR 低 16 位 set，bit=0 写高 16 位 reset。
 *
 *   本模块不量化、不管理 FrameBuf、不接触 DMA，只做纯变换，
 *   输出直接写调用方提供的数组，便于在 PC 上单元测试。
 * ========================================================================= */

#define ENCODE_FRAME_WORDS  20U     /* 一帧的 BSRR 字数 */
#define ENCODE_CENTER_WORD  0x8000U /* 偏移二进制的中心值 */

/* 把两个已量化的 16 位角度编码成 20 个 BSRR 字（out[0] 先被 DMA 发出） */
void encode_frame(uint16_t wx, uint16_t wy, uint32_t out[ENCODE_FRAME_WORDS]);

/* 生成中心帧（wx = wy = 0x8000），用于上电预填或保持 */
void encode_center(uint32_t out[ENCODE_FRAME_WORDS]);

#ifdef __cplusplus
}
#endif

#endif /* ENCODE_H */
