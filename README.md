# zhenjing3 振镜控制卡固件

本项目面向 STM32F407，按应用层 `APP` 和可复用框架 `framework` 组织。框架内部将功能组件、基础库和板级驱动分开。正式固件由根目录的 [Makefile](Makefile) 构建。

本次重构的新增接口、返回值和旧代码迁移方式见 [改动记录](CHANGELOG.md)。

## 目录结构

下图列出固件源码、构建入口和文档。省略空目录、编辑器配置及第三方库内部文件。

```text
.
├── APP/
│   ├── message/
│   │   ├── message.h                通道句柄、消息类型和公共收发接口
│   │   └── message.c                静态环形缓冲、初始化回调表和任务唤醒
│   ├── task/
│   │   ├── encoder.h                编码任务启动和中心帧接口
│   │   └── encoder.c                XY2-100 编码算法和任务状态机
│   └── Core/
│       ├── Inc/                     main.h、app_dma.h、FreeRTOSConfig.h 等
│       └── Src/
│           ├── main.c               系统启动、通道初始化和任务创建
│           ├── app_dma.c            DMA 双半区预填和中断补帧
│           ├── stm32f4xx_it.c       中断入口
│           └── …                    HAL 初始化、系统时钟、系统调用和内存支持
├── framework/
│   ├── component/
│   │   └── freertos/                内核和 Cortex-M4F 移植层
│   ├── lib/
│   │   ├── crc/                     CRC 校验
│   │   ├── fal/                     Flash 设备和分区管理
│   │   ├── flashdb/                 保留的源码，当前构建已排除
│   │   ├── loopbuf/                 loopbuf.c、loopbuf.h、loopbuf_static.h
│   │   └── utc/                     日期时间与时间戳转换
│   └── bsp/
│       ├── bsp.h                    外设驱动公共入口
│       ├── dma/                     DMA 通用接口和 STM32 硬件适配
│       ├── flash/                   片内 Flash 适配和分区表
│       ├── gpio/                    GPIO 驱动
│       ├── rtc/                     实时时钟驱动
│       ├── uart/                    串口驱动
│       └── wdt/                     看门狗驱动
├── Drivers/
│   ├── CMSIS/
│   └── STM32F4xx_HAL_Driver/
├── build/                           编译生成的中间文件和固件
├── startup_stm32f407xx.s            复位入口和中断向量表
├── STM32F407XX_FLASH.ld             链接和内存布局
├── Makefile                         固件构建入口
├── README.md                        工程结构和构建说明
└── CHANGELOG.md                     模块与接口变更记录
```

## 消息与编码

[消息初始化表](APP/message/message.c) 在串口中断和调度器启动前绑定静态存储。每条环只允许一个固定写者和一个固定读者。写者复制完整消息后发布写索引，读者完成复制后归还空间。各模块按以下方向使用通道。

| 通道句柄 | 单个元素 | 容量 | 接入进度 |
| --- | --- | ---: | --- |
| `uart_to_parser` | `uint8_t` | 2048 字节 | USART1 中断已写入接收环，解析任务待实现 |
| `parser_to_command` | `cmd_msg_t` | 100 条 | 解析和命令任务待实现 |
| `parser_to_calibration` | `point_t` | 1024 点 | 解析和校正任务待实现 |
| `calibration_to_encoder` | `position_msg_t` | 32 对 | 编码任务已接入，校正任务待实现 |
| `encoder_to_dma` | `frame_msg_t` | 32 帧 | 编码任务写入，同一 DMA 中断的半传输和传输完成回调读取 |

[消息接口](APP/message/message.h) 用通道句柄选择环形缓冲区。`message_send` 和 `message_receive` 每次收发一个完整元素，大小不匹配、写满或读空时返回 `false`。UART 的写端在初始化时绑定给 BSP，解析任务通过 `message_receive` 非阻塞读取。

[编码任务](APP/task/encoder.c) 按 `WAIT_POSITION → ENCODE_FRAME → SEND_FRAME` 循环。输入为空时等待位置字，输出满时保留当前帧，等待 DMA 释放空间后重试发送。任务通知只负责唤醒。DMA 缺帧时重复上一帧。当前 TIM1 触发和上游点位生成尚待接入。

## 各层职责

| 层 | 负责内容 | 示例 |
| --- | --- | --- |
| `APP` | 组织启动顺序、振镜业务、产品配置和命令处理 | `APP/Core/Src/main.c` 初始化系统时钟、调试串口和 FAL |
| `framework/component` | 提供可复用的功能组件 | FreeRTOS 内核与芯片移植，后续可加入通用命令分发组件 |
| `framework/lib` | 提供基础数据处理和存储能力 | CRC、环形缓冲、时间转换和 FAL 分区 API |
| `framework/bsp` | 提供板级外设接口，管理引脚、时钟、中断及 DMA 等硬件资源 | GPIO、UART、RTC、WDT 和片内 Flash |
| `Drivers` | 提供芯片厂商的 HAL 和 CMSIS | STM32F4 外设访问和 Cortex-M4 定义 |

### 启动顺序

[main.c](APP/Core/Src/main.c) 完成 HAL 和时钟配置后，按以下顺序启动应用。

1. `message_init()` 初始化五个通道，并把 `uart_to_parser` 绑定到串口 0。
2. `uart->init()` 和 `uart->open()` 启动 USART1，波特率为 115200。
3. `encoder_start()` 创建编码任务。[app_dma_init()](APP/Core/Src/app_dma.c) 用中心帧预填两个半区并启动 DMA，等待 TIM1 触发。
4. `fal_init()` 初始化分区，随后创建主任务并调用 `vTaskStartScheduler()`。

### 模块如何连接

- **应用与组件**。应用配置任务、优先级和栈大小。后续命令组件通过注册回调调用应用处理函数，具体命令和串口选择由应用决定。
- **外设驱动**。应用通过 [bsp.h](framework/bsp/bsp.h) 访问外设对象。以 UART 为例，`drv_uart` 提供收发接口和环形缓冲，`drvp_uart` 对接 STM32 HAL。后续加入 UART DMA 时，DMA 绑定和中断处理放在硬件适配层。
- **片内 Flash**。应用通过 [fal.h](framework/lib/fal/fal.h) 按分区名查找并读、写、擦除。FAL 通过 [片内 Flash 适配](framework/bsp/flash/fal_flash_stm32f4.c) 操作硬件，板级分区由 [fal_cfg.h](framework/bsp/flash/fal_cfg.h) 定义。FlashDB 源码仍保存在 `framework/lib/flashdb/`，当前 Makefile 已将其排除。

## 构建

使用 GNU Make 和 Arm GNU 工具链编译。安装 STM32CubeCLT 并将 `make` 和 `arm-none-eabi-gcc` 加入 `PATH` 后，在项目根目录运行以下命令。

```sh
make -j4 all
```

编译中间文件按源码路径写入 `build/obj/`。链接和格式转换生成 `build/zhenjing3.elf`、`build/zhenjing3.hex`、`build/zhenjing3.bin`，链接映射为 `build/zhenjing3.map`。

Makefile 自动收集 `APP` 下一级模块、BSP、基础库和组件目录中的源码，另行指定 FreeRTOS 的 GCC ARM_CM4F 移植和 heap_4。
