/* Minimal mock registers for the host-side XY2 output test. */
#pragma once
#include <stdint.h>
#include "drv_dma.h"
typedef struct { uint32_t PSC, ARR, CCR1, CCMR1, EGR, SR, CNT, CCER, BDTR, CR1, DIER; } Timer;
typedef struct { uint32_t BSRR; } Port;
typedef struct { uint32_t CFGR; } Clock;
typedef struct { uint32_t Pin, Mode, Speed, Pull, Alternate; } GPIO_InitTypeDef;
extern Timer timer;
extern Port port_b, port_e;
extern Clock clock_cfg;
#define TIM1 (&timer)
#define GPIOB (&port_b)
#define GPIOE (&port_e)
#define RCC (&clock_cfg)
#define RCC_CFGR_PPRE2 7
#define RCC_CFGR_PPRE2_DIV2 4
#define TIM_BDTR_OSSI (1u<<10)
#define TIM_BDTR_MOE (1u<<15)
#define TIM_CR1_CEN 1
#define TIM_DIER_UDE (1u<<8)
#define TIM_CCMR1_OC1M_2 64
#define TIM_CCMR1_OC1M_1 32
#define TIM_CCMR1_OC1PE 8
#define TIM_CCER_CC1E 1
#define TIM_EGR_UG 1
#define GPIO_MODE_OUTPUT_PP 1
#define GPIO_MODE_AF_PP 2
#define GPIO_NOPULL 0
#define GPIO_SPEED_FREQ_VERY_HIGH 3
#define GPIO_PIN_9 (1u<<9)
#define GPIO_AF1_TIM1 1
#define __HAL_RCC_GPIOB_CLK_ENABLE()
#define __HAL_RCC_GPIOE_CLK_ENABLE()
#define __HAL_RCC_TIM1_CLK_ENABLE()
#define __HAL_RCC_TIM1_FORCE_RESET()
#define __HAL_RCC_TIM1_RELEASE_RESET()
#define __DMB()
#define HAL_RCC_GetPCLK2Freq() 84000000U
#define TIM7_IRQn 55
#define DMA2_Stream5_IRQn 68
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 5
void HAL_NVIC_SetPriority(int irq, unsigned priority, unsigned sub);
void HAL_NVIC_EnableIRQ(int irq);
void NVIC_ClearPendingIRQ(int irq);
void NVIC_SetPendingIRQ(int irq);
void HAL_GPIO_Init(Port *port, GPIO_InitTypeDef *pins);
void vTaskDelete(void *task);
