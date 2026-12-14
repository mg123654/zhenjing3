/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f4xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/

/* USER CODE BEGIN Private defines */
/* XY2-100 编码输出引脚（GPIOB） */
#define ENC_PIN_X     5U   /* PB5  X 轴数据（BSRR 位号） */
#define ENC_PIN_Y     6U   /* PB6  Y 轴数据（BSRR 位号） */
#define ENC_PIN_SYNC  7U   /* PB7  SYNC    （BSRR 位号） */
#define ENC_CLK_PIN   GPIO_PIN_9  /* PE9 TIM1_CH1 AF1 */

/* 同一组引脚的逻辑号（drv_gpio 使用：GPIOA=1..16, GPIOB=17..32） */
#define ENC_GPIO_PIN_X     22U   /* PB5 */
#define ENC_GPIO_PIN_Y     23U   /* PB6 */
#define ENC_GPIO_PIN_SYNC  24U   /* PB7 */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
