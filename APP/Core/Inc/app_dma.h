#ifndef APP_DMA_H
#define APP_DMA_H

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * app_dma —— XY2-100 输出胶水（App 层）
 *
 *   负责把 pipeline 的 FrameBuf 通过 DMA 循环搬到 GPIOB->BSRR：
 *     - 双分区 DmaBuf[2][20]，一次循环 40 个字；
 *     - HT 表示 A 区发完，用最新帧补 A；TC 表示 B 区发完，补 B；
 *     - 没有新帧时把另一个分区 mirror 过来，保证输出分区一致。
 *
 *   回调和 A/B 分区选择留在本层：pipeline 只提供帧，不认识 BSRR 和 DMA。
 * ========================================================================= */

/* 配置 PB5/PB6/PB7 输出、预填中心帧、启动 DMA 循环传输。
 * TIM1 尚未接入时 DMA 只会等待触发，不会产生输出。返回 0 成功。 */
int app_dma_init(void);

/* 停 DMA（进入安全态时用），保留已配置的分区内容 */
void app_dma_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_DMA_H */
