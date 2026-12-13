#ifndef BSP_H
#define BSP_H

/* =========================================================================
 * bsp.h —— 板级支持包总入口头文件
 *
 * 上层应用只需 #include "bsp.h" 即可拿到全部外设的公共 API，
 * 不必逐个 #include "drv_gpio.h" / "drv_uart.h" ……
 *
 * 包含关系：
 *   drv_gpio.h / drv_uart.h / drv_rtc.h / drv_wdt.h / drv_dma.h
 *     └─ 各自内部已 #include 对应的 drvp_xxx.h（硬件抽象层契约），
 *        上层无需也不应直接包含 drvp_xxx.h。
 *
 * 注意：本文件只聚合 bsp/ 下的外设驱动；第三方库（fal/flashdb/crc 等）
 *       位于 lib/，按需要单独 include（如 <fal.h>、<flashdb.h>、"crc.h"）。
 * ========================================================================= */

#include "drv_gpio.h"
#include "drv_uart.h"
#include "drv_rtc.h"
#include "drv_wdt.h"
#include "drv_dma.h"

#endif /* BSP_H */