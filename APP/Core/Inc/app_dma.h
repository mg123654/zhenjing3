#ifndef APP_DMA_H
#define APP_DMA_H
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * app_dma —— XY2-100 输出胶水（App 层）
 *
 *   负责把编码帧环的数据通过 DMA 循环搬到 GPIOB->BSRR：
 *     - 双分区，每区 8 帧，一次循环 320 个字；
 *     - HT 补 A 区，TC 补 B 区，每次顺序取最多 8 帧。
 *     - 新帧不足时用最后一个位置填满剩余帧。
 *
 *   回调和 A/B 分区选择留在本层。
 * ========================================================================= */

/* 预填中心帧，启动循环 DMA 和 PE9 的 2 MHz 时钟。 */
int app_dma_init(void);
bool app_dma_running(void);
bool app_dma_stable(void);

/* 停 DMA（进入安全态时用），保留已配置的分区内容 */
void app_dma_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_DMA_H */
