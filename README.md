# zhenjing3 振镜控制卡固件

本项目面向 STM32F407，按应用层 `APP` 和可复用框架 `framework` 组织。框架内部将功能组件、基础库和板级驱动分开。正式固件由根目录的 [Makefile](Makefile) 构建。

## 目录结构

```text
.
├── APP/
│   └── Core/
│       ├── Inc/                     应用和 STM32 配置头文件
│       └── Src/                     程序入口、系统初始化、中断入口和 XY2-100 输出胶水
├── framework/
│   ├── component/
│   │   ├── encode/                  XY2-100 帧编码（角度 → 20 个 BSRR 字）
│   │   └── pipeline/                任务间共享队列和 FrameBuf
│   ├── lib/
│   │   ├── crc/                     CRC 校验
│   │   ├── fal/                     Flash 设备和分区管理
│   │   ├── loopbuf/                 环形缓冲
│   │   └── utc/                     日期时间与时间戳转换
│   └── bsp/
│       ├── bsp.h                    外设驱动公共入口
│       ├── flash/                   片内 Flash 适配和分区表
│       ├── gpio/                    GPIO 驱动
│       ├── rtc/                     实时时钟驱动
│       ├── uart/                    串口驱动
│       └── wdt/                     看门狗驱动
├── Drivers/                         STM32 HAL 和 CMSIS
├── startup_stm32f407xx.s            复位入口和中断向量表
├── STM32F407XX_FLASH.ld             链接和内存布局
└── Makefile                         固件构建入口
```

功能组件目录统一为 `framework/component/`。现有 `encode/` 已接入构建，命令模块和 FreeRTOS 均尚未接入。

## 各层职责

| 层 | 负责内容 | 示例 |
| --- | --- | --- |
| `APP` | 组织启动顺序、振镜业务、产品配置和命令处理 | `APP/Core/Src/main.c` 初始化系统时钟、调试串口和 FAL |
| `framework/component` | 提供可复用的功能组件 | `encode` 把已量化的角度编成 XY2-100 帧，`pipeline` 提供单生产者/单消费者队列与 FrameBuf。FreeRTOS 组件提供内核与芯片移植 |
| `framework/lib` | 提供基础数据处理和存储能力 | CRC、环形缓冲、时间转换和 FAL 分区 API |
| `framework/bsp` | 提供板级外设接口，管理引脚、时钟、中断及 DMA 等硬件资源 | GPIO、UART、RTC、WDT 和片内 Flash |
| `Drivers` | 提供芯片厂商的 HAL 和 CMSIS | STM32F4 外设访问和 Cortex-M4 定义 |

### 模块如何连接

- **应用与组件**。应用调用组件的公共接口。命令组件通过注册回调调用应用处理函数，具体命令和串口选择由应用决定。接入 FreeRTOS 后，由应用配置任务、优先级和栈大小。
- **外设驱动**。应用通过 [bsp.h](framework/bsp/bsp.h) 访问外设对象。以 UART 为例，`drv_uart` 提供收发接口和环形缓冲，`drvp_uart` 对接 STM32 HAL。后续加入 UART DMA 时，DMA 绑定和中断处理放在硬件适配层。
- **片内 Flash**。应用通过 [fal.h](framework/lib/fal/fal.h) 按分区名查找并读、写、擦除。FAL 通过 [片内 Flash 适配](framework/bsp/flash/fal_flash_stm32f4.c) 操作硬件，板级分区由 [fal_cfg.h](framework/bsp/flash/fal_cfg.h) 定义。FlashDB 源码仍保存在 `framework/lib/flashdb/`，当前 Makefile 已将其排除。

## 构建

使用 GNU Make 和 Arm GNU 工具链编译。安装 STM32CubeCLT 并将 `make` 和 `arm-none-eabi-gcc` 加入 `PATH` 后，在项目根目录运行以下命令。

```sh
make -j4 all
```

编译中间文件按源码路径写入 `build/obj/`。链接和格式转换生成 `build/zhenjing3.elf`、`build/zhenjing3.hex`、`build/zhenjing3.bin`，链接映射为 `build/zhenjing3.map`。

当前构建纳入 `APP/Core`、HAL 和已接入的 BSP 与库。添加功能组件时，在 Makefile 中列出该组件的源码和头文件目录。接入 FreeRTOS 时，选用与当前芯片和编译器匹配的移植源码，以及一种堆实现。
