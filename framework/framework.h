#ifndef ZHENJING3_FRAMEWORK_H
#define ZHENJING3_FRAMEWORK_H

/* APP 层统一入口。框架内部各模块仍按需包含自己的依赖。 */

/* 组件 */
#include "FreeRTOS.h"
#include "task.h"
#include "cmd.h"

/* Cortex-M4F 移植层在 port.c 中提供，供 SysTick 中断转发。 */
void xPortSysTickHandler(void);

/* 基础库 */
#include "loopbuf_static.h"
#include "fal.h"
#include "flashdb.h"
#include "crc.h"
#include "utc.h"

/* 板级驱动 */
#include "bsp.h"

#endif /* ZHENJING3_FRAMEWORK_H */
