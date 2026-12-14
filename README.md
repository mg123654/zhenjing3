# zhenjing3 振镜控制卡固件

本项目面向 STM32F407，按应用层 `APP` 和可复用框架 `framework` 组织。框架内部将功能组件、基础库和板级驱动分开。正式固件由根目录的 [Makefile](Makefile) 构建。

**当前进度**　USART1 已接入解析、命令分发和应答。普通命令支持回显，点数据支持入环确认。校正任务和 TIM1 触发尚未接入，收到 LEN=0 的点应答只说明点已入环，不能据此判断振镜已移动。

[运行架构](#运行架构) · [目录结构](#目录结构) · [消息通道](#消息通道) · [模块接口](#模块接口) · [串口联调](#串口联调) · [构建](#构建) · [历史改动](CHANGELOG.md)

## 运行架构

通信由 parser 和 command 两个 FreeRTOS 任务处理。parser 负责组帧、解帧和分流，command 负责执行回调和提交应答。encoder 独立处理位置字。任务和中断通过 `message` 中的静态单生产者单消费者环形缓冲区传递数据，FreeRTOS 任务通知只负责唤醒。

```mermaid
flowchart LR
    RX["USART1 RXNE"] -->|uart_to_parser| P["parser"]
    P -->|"parser_to_command<br/>普通命令或点入环结果"| C["command"]
    C -->|command_to_uart| TX["USART1 TXE"]
    P -.->|"parser_to_calibration<br/>0xF0 点数据"| K["校正任务（待实现）"]
    K -.->|calibration_to_encoder| E["encoder"]
    E -->|encoder_to_dma| D["DMA 半传输 / 传输完成中断"]
    T["TIM1 更新事件（待接入）"] -.-> D
```

图中虚线表示尚未贯通的路径。点数据写入 `parser_to_calibration` 后，目前没有消费者释放空间，连续写满 1024 点后会返回满环错误。

### 任务与状态机

| 任务 | 优先级 | 栈深度（StackType_t 个数） | 状态与等待条件 |
| --- | ---: | ---: | --- |
| [parser](APP/task/parser/parser.c) | 2 | 320 | `WAIT_HEAD → READ_CMD → READ_LEN → READ_PAYLOAD → READ_CRC → READ_TAIL`。零长度跳过载荷，默认跳过 CRC。接收环空时等待数据，命令环满时保留当前消息等待空间。 |
| [command](APP/task/command/command.c) | 2 | 384 | `WAIT_COMMAND → EXECUTE_COMMAND → SEND_REPLY`。同步执行一次回调，发送环满时只重试提交应答。 |
| [encoder](APP/task/encoder/encoder.c) | 2 | 256 | `WAIT_POSITION → ENCODE_FRAME → SEND_FRAME`。等待位置字，帧环满时保留编码结果等待空间。 |

## 各层职责

| 层 | 负责内容 | 示例 |
| --- | --- | --- |
| `APP` | 组织启动顺序、振镜业务、产品配置和命令处理 | `APP/Core/Src/main.c` 初始化系统时钟、协议串口和 FAL |
| `framework/component` | 提供可复用的功能组件 | FreeRTOS 内核与芯片移植、通用命令分发组件 |
| `framework/lib` | 提供基础数据处理和存储能力 | CRC、环形缓冲、时间转换和 FAL 分区 API |
| `framework/bsp` | 提供板级外设接口，管理引脚、时钟、中断及 DMA 等硬件资源 | GPIO、UART、RTC、WDT 和片内 Flash |
| `Drivers` | 提供芯片厂商的 HAL 和 CMSIS | STM32F4 外设访问和 Cortex-M4 定义 |

### 系统时钟

[SystemClock_Config()](APP/Core/Src/main.c) 使用 8 MHz 外部无源晶振（HSE，非旁路）。PLL 参数为 M=8、N=192、P=6、Q=4。VCO 为 192 MHz，SYSCLK 为 32 MHz，PLLQ 输出为 48 MHz。AHB 二分频后内核时钟 HCLK 为 16 MHz，APB1、APB2 均不分频，PCLK1 和 PCLK2 均为 16 MHz。

复位时先使用 HSI，初始化后切换到 HSE 驱动的 PLL。若晶振起振、PLL 锁定或时钟切换失败，程序进入 `Error_Handler()`。更换晶振时需同步检查 HAL 和 CMSIS 的 `HSE_VALUE` 以及 PLL 参数。

### 启动顺序

[main.c](APP/Core/Src/main.c) 完成 HAL 和时钟配置后，按以下顺序启动应用。

1. `message_init()` 初始化六个通道，并把 `uart_to_parser` 绑定到串口 0。
2. `uart->init()` 和 `uart->open()` 启动 USART1，波特率为 115200。
3. `fal_init()` 初始化分区。依次创建 encoder、command、parser 任务。
4. [app_dma_init()](APP/Core/Src/app_dma.c) 尝试预填中心帧并启动 DMA，主函数忽略其返回值，随后调用 `vTaskStartScheduler()`。

## 目录结构

下图列出固件源码、构建入口和文档。省略空目录、编辑器配置及第三方库内部文件。

```text
.
├── APP/
│   ├── message/
│   │   ├── message.h                通道句柄、消息类型和公共收发接口
│   │   └── message.c                静态环形缓冲、初始化回调表和任务唤醒
│   ├── task/
│   │   ├── parser/                  parser.c/h，串口组帧、解帧和分流
│   │   ├── command/                 command.c/h，命令表和同步应答
│   │   └── encoder/                 encoder.c/h，XY2-100 编码和任务状态机
│   └── Core/
│       ├── Inc/                     main.h、app_dma.h、FreeRTOSConfig.h 等
│       └── Src/
│           ├── main.c               系统启动、通道初始化和任务创建
│           ├── app_dma.c            DMA 双半区预填和中断补帧
│           ├── stm32f4xx_it.c       中断入口
│           └── …                    HAL 初始化、系统时钟、系统调用和内存支持
├── framework/
│   ├── framework.h                  APP 访问框架的统一头文件
│   ├── component/
│   │   ├── cmd/                     cmd.c/h，按命令码索引回调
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

## 消息通道

[消息初始化表](APP/message/message.c) 在串口中断和调度器启动前绑定静态存储。每条环只允许一个固定写者和一个固定读者。写者复制完整消息后发布写索引，读者完成复制后归还空间。各模块按以下方向使用通道。

| 通道句柄 | 单个元素 | 容量 | 接入进度 |
| --- | --- | ---: | --- |
| `uart_to_parser` | `uint8_t` | 2048 字节 | USART1 RXNE 中断写入，解析任务读取 |
| `parser_to_command` | `cmd_msg_t` | 100 条 | 普通命令或点入环结果，命令任务按顺序处理 |
| `parser_to_calibration` | `point_t` | 1024 点 | 解析任务写入，校正任务待实现 |
| `calibration_to_encoder` | `position_msg_t` | 32 对 | 编码任务已接入，校正任务待实现 |
| `command_to_uart` | `tx_msg_t` | 16 帧 | 命令任务写入，USART1 TXE 中断逐字节发送 |
| `encoder_to_dma` | `frame_msg_t` | 32 帧 | 编码任务写入，同一 DMA 中断的半传输和传输完成回调读取 |

### 消息字段

| 类型 | 字段与单位 |
| --- | --- |
| `cmd_msg_t` | `uint8_t cmd, len, payload[64]`。只读取前 `len` 字节。点命令进入命令环前，原始坐标已替换为入环结果。 |
| `tx_msg_t` | `uint8_t len, data[69]`。这里的 `len` 是完整串口帧的字节数，包含帧头、帧尾及可选 CRC。 |
| `point_t` | `uint16_t x, y, h`。x、y 每单位 0.02 mm，h 每单位 0.1 mm。 |
| `position_msg_t` | `uint16_t wx, wy`。两轴均采用偏移二进制，中心为 `0x8000`。 |
| `frame_msg_t` | `uint32_t words[20]`。每个字对应一个位周期内 X、Y 和 SYNC 的 GPIOB BSRR 写入值。 |

## 模块接口

### 框架统一入口

APP 中使用框架接口的源文件统一包含 `#include "framework.h"`。[framework.h](framework/framework.h) 汇总 FreeRTOS 任务接口、SysTick 转发声明、cmd、loopbuf、FAL、CRC、UTC 和 BSP。下文链接到各模块头文件，方便查阅原始声明。

新增需要向 APP 公开的框架接口时，在统一入口引入对应公共头文件。框架内部仍按需包含各自的依赖。APP 自有头文件、标准库、HAL 和 CMSIS 保持独立引用。

### 消息收发

[message.h](APP/message/message.h) 定义通道句柄 `message_handle_t` 和消息类型。收发按值复制，每次操作一个完整元素，`size` 传 `sizeof(消息变量)`，与载荷长度无关。

| 接口 | 调用约定 |
| --- | --- |
| `bool message_init(void)` | 在 UART 初始化前调用一次。逐项初始化静态环并绑定接收回调，任一项失败返回 `false`。 |
| `bool message_send(message_handle_t handle, const void *item, uint32_t size)` | 非阻塞。成功返回 `true`，环满、参数错误或消息长度越界返回 `false`。`uart_to_parser` 由驱动写入，禁止通过此接口发送。向 `command_to_uart` 提交成功后启动 TXE 中断。 |
| `bool message_receive(message_handle_t handle, void *item, uint32_t size)` | 非阻塞。成功时取出并移除一条消息，环空或参数错误时返回 `false`。 |
| `void message_wait(message_handle_t handle, message_event_t event)` | 仅任务调用。读者用 `WAIT_DATA`，写者用 `WAIT_SPACE`，唤醒后重新尝试收发。UART 接收环只支持等待数据。 |
| `bool message_rx_lost(void)` | 仅 parser 调用。检测到 UART 接收错误或接收环溢出时清除丢失标志、丢弃残留字节并返回 `true`，解析器回到等待帧头状态。 |

扩展通道时，在 `message.h` 增加 `A_to_B` 枚举和元素类型，在 [message.c](APP/message/message.c) 增加静态数组及 `channels[]` 表项。为新通道指定唯一写者和读者。只有确认失败原因是环满或环空时才等待重试。

### 任务启动与帧处理

三个 `*_start()` 接口创建任务成功时返回 `true`，重复启动或创建失败返回 `false`。

| 头文件 | 公开接口 | 用途 |
| --- | --- | --- |
| [parser.h](APP/task/parser/parser.h) | `bool parser_start(void)` | 创建字节解析任务，完整帧通过消息通道分流。 |
| [parser.h](APP/task/parser/parser.h) | `bool parser_pack(const cmd_msg_t *msg, tx_msg_t *tx)` | 根据 CRC 开关组装完整帧，不执行发送。空指针或载荷超过 64 字节返回 `false`。 |
| [command.h](APP/task/command/command.h) | `bool command_start(void)` | 创建命令任务。头文件同时定义命令编号和应答错误码。 |
| [encoder.h](APP/task/encoder/encoder.h) | `bool encoder_start(void)` | 创建编码任务，输入为已量化的两轴位置字。 |
| [encoder.h](APP/task/encoder/encoder.h) | `void encode_center(uint32_t out[ENCODE_FRAME_WORDS])` | 将两轴中心帧写入调用方提供的 20 字数组，供 DMA 预填。 |
| [app_dma.h](APP/Core/Inc/app_dma.h) | `int app_dma_init(void)` | 配置输出引脚，预填两个半区并启动循环 DMA，成功返回 0。 |
| [app_dma.h](APP/Core/Inc/app_dma.h) | `void app_dma_stop(void)` | 等待 DMA 停止，保留两个半区的内容。 |

[编码实现](APP/task/encoder/encoder.c) 按每轴 `001 + 16 位数据 + 偶校验位` 生成 20 位帧，高位先发，最后一位 SYNC 拉低。[DMA 回调](APP/Core/Src/app_dma.c) 在半传输时补 A 区，传输完成时补 B 区。帧环为空时复制另一半区，重复上一帧。

### 命令分发与新增命令

[cmd.h](framework/component/cmd/cmd.h) 提供通用同步分发接口。产品命令编号和回调表留在 APP 层。

```c
typedef uint8_t (*cmd_handler_t)(uint8_t argc, const uint8_t *argv,
                                 uint8_t *reply, uint8_t capacity);

int cmd_dispatch(const cmd_handler_t *table, size_t count, uint8_t id,
                 uint8_t argc, const uint8_t *argv, uint8_t *reply, uint8_t capacity);
```

1. 在 [command.h](APP/task/command/command.h) 中分配唯一命令码，在 [command.c](APP/task/command/command.c) 中实现回调并加入 `command_table`，表项写作 `[CMD_XXX] = cmd_xxx`。
2. 回调按 `argc` 字节解释二进制 `argv`，自行检查参数。写入 `reply` 前检查 `capacity`，返回实际写入的字节数。两个缓冲区指针只在本次调用期间有效。
3. `cmd_dispatch` 直接索引 `table[id]`，`count` 为数组元素数。未注册、索引越界、参数无效或回调返回长度超出容量时返回 `-1`。当前命令任务把这些失败统一映射为 `CMD_UNSUPPORTED`。
4. 命令任务沿用请求 CMD 组帧，回调返回 0 时仍发送 `LEN=0` 的应答。回调无需直接操作 UART。

### BSP 与基础库

统一入口通过 [bsp.h](framework/bsp/bsp.h) 引入外设对象。`drv_*` 提供公共接口，`drvp_*` 实现 STM32 硬件适配。

| 模块 | 主要接口及约定 |
| --- | --- |
| [UART](framework/bsp/uart/drv_uart.h) | `uart->bind_rx(index, buffer, event)` 在 `init` 前绑定接收环，`event(false)` 表示接收失败。`uart->start_tx(index, next)` 开启 TXE，回调逐字节供数，返回 `false` 时关闭 TXE。协议通道由 message 管理，其他任务不要直接读写 USART1。 |
| [DMA](framework/bsp/dma/drv_dma.h) | `dma->init(&cfg)` 返回句柄或负错误码，`start` 启动，`stop_wait` 等待停止，`remaining`、`get_state`、`get_error` 查询传输状态。 |
| [GPIO](framework/bsp/gpio/drv_gpio.h) | `gpio->set_mode`、`write`、`read`、`toggle` 配置和访问引脚，`attach_irq` 注册中断回调。 |
| [RTC](framework/bsp/rtc/drv_rtc.h) 与 [WDT](framework/bsp/wdt/drv_wdt.h) | `rtc->get_dt`、`rtc->read` 读取时间，`wdt->init`、`start`、`feed` 管理看门狗。 |
| [环形缓冲区](framework/lib/loopbuf/loopbuf_static.h) | `loopbuf_init_static` 绑定静态存储，`loopbuf_push` 和 `loopbuf_pop` 按指定字节数完整写入或取出。应用任务统一使用 message。 |
| [FAL](framework/lib/fal/fal.h) | `fal_init` 初始化分区，`fal_partition_find` 按名称查找分区，`fal_partition_read`、`fal_partition_write`、`fal_partition_erase` 访问分区。布局见 [fal_cfg.h](framework/bsp/flash/fal_cfg.h)。FlashDB 已排除在当前构建之外。 |
| [CRC](framework/lib/crc/crc.h) 与 [UTC](framework/lib/utc/utc.h) | `crc16` 提供通用校验，串口 CRC8 在 parser 内实现。`utc_opt->timestamp_to_utc` 和 `utc_opt->utc_to_timestamp` 转换时间。 |

## 串口联调

USART1 使用 115200 8N1，关闭 printf 输出。上下行均为 `55 CMD LEN PAYLOAD [CRC8] AA`，CMD 和 LEN 各占 1 字节，LEN 为 0～64。默认省略 CRC 字节。在 [parser.h](APP/task/parser/parser.h) 将 `PARSER_CRC_ENABLE` 改为 1 即启用 CRC-8/ATM，覆盖 CMD、LEN 和载荷，多项式 0x07，初值 0，不反射，末异或 0。

上位机建议每发一帧等待同 CMD 应答后再发下一帧。命令任务同步调用 [命令表](APP/task/command/command.c) 中的 `command_table[cmd]`，回调写入 reply 并返回有效字节数，返回 0 仍发送空载荷帧。应答入发送环后才处理下一条命令。格式错误或断流的帧丢弃，无应答。接收环溢出会清除残留字节并重新找帧头。

| 命令 | 下行示例（CRC 关） | 上行示例 | 含义 |
| --- | --- | --- | --- |
| 0x00 | `55 00 02 55 AA AA` | `55 00 02 55 AA AA` | 联调回显，允许任意二进制载荷 |
| 0xF0 | `55 F0 06 01 00 02 00 03 00 AA` | `55 F0 00 AA` | 小端 uint16 的 x、y、h 已写入校正环，仅确认接收 |
| 0xF0 | `55 F0 00 AA` | `55 F0 01 02 AA` | 点载荷长度错误，环满则错误字节为 03 |
| 未注册 | `55 03 00 AA` | `55 03 01 01 AA` | 暂不支持该命令，未执行业务操作 |

错误字节按命令解释。`0x01` 为未支持的命令，`0x02` 为点载荷长度错误，`0x03` 为点环已满。回显载荷允许包含这些值。当前 parser 只检查点载荷长度并按小端解码，坐标范围和高度有效性尚未校验。

## 构建

使用 GNU Make 和 Arm GNU 工具链编译。安装 STM32CubeCLT 并将 `make` 和 `arm-none-eabi-gcc` 加入 `PATH` 后，在项目根目录运行以下命令。

```sh
make -j4 all
```

编译中间文件按源码路径写入 `build/obj/`。链接和格式转换生成 `build/zhenjing3.elf`、`build/zhenjing3.hex`、`build/zhenjing3.bin`，链接映射为 `build/zhenjing3.map`。

Makefile 自动收集 `APP` 下两级模块、BSP、基础库和组件目录中的源码，另行指定 FreeRTOS 的 GCC ARM_CM4F 移植和 heap_4。
