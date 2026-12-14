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
#include "bsp.h"
#include "message.h"
#include "encoder.h"
#include "app_dma.h"
#include <fal.h>
#include "FreeRTOS.h"
#include "task.h"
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

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* printf 重定向：syscalls.c 的 _write 会调 __io_putchar（weak）。
 * 这里给出强定义，把字符送到 USART1（drv_uart index 0），否则 printf
 * 会跳到未定义的 weak 符号(=地址0)触发 HardFault。 */
int __io_putchar(int ch)
{
    uart->write(0, (uint8_t)ch);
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

static void app_main_task(void *arg)
{
    (void)arg;
    printf("[RTOS] scheduler started, free heap = %u bytes\r\n",
           (unsigned)xPortGetFreeHeapSize());
    uint32_t cnt = 0;
    for (;;) {
        printf("[RTOS] heartbeat %lu\r\n", cnt++);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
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
  printf("\r\n===== zhenjing3 boot =====\r\n");

  /* 先创建编码任务，再允许 DMA 回调访问输出环。TIM1 尚未接入。 */
  if (!encoder_start()) {
    Error_Handler();
  }
  if (app_dma_init() < 0) {
    printf("[APP] dma init failed\r\n");
  }

  int part_num = fal_init();
  printf("[FAL] init done, partitions = %d\r\n", part_num);
  fal_show_part_table();      /* 打印分区表（走 log_i -> printf -> uart） */

  /* fal_test() 会整区擦除 conf 和 fdb，仅在这两个分区的数据可丢弃时启用。 */
  /* fal_test(); */

  xTaskCreate(app_main_task, "main", 256, NULL, 1, NULL);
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
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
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
