/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include "framework.h"
#include "message.h"
#include "encoder.h"
#include "calibration.h"
#include "parser.h"
#include "command.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
/* 未提供实测标定数据时，按原点为场中心的理想 TAN 模型运行。 */
static const calibration_config_t calibration = {0};

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USART1 专用于二进制协议。保留 _write 所需的强符号。 */
int __io_putchar(int ch)
{
    return ch;
}

/* 验证 FAL 读写擦：在 "conf"(S4) 上擦→写→读回比对；
 * 再擦 "fdb"(S6+S7) 验证多扇区擦除翻译是否正确。 */
static void fal_test(void)
{
    const struct fal_partition *conf = fal_partition_find("conf");
    const struct fal_partition *fdb  = fal_partition_find("fdb");
    if (conf == NULL || fdb == NULL) {
        printf("[FAL-TEST] partition find failed\r\n");
        return;
    }

    /* --- 测试1：conf 分区擦→写→读回（单扇区 S4，64KB） --- */
    if (fal_partition_erase_all(conf) < 0) {
        printf("[FAL-TEST] conf erase_all FAIL\r\n");
        return;
    }

    uint8_t buf[16];
    memset(buf, 0, sizeof(buf));
    if (fal_partition_read(conf, 0, buf, sizeof(buf)) < 0) {
        printf("[FAL-TEST] conf read FAIL\r\n");
        return;
    }
    int erased_ok = 1;
    for (size_t i = 0; i < sizeof(buf); i++) {
        if (buf[i] != 0xFF) { erased_ok = 0; break; }
    }
    printf("[FAL-TEST] conf after erase all 0xFF: %s\r\n", erased_ok ? "PASS" : "FAIL");

    const char *msg = "hello fal stm32f4";   /* 正好 16 字节 */
    if (fal_partition_write(conf, 0, (const uint8_t *)msg, 16) < 0) {
        printf("[FAL-TEST] conf write FAIL\r\n");
        return;
    }
    memset(buf, 0, sizeof(buf));
    if (fal_partition_read(conf, 0, buf, 16) < 0) {
        printf("[FAL-TEST] conf readback FAIL\r\n");
        return;
    }
    printf("[FAL-TEST] conf write/read cmp: %s\r\n",
           (memcmp(buf, msg, 16) == 0) ? "PASS" : "FAIL");

    /* --- 测试2：fdb 分区擦全部（跨 S6+S7 两个不等大扇区） --- */
    if (fal_partition_erase_all(fdb) < 0) {
        printf("[FAL-TEST] fdb erase_all FAIL\r\n");
        return;
    }
    uint8_t b;
    int fdb_ok = 1;
    uint32_t probes[] = {0, 0x1FFFF, 0x20000, 0x3FFFF}; /* S6起/S6末/S7起/S7末 */
    for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); i++) {
        if (fal_partition_read(fdb, probes[i], &b, 1) < 0 || b != 0xFF) {
            fdb_ok = 0;
        }
    }
    printf("[FAL-TEST] fdb(S6+S7) multi-sector erase: %s\r\n", fdb_ok ? "PASS" : "FAIL");
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  /* USER CODE BEGIN 2 */
  if (!message_init() ||
      uart->init(0, 115200) != UART_OK ||
      uart->open(0) != UART_OK) {
    Error_Handler();
  }
  fal_init();
  if (!encoder_start() || !calibration_start(&calibration) ||
      !command_start(&calibration) || !parser_start()) {
    Error_Handler();
  }

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  vTaskStartScheduler();
  for (;;)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  /* 8 MHz crystal -> 336 MHz VCO -> 168 MHz SYSCLK, 48 MHz PLLQ. */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 8U;
  RCC_OscInitStruct.PLL.PLLN = 336U;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7U;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  /* PCLK1 = 42 MHz, PCLK2 = 84 MHz, TIM1 = 2 * PCLK2. */
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
