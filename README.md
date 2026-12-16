# zhenjing3 振镜控制卡与上位机

项目包含 [Web Serial 上位机](host/index.html) 和 STM32F407 固件。上位机生成轨迹并逐点下发，控制卡执行静态校正、XY2-100 编码和定时输出。固件业务放在 `APP`，可复用组件、基础库和板级驱动放在 `framework`。根目录的 [Makefile](Makefile) 只构建固件。

**当前进度**　USART1 点数据经静态校正、编码后由 TIM1 和 DMA 输出。默认场中心为原点，上电从 FlashDB 加载有效网格，未随工程提供实测表。固件启动即发送中心帧，可能带动振镜。点应答 LEN=0 只说明点已入环，实际波形与到位情况仍需实测。

[近期改动](#近期改动) · [上位机](#上位机) · [轨迹下发](#按轨迹下发) · [运行架构](#运行架构) · [目录结构](#目录结构) · [消息通道](#消息通道) · [模块接口](#模块接口) · [串口联调](#串口联调) · [全局参数表](#全局参数表) · [静态校正](#静态校正) · [校正表在线更新](#校正表在线更新) · [构建](#构建) · [测试与验证](#测试与验证) · [历史改动](CHANGELOG.md)

## 近期改动

| 模块 | 当前行为 | 代码入口 |
| --- | --- | --- |
| 全局参数表 | 读取和写入场中心、工作半幅。上电加载，共用校正表的 FlashDB 实例。 | [pram.h](APP/pram/pram.h) · [实现](APP/pram/pram.c) |
| 校正表更新 | `0x10` 批量上传，支持进度固化、断电续传、校验后切换。 | [上位机](host/calibration.js) · [固件](APP/task/calibration/calibration_table/) |
| 轨迹运动 | 折线支持点选、文件导入和插值。圆形支持圆心、半径、方向及每圈点数。两种轨迹均可单次或循环执行。 | [trajectory.js](host/trajectory.js) · [app.js](host/app.js) |
| 串口命令 | 增加设备查询 `0x01`、位置字试算 `0x02` 和有符号点 `0xF1`，保留回显及旧版 `0xF0`。 | [protocol.js](host/protocol.js) · [command.c](APP/task/command/command.c) |
| 校正与轴映射 | 接入 81 × 81 双线性校正表接口。按当前安装方向，视平面 X 从 PB6 输出，Y 从 PB5 输出。 | [calibration.c](APP/task/calibration/calibration.c) · [encoder.c](APP/task/encoder/encoder.c) |
| 实时输出 | 8 MHz HSE 倍频至 168 MHz。TIM1 产生 2 MHz 时钟，DMA 按半区批量取帧，TIM7 负责延迟唤醒编码任务。 | [app_dma.c](APP/Core/Src/app_dma.c) · [message.c](APP/message/message.c) |

轨迹计算、循环和停止均在浏览器端执行。已有支持点命令和设备查询的固件可直接使用这些上位机功能，无需为圆形或循环单独烧录。

## 上位机

用桌面 Chrome 或 Edge 打开 [host/index.html](host/index.html)，不需要安装依赖或启动服务器。点击侧栏的「连接串口」，选择控制卡对应的 USB 串口。默认 115200、8N1、CRC 关闭。启用 CRC 的固件需要在连接前勾选 CRC-8/ATM。

- **视平面点动**　面向屏幕，向右为 +X，向上为 +Y，单位为 mm。原点为工件坐标 (0, 0)，光轴交点为场中心 (cx, cy)，默认两者重合，参数表可修改场中心。Z 是出射点到靶面的正距离，对应协议中的 h。安装方向需通过实机确认。每次发送的是绝对目标点，连续点击不会累加位移。
- **幅面**　设置工作半幅后，视图按靶距缩放工作幅面。未设置工作半幅且未配置表时，视图显示场中心两侧各 Z × tan(22°) 的理想几何范围。Z = 1000 mm 时每轴约 ±404.03 mm。仅配置表时显示 ±0.40 Z 的查表范围。实际保证精度的工作幅面仍需实测确定。X/Y 步距 0.02 mm，Z 步距 0.1 mm。
- **选点**　单击网格或修改数值只改变预览。「选中场中心」也只更新输入。点击「发送目标点」才会下发。命令调试页的「位置字试算」可复用当前坐标，只返回 WX、WY，不入队。新版固件报告输出未就绪时，点动禁用，仍可试算。断开串口不会停止 XY2 输出。
- **校正表更新**　支持 CSV、TXT 和 BIN 文件，显示接收和固化进度。设备需注册 `0x10`。详见[校正表在线更新](#校正表在线更新)。
- **命令调试**　连接时自动查询设备命令表，也可手动同步。一次等待一条同 CMD 应答，收发记录显示帧、反馈和错误。1.5 秒超时后断开，不自动重发。旧版设备返回不支持查询时回退到 00、F0，按默认中心预览，不支持负坐标。
- **扩展**　在 [index.html](host/index.html) 的 main 中添加带唯一 id、data-title、data-icon 的 section，侧栏自动注册。在 [protocol.js](host/protocol.js) 的 commands 中定义命令名称、输入类型和提示，在 [app.js](host/app.js) 的 feedback 中解释回包。同步到未知命令时可直接使用 HEX 收发。当前单帧查询最多列出 54 个命令。

### 按轨迹下发

在「视平面点动」切换至「轨迹」，设定整条轨迹共用的 Z。可单击网格依次添加路径点，也可直接粘贴或导入 CSV / TXT（最多 1 MB）。每行一对绝对坐标，单位 mm，允许首行 X,Y。示例为两段折线。

```csv
X,Y
0,0
10,0
10,5
```

- **插值间距**　填 0 保留原始点及重复点。正值从 0.02 mm 起，每段按长度除以间距向上取整分段，再将插值坐标量化到 0.02 mm。保留各拐点，勾选闭合后末段回到首点。最多 20000 点。上例间距 1 mm 时共 16 点。
- **下发频率**　默认 20 Hz，可设 0.1～500 Hz，表示每秒发送的目标点数。上例 16 点理想首末发送间隔为 0.75 秒。浏览器调度、串口与固件应答影响实际速率，无硬实时保证。每个点收到入队应答后才允许发送下一点，迟到不追发。界面显示确认数量和平均下发频率。
- **圆形轨迹**　选择「圆形轨迹」，依次点击网格指定圆心和半径，也可输入参数。起点在圆心右侧，按选定的顺时针或逆时针方向等角度采样。每圈 8～19999 点，量化后相邻点重合时需要减少点数或增大半径。单次执行会在末尾再发送起点，完成闭合。
- **循环执行**　默认关闭。勾选后点击「开始循环」，圆形和闭合折线沿原方向连续运行，圈与圈之间共用起点。开放折线沿原路往返。显示已完成周期数、累计确认点数和平均下发频率。圆形每圈 100 点、20 Hz 时，理想每圈 5 秒。
- **运行与停止**　连接并同步到输出就绪的设备后，检查橙色起点及整条路径。首点直接下发，不从当前位置自动插值。绿色表示已确认入队，不代表实际到位。按停止或 Esc、离开功能页、页面隐藏、断线、超时或设备报错会停止继续下发。已经发出的点仍可能执行，停止按钮不会清空控制卡队列或关闭输出。

## 运行架构

控制卡运行四个应用任务。parser 解析和分流，command 执行回调并组装应答，calibration 将物理目标转换为位置字，encoder 生成 GPIO 控制序列。任务和中断通过 `message` 中的静态单生产者单消费者环形缓冲区传递数据，FreeRTOS 任务通知只负责唤醒。

```mermaid
flowchart LR
    H["上位机 · 单点 / 轨迹 / 命令"] -->|Web Serial| RX["USART1 RXNE"]
    RX -->|uart_to_parser| P["parser"]
    P -->|"parser_to_command<br/>普通命令或点入环结果"| C["command"]
    C -->|"0x11 / 0x12"| R["pram · 全局参数表"]
    R -->|中心及工作半幅| K
    C -->|"0x10"| U["calibration_update"]
    U --> G["calibration_table · FlashDB / FAL"]
    G -->|整表校验后切换| K
    C -->|command_to_uart| TX["USART1 TXE"]
    TX -->|同 CMD 应答| H
    P -->|"parser_to_calibration<br/>0xF0 / 0xF1 点数据"| K["calibration"]
    K -->|calibration_to_encoder| E["encoder"]
    E -->|encoder_to_dma| D["DMA 半传输 / 传输完成中断"]
    D -->|回填空闲半区| B["A / B 各 8 帧"]
    D -.->|编码任务等待空位| W["TIM7 软件中断"]
    W -.->|任务通知| E
    B -->|读取 BSRR 字| M["DMA2 Stream5"]
    T["TIM1 更新事件 · 2 MHz"] --> M
    T --> CLK["PE9 · TIM1_CH1"]
    M --> OUT["PB6 · X / PB5 · Y / PB7 · SYNC"]
    M -.->|HT / TC| D
```

图中实线表示数据传输或硬件触发，虚线表示中断和任务唤醒。点命令在 parser 入环后即产生接收结果，位置处理与应答并行进行。`0x02` 由命令回调直接调用校正函数，不进入点队列。

| 节拍 | 频率 | 每次完成的工作 |
| --- | ---: | --- |
| 上位机下发 | 0.1～500 Hz（设定值） | 等待上一点应答后下发下一点 |
| DMA 半区回填 | 12.5 kHz | 每 80 µs 最多读取 8 个新帧，缺帧时保持最后位置 |
| XY2-100 输出 | 100 kHz | 每 10 µs 并行发送 X、Y 各一帧，允许重复位置 |
| TIM1 更新 | 2 MHz | 每 500 ns 触发一次 DMA 写入 GPIOB BSRR |

### 任务与状态机

| 任务 | 优先级 | 栈深度（StackType_t 个数） | 状态与等待条件 |
| --- | ---: | ---: | --- |
| [parser](APP/task/parser/parser.c) | 2 | 320 | `WAIT_HEAD → READ_CMD → READ_LEN → READ_PAYLOAD → READ_CRC → READ_TAIL`。零长度跳过载荷，默认跳过 CRC。接收环空时等待数据，命令环满时保留当前消息等待空间。 |
| [command](APP/task/command/command.c) | 2 | 1280 | `WAIT_COMMAND → EXECUTE_COMMAND → SEND_REPLY`。同步执行一次回调，发送环满时只重试提交应答。 |
| [calibration](APP/task/calibration/calibration.c) | 2 | 320 | `WAIT_POINT → CALIBRATE_POINT → SEND_POSITION`。无效点丢弃，位置环满时保留计算结果等待空间。 |
| [encoder](APP/task/encoder/encoder.c) | 2 | 256 | `WAIT_POSITION → ENCODE_FRAME → SEND_FRAME`。等待位置字，帧环满时保留编码结果等待空间。 |

## 各层职责

| 层 | 负责内容 | 示例 |
| --- | --- | --- |
| `host` | 视平面交互、轨迹生成、串口调度和反馈 | `trajectory.js` 生成点列，`app.js` 通过 Web Serial 收发 |
| `APP` | 组织启动顺序、振镜业务、产品配置和命令处理 | `APP/Core/Src/main.c` 初始化系统时钟、协议串口和 FAL |
| `framework/component` | 提供可复用的功能组件 | FreeRTOS 内核与芯片移植、通用命令分发组件 |
| `framework/lib` | 提供基础数据处理和存储能力 | CRC、环形缓冲、时间转换和 FAL 分区 API |
| `framework/bsp` | 提供板级外设接口，管理引脚、时钟、中断及 DMA 等硬件资源 | GPIO、UART、RTC、WDT 和片内 Flash |
| `Drivers` | 提供芯片厂商的 HAL 和 CMSIS | STM32F4 外设访问和 Cortex-M4 定义 |

### 系统时钟

[SystemClock_Config()](APP/Core/Src/main.c) 使用 8 MHz 外部无源晶振（HSE，非旁路）。PLL 参数为 M=8、N=336、P=2、Q=7。SYSCLK 和 HCLK 为 168 MHz，PLLQ 输出为 48 MHz。APB1 四分频为 42 MHz，APB2 二分频为 84 MHz，TIM1 输入为 168 MHz。Flash 等待周期为 5。

复位时先使用 HSI，初始化后切换到 HSE 驱动的 PLL。若晶振起振、PLL 锁定或时钟切换失败，程序进入 `Error_Handler()`。更换晶振时需同步检查 HAL 和 CMSIS 的 `HSE_VALUE` 以及 PLL 参数。

### 引脚与 XY2-100 时序

| 信号 | MCU 引脚 | 配置 |
| --- | --- | --- |
| 板端 X_DATA / Y_DATA / SYNC | PB5 / PB6 / PB7 | Very High 推挽，DMA2 Stream5 Channel 6 写 GPIOB BSRR |
| CLK | PE9 | AF1 TIM1_CH1，PWM1 高有效，PSC=0，ARR=83，CCR1=42 |
| USART1 TX / RX | PA9 / PA10 | AF7，115200 8N1 |

当前安装方向下，**视平面 X → PB6（板端 Y_DATA），视平面 Y → PB5（板端 X_DATA）**。仅在 [encode_frame](APP/task/encoder/encoder.c) 交换两轴，方向符号不变。上位机、点协议、校正表和试算结果均按视平面 X、Y 顺序。

设计值为 2 MHz、50% 占空比、每帧 10 µs。默认按接收端下降沿采样设计。上升沿对应更新事件，DMA 随后写数据。实际建立时间受总线延迟影响，需核实驱动器采样边沿并用逻辑分析仪测量。首帧两轴均为 0x8000，SYNC 仅最后一位为低。

DMA 每半区 8 帧，每 80 µs 回填一次，中断频率 12.5 kHz。新点通常需等待约 80～160 µs 才能从帧环送到引脚，另加队列排队和任务处理时间。中断错过回填窗口（剩余不超过 40 µs 或半区错误）时，若两区已稳定保持同一位置，则重复当前帧，留到下次有效中断再取新帧。`deferred_refills` 记录延后次数。两区仍待同步时错过窗口或 DMA 出错，会关闭 TIM1 输出，需排查原因并复位。停钟不代表振镜回中或激光关闭。这里没有激光控制逻辑。

### DMA 中断耗时

XY2 初始化后，DMA2 Stream5 使用优先级 4，TIM7 软件中断使用 5，USART1 使用 6。DMA 可以抢占普通串口处理和 FreeRTOS 的 BASEPRI 临界区。全局关中断、Flash 擦写及更高优先级中断仍可能推迟响应。

DMA 每次批量读取至多 8 帧，不调用 FreeRTOS API。只有编码任务登记等待空位时，才挂起 TIM7 中断。TIM7 重新检查等待者并调用任务通知，多次挂起允许合并。这里占用 TIM7 中断向量，不开启 TIM7 计数器。后续如需 TIM7 硬件中断，须先迁移该向量。默认调试构建对 DMA、message 和 loopbuf 使用 `-O2`。

旧版使用一个暂存帧和两个半区版本号，待两区都同步后才允许发布下一点。当前以 SPSC 写索引发布完整帧，允许多点排队，单点填满当前半区后只需再同步另一半区一次，多点则按顺序发送并在末尾保持最后位置。

通过当前 ELF 的符号定位以下计数器，复位后重新统计。不要沿用旧版地址。

| 符号 | 含义 |
| --- | --- |
| `dma2_s5_peak_cycles` | DWT 记录的 DMA 中断分发和回调峰值周期数。168 MHz 下除以 168 得到 µs，不含进入中断前的等待和异常入栈、退栈。 |
| `peak_lag_words` | 回填入口读取 NDTR 时当前半区已传输的最大字数。乘以 0.5 µs 估算从半区切换到进入回填的延迟，不统计已跨区的样本。 |
| `deferred_refills` | 保持同一位置时，因错过窗口而跳过的回填次数。 |

### 启动顺序

[main.c](APP/Core/Src/main.c) 完成 HAL 和时钟配置后，按以下顺序启动应用。

1. 启用 CCM RAM，`pram_init()` 初始化 FAL 和共享 FlashDB，加载全局参数。将 `g_pram` 绑定到 `calibration.params`，再调用 `calibration_table_init()` 加载网格。
2. `message_init()` 初始化六个通道，并把 `uart_to_parser` 绑定到串口 0。
   `uart->init()` 和 `uart->open()` 启动 USART1，波特率为 115200。
3. 依次创建 encoder、calibration、command、parser 任务。
4. 主函数调用 `vTaskStartScheduler()`。编码任务调用 [app_dma_init()](APP/Core/Src/app_dma.c) 预填中心帧，启动 DMA 后再开启 TIM1。初始化失败时编码任务退出，串口诊断仍可用。

## 目录结构

下图列出上位机、固件、测试与构建入口。省略编辑器配置、临时目录和第三方库的内部文件。`build/` 由构建生成。

```text
.
├── host/                            本地 Web Serial 上位机
│   ├── index.html                   侧栏、视平面、命令调试与收发记录
│   ├── style.css                    页面布局和样式
│   ├── app.js                       页面注册、串口会话、反馈和绘图
│   ├── calibration.js               校正表文件解析、CRC32、批量组包和应答校验
│   ├── trajectory.js                折线插值、圆形采样、循环与逐点调度
│   └── protocol.js                  命令描述、坐标编码、组帧及解帧
├── APP/
│   ├── pram/
│   │   ├── pram.c/h                 全局参数、启动加载与命令回调
│   │   └── pram_store.c/h           参数和网格共用的 FAL、FlashDB 读写
│   ├── message/
│   │   ├── message.h                通道句柄、消息类型和公共收发接口
│   │   └── message.c                通道表、批量收发和 TIM7 延迟唤醒
│   ├── task/
│   │   ├── parser/                  parser.c/h，串口组帧、解帧和分流
│   │   ├── command/                 command.c/h，命令表和同步应答
│   │   ├── calibration/             calibration.c/h，静态校正与位置字量化
│   │   │   └── calibration_table/
│   │   │       ├── calibration_table.c/h   FlashDB 存储、断点和生效表读取
│   │   │       └── calibration_update.c/h  0x10 批量更新命令回调
│   │   └── encoder/                 encoder.c/h，XY2-100 编码和任务状态机
│   └── Core/
│       ├── Inc/                     main.h、app_dma.h、FreeRTOSConfig.h 等
│       └── Src/
│           ├── main.c               系统启动、通道初始化和任务创建
│           ├── app_dma.c            DMA 双半区预填和中断补帧
│           ├── stm32f4xx_it.c       内核异常和 SysTick，外设中断见各驱动
│           └── …                    HAL 初始化、系统时钟、系统调用和内存支持
├── framework/
│   ├── framework.h                  APP 访问框架的统一头文件
│   ├── component/
│   │   ├── cmd/                     cmd.c/h，按命令码索引回调
│   │   └── freertos/                内核和 Cortex-M4F 移植层
│   ├── lib/
│   │   ├── crc/                     CRC 校验
│   │   ├── fal/                     Flash 设备和分区管理
│   │   ├── flashdb/                 KVDB 2.2.0，使用 FAL 存储
│   │   ├── loopbuf/                 loopbuf.c、loopbuf.h、loopbuf_static.h
│   │   ├── string_splitting/        本地预留空目录，未参与构建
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
├── tests/
│   ├── host/                        本机 C 测试桩，与根目录 host/ 上位机分开
│   │   ├── framework.h              FreeRTOS 任务接口替身
│   │   └── xy2/stm32f4xx_hal.h      GPIO、TIM、NVIC 模拟接口
│   ├── calibration_table_test.c     内存 Flash、断电和版本切换测试
│   ├── calibration_ui.cjs           浏览器与 C 更新回调联调
│   ├── calibration_test.c           校正、边界和满环重试
│   ├── command_test.c               解析、命令发现、试算和点命令
│   ├── message_batch_test.c         跨环读取和延迟通知合并
│   ├── xy2_test.c                   轴映射、DMA 回填和异常停钟
│   ├── host_protocol.cjs            上位机协议及坐标编码
│   ├── trajectory.cjs               轨迹生成、节拍、循环和取消
│   ├── trajectory_ui.cjs            Chrome 模拟串口交互
│   └── uart_loopback.py             实机 USART1 回环
├── build/                           编译生成的中间文件和固件
├── mermaid-diagram.png              项目保留的静态图，当前链路见上方运行架构
├── startup_stm32f407xx.s            复位入口和中断向量表
├── STM32F407XX_FLASH.ld             链接和内存布局
├── Makefile                         固件构建入口
├── README.md                        工程结构和构建说明
└── CHANGELOG.md                     模块与接口变更记录
```

## 消息通道

[消息初始化表](APP/message/message.c) 在串口中断和调度器启动前绑定静态存储。每条环只允许一个固定写者和一个固定读者。写者复制完整消息后发布写索引，读者完成复制后归还空间。各模块按以下方向使用通道。

| 通道句柄 | 单个元素 | 容量 | 生产者和消费者 |
| --- | --- | ---: | --- |
| `uart_to_parser` | `uint8_t` | 2048 字节 | USART1 RXNE 中断写入，解析任务读取 |
| `parser_to_command` | `cmd_msg_t` | 100 条 | 普通命令或点入环结果，命令任务按顺序处理 |
| `parser_to_calibration` | `point_t` | 1024 点 | 解析任务写入，校正任务读取 |
| `calibration_to_encoder` | `position_msg_t` | 32 对 | 校正任务写入，编码任务读取 |
| `command_to_uart` | `tx_msg_t` | 16 帧 | 命令任务写入，USART1 TXE 中断逐字节发送 |
| `encoder_to_dma` | `frame_msg_t` | 32 帧 | 编码任务写入，同一 DMA 中断的半传输和传输完成回调读取 |

### 消息字段

| 类型 | 字段与单位 |
| --- | --- |
| `cmd_msg_t` | `uint8_t cmd, len, payload[64]`。只读取前 `len` 字节。点命令进入命令环前，原始坐标已替换为入环结果。 |
| `tx_msg_t` | `uint8_t len, data[69]`。这里的 `len` 是完整串口帧的字节数，包含帧头、帧尾及可选 CRC。 |
| `point_t` | 环内为 `int32_t x, y` 和 `uint16_t h`，可同时容纳 F0 和 F1。串口仍为 6 字节。x、y 每单位 0.02 mm，h 每单位 0.1 mm。 |
| `position_msg_t` | `uint16_t wx, wy`。两轴均采用偏移二进制，中心为 `0x8000`。 |
| `frame_msg_t` | `uint32_t words[20]`。每个字对应一个位周期内 X、Y 和 SYNC 的 GPIOB BSRR 写入值。 |

## 模块接口

### 上位机轨迹接口

[trajectory.js](host/trajectory.js) 处理二维坐标数组，单位为 mm。[app.js](host/app.js) 提供统一的 Z、幅面检查、预览和串口应答处理。每条轨迹只在浏览器中保留一份周期点列，循环不会持续追加坐标。

| 接口 | 用途 |
| --- | --- |
| `parsePath(text)` | 解析坐标文本，返回 `[[x, y], ...]`。 |
| `planPath(vertices, step, closed)` | 沿折线插值，按需连接末点与首点。 |
| `circlePath(cx, cy, radius, samples, clockwise)` | 从圆心右侧开始采样，返回含闭合终点的 `samples + 1` 个点。 |
| `loopPath(points)` | 保留已闭合的路径，为开放路径补上反向点列。 |
| `new PathRun(points, hz, transmit, update, finish, repeat)` | 调用 `next()` 开始调度。循环模式使用首尾相同的点列，跨周期只发一次衔接点。`stop(reason)` 取消后续调度。 |

### 框架统一入口

APP 中使用框架接口的源文件统一包含 `#include "framework.h"`。[framework.h](framework/framework.h) 汇总 FreeRTOS 任务接口、SysTick 转发声明、cmd、loopbuf、FAL、CRC、UTC 和 BSP。下文链接到各模块头文件，方便查阅原始声明。

新增需要向 APP 公开的框架接口时，在统一入口引入对应公共头文件。框架内部仍按需包含各自的依赖。APP 自有头文件、标准库、HAL 和 CMSIS 保持独立引用。

### 消息收发

[message.h](APP/message/message.h) 定义通道句柄 `message_handle_t` 和消息类型。收发按值复制，单条和批量接口的 `size` 均为单个元素的字节数，与协议载荷长度无关。

| 接口 | 调用约定 |
| --- | --- |
| `bool message_init(void)` | 在 UART 初始化前调用一次。逐项初始化静态环并绑定接收回调，任一项失败返回 `false`。 |
| `bool message_send(message_handle_t handle, const void *item, uint32_t size)` | 非阻塞。成功返回 `true`，环满、参数错误或消息长度越界返回 `false`。`uart_to_parser` 由驱动写入，禁止通过此接口发送。向 `command_to_uart` 提交成功后启动 TXE 中断。 |
| `bool message_receive(message_handle_t handle, void *item, uint32_t size)` | 非阻塞。成功时取出并移除一条消息，环空或参数错误时返回 `false`。 |
| `uint32_t message_receive_batch(message_handle_t handle, void *items, uint32_t size, uint32_t limit)` | 读取最多 limit 条完整消息，返回实际条数。size 为单条字节数，目标区至少容纳 limit 条。 |
| `void message_wait(message_handle_t handle, message_event_t event)` | 仅任务调用。读者用 `WAIT_DATA`，写者用 `WAIT_SPACE`，唤醒后重新尝试收发。UART 接收环只支持等待数据。 |
| `bool message_rx_lost(void)` | 仅 parser 调用。检测到 UART 接收错误或接收环溢出时清除丢失标志、丢弃残留字节并返回 `true`，解析器回到等待帧头状态。 |

扩展通道时，在 `message.h` 增加 `A_to_B` 枚举和元素类型，在 [message.c](APP/message/message.c) 增加静态数组及 `channels[]` 表项。为新通道指定唯一写者和读者。只有确认失败原因是环满或环空时才等待重试。

### 任务启动与帧处理

四个任务启动接口创建任务成功时返回 `true`，重复启动或创建失败返回 `false`。

| 头文件 | 公开接口 | 用途 |
| --- | --- | --- |
| [parser.h](APP/task/parser/parser.h) | `bool parser_start(void)` | 创建字节解析任务，完整帧通过消息通道分流。 |
| [parser.h](APP/task/parser/parser.h) | `point_t parser_decode_point(const uint8_t payload[6], bool signed_xy)` | 调用方先检查长度。以小端解码 X、Y、h，只有 X、Y 可按有符号数解释。 |
| [parser.h](APP/task/parser/parser.h) | `bool parser_pack(const cmd_msg_t *msg, tx_msg_t *tx)` | 根据 CRC 开关组装完整帧，不执行发送。空指针或载荷超过 64 字节返回 `false`。 |
| [command.h](APP/task/command/command.h) | `bool command_start(const calibration_config_t *config)` | 创建命令任务，与校正任务共享配置，更新模块管理网格指针。 |
| [calibration.h](APP/task/calibration/calibration.h) | `bool calibration_start(const calibration_config_t *config)` | 创建校正任务。校正任务只读取已验证的生效网格。 |
| [calibration.h](APP/task/calibration/calibration.h) | `bool calibration_compute(const calibration_config_t *config, const point_t *point, position_msg_t *position)` | 单点计算。失败返回 false，输出保持不变。 |
| [encoder.h](APP/task/encoder/encoder.h) | `bool encoder_start(void)` | 创建编码任务，输入为已量化的两轴位置字。 |
| [encoder.h](APP/task/encoder/encoder.h) | `void encode_center(uint32_t out[ENCODE_FRAME_WORDS])` | 将两轴中心帧写入调用方提供的 20 字数组，供 DMA 预填。 |
| [app_dma.h](APP/Core/Inc/app_dma.h) | `int app_dma_init(void)` | 配置输出引脚，预填两个半区并启动循环 DMA，成功返回 0。 |
| [app_dma.h](APP/Core/Inc/app_dma.h) | `bool app_dma_running(void)` | 首次完成半区回填后为真，停钟或异常时为假。 |
| [app_dma.h](APP/Core/Inc/app_dma.h) | `void app_dma_stop(void)` | 先停 TIM1，再等待 DMA 停止，保留两个半区的内容。 |

[编码实现](APP/task/encoder/encoder.c) 按每轴 `001 + 16 位数据 + 偶校验位` 生成 20 位帧，高位先发，最后一位 SYNC 拉低。[DMA 回调](APP/Core/Src/app_dma.c) 在半传输时补 A 区，传输完成时补 B 区。新帧不足时用最后一个位置补齐，避免循环重放轨迹。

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
| [FAL](framework/lib/fal/fal.h) | `fal_init` 初始化分区，`fal_partition_find` 按名称查找分区，`fal_partition_read`、`fal_partition_write`、`fal_partition_erase` 访问分区。布局见 [fal_cfg.h](framework/bsp/flash/fal_cfg.h)。[FlashDB](framework/lib/flashdb/flashdb.h) 使用 `fdb` 分区。 |
| [CRC](framework/lib/crc/crc.h) 与 [UTC](framework/lib/utc/utc.h) | `crc16` 提供通用校验，串口 CRC8 在 parser 内实现。`utc_opt->timestamp_to_utc` 和 `utc_opt->utc_to_timestamp` 转换时间。 |

## 串口联调

USART1 使用 115200 8N1，关闭 printf 输出。上下行均为 `55 CMD LEN PAYLOAD [CRC8] AA`，CMD 和 LEN 各占 1 字节，LEN 为 0～64。默认省略 CRC 字节。在 [parser.h](APP/task/parser/parser.h) 将 `PARSER_CRC_ENABLE` 改为 1 即启用 CRC-8/ATM，覆盖 CMD、LEN 和载荷，多项式 0x07，初值 0，不反射，末异或 0。

上位机建议每发一帧等待同 CMD 应答后再发下一帧。命令任务同步调用 [命令表](APP/task/command/command.c) 中的 `command_table[cmd]`，回调写入 reply 并返回有效字节数，返回 0 仍发送空载荷帧。应答入发送环后才处理下一条命令。格式错误或断流的帧丢弃，无应答。接收环溢出会清除残留字节并重新找帧头。

| 命令 | 下行示例（CRC 关） | 上行示例 | 含义 |
| --- | --- | --- | --- |
| 0x00 | `55 00 02 55 AA AA` | `55 00 02 55 AA AA` | 联调回显，允许任意二进制载荷 |
| 0x01 | `55 01 00 AA` | `55 01 12 01 02 00 00 00 00 00 00 00 00 00 01 02 10 11 12 F0 F1 AA` | 查询设备和已注册命令，示例为无校正表且输出已就绪 |
| 0x02 | `55 02 06 00 00 00 00 10 27 AA` | `55 02 04 00 80 00 80 AA` | 与 F1 同格式，仅试算，返回小端 uint16 WX、WY |
| 0x10 | 见[更新协议](#校正表在线更新) | 13 字节载荷 | 开始、续传或批量写入校正节点 |
| 0x11 | `55 11 00 AA` | 34 字节载荷 | 读取全局参数和来源 |
| 0x12 | 见[参数协议](#全局参数表) | 成功返回同 0x11 的参数 | 写入参数，持久化成功后生效 |
| 0xF1 | `55 F1 06 20 D1 00 00 40 1F AA` | `55 F1 00 AA` | 小端 int16 X、Y 和 uint16 h，示例为 (−240, 0, 800) mm，仅确认接收 |
| 0xF0 | `55 F0 06 01 00 02 00 03 00 AA` | `55 F0 00 AA` | 小端 uint16 的 x、y、h 已写入校正环，仅确认接收 |
| 0xF0 | `55 F0 00 AA` | `55 F0 01 02 AA` | 点载荷长度错误，环满则错误字节为 03 |
| 未注册 | `55 03 00 AA` | `55 03 01 01 AA` | 暂不支持该命令，未执行业务操作 |

设备信息应答依次为 1 字节版本、1 字节标志、两个小端 float32 场中心坐标（mm）和逐字节命令码。标志 bit0 表示已配置表，bit1 表示查询时 XY2 输出就绪。未就绪时 F0、F1 返回错误码 `0x05`，点不入环。

错误字节按命令解释。`0x01` 为未支持的命令，`0x02` 为载荷长度错误，`0x03` 为缓冲区已满，`0x04` 为试算点无效。回显载荷允许包含这些值。parser 只检查点载荷长度并按小端解码。校正任务丢弃无效点时不会追加串口应答。

## 全局参数表

在「命令调试」选择 `0x11 读取参数表` 或 `0x12 写入参数表`。连接新版设备后自动读取，旧设备仍按原有命令列表工作。写入前请停机、禁光，确认新场中心和工作幅面符合标定结果。写入不会发送运动点，后续试算和运动点都会采用新参数。

[pram.h](APP/pram/pram.h) 提供只读指针 `g_pram`。按《点灼振镜原理说明书 V1.2》第 3.1、5.3、5.5 节和附录 A，场中心独立于网格，每个目标点携带自己的 Z。调整中心后仍须核实工作区域落在已标定范围内。固件不额外引入旋转或缩放补偿。

| 字段 | 出厂值 | 用途 |
| --- | --- | --- |
| `center_x_mm`、`center_y_mm` | 0、0 | 可写，坐标平移。各轴接受 −655.36 至 1310.70 mm，实际位置请求仍须满足所选 F0/F1 格式 |
| `work_half_mm` | 0 | 可写，参考面工作正方形半边长，范围 [0,400) mm。0 表示未指定，仍检查网格和角度边界 |
| `z_ref_mm`、`angle_max_deg` | 1000 mm、22° | 只读，归一化参考和驱动量化范围 |
| `grid_step_mm`、`delta_lsb_mm` | 10 mm、0.001 mm | 只读，81 × 81 网格间距及补偿量单位 |

填写工作半幅 200 mm 时，Z = 500 mm 对应场中心两侧各 100 mm。固件在查表前检查此范围，校正后仍按光学半角检查超限。只读参数与现有硬件和表格式绑定，改变光路或参考距离需重新标定。

[pram_init()](APP/pram/pram.c) 在启动时选择 `pram1.A`、`pram1.B` 中最新且校验有效的记录。无有效记录使用默认值。挂载失败会返回 false，保留默认值供诊断，拒绝写入。只有三个可写参数需要固化，固定规格由固件提供。网格继续使用 `cal1.*` 键。运行期间由命令任务串行写库，运动通道空闲且 DMA 半区同步后才允许更改。写入另一份记录并回读校验成功后更新 RAM，重复写入已保存值不擦写 Flash。

**命令协议** 采用工程原有同步帧。以下是本工程约定的载荷格式，多字节数据为小端。CRC32 与校正表协议相同，覆盖本载荷末尾 CRC32 之前的全部字节，独立于可选外帧 CRC8。

- `pram_read_cmd` 对应 `0x11`，下行无载荷。
- `pram_write_cmd` 对应 `0x12`，下行 17 字节，依次为版本 u8（1）、场中心 X、场中心 Y、工作半幅三个 float32、CRC32。上位机写入等待时间为 15 秒。
- 成功应答均为 34 字节。依次为版本 u8、来源 u8、上表顺序的七个 float32、CRC32。来源 0 为默认值，1 为已保存，2 为存储不可用。
- 错误应答为单字节。2 表示长度错误，6 表示 CRC 错误，7 表示版本、数值或范围无效，8 表示运动通道忙，9 表示存储失败。写入应答丢失时先读回确认。

外帧 CRC8 关闭时，以下示例将中心设为 (12.5, −6) mm，工作半幅设为 200 mm。该示例会更改持久参数。

```text
55 12 11 01 00 00 48 41 00 00 C0 C0 00 00 48 43 5F EC EE B9 AA
```

## 静态校正

按《点灼振镜原理说明书 V1.2》第 3、5 节计算。输入为 `point_t`，输出为 `position_msg_t`。

1. 将 x、y 乘 0.02，h 乘 0.1，得到毫米坐标和靶面距离 z。减去场中心后计算 `u=(x-cx)/z`、`v=(y-cy)/z`。z 为零时丢弃。
2. 校正和位置字试算通过 `calibration.params` 读取同一份 `g_pram`，默认中心为 (0, 0) mm，`grid=NULL` 时使用理想 TAN 映射。F1 支持每轴 −655.36 至 655.34 mm，F0 支持 0 至 1310.70 mm。
3. 校正模块使用 `calibration_delta_t grid[81][81]`，由存储模块加载并切换。行对应 v，列对应 u，两轴均从 −0.40 到 +0.40，步距 0.01，对应 1000 mm 参考面上的 10 mm。节点保存离线反演的有符号 δu、δv，每单位为 1e-6。表外丢弃，表内双线性插值后分别减去补偿量。拟合与反演由离线工具完成，工作幅面由上位机按实测结果确定。
4. 两轴分别取 `θ=atanf(u′)`、`θ=atanf(v′)`。任一轴超过 ±22° 时丢弃整点。通过后按 `32768 + round(θ × 32767 / θmax)` 量化，角度统一使用弧度。

附录 B 的输入为 `{12000, 0, 8000}`，中心为零，补偿节点为 `{1200, 0}`。按正文式 (4)，`atan(0.2988) ≈ 0.290356`，输出为 `{57546, 32768}`。附录所列 57563 与公式不一致。

## 校正表在线更新

在停机、禁光状态下操作。选择上位机侧栏的「校正表更新」，导入一张完整表，核对补偿幅值图、节点数和 CRC32，点击「开始 / 续传」。传输中可暂停。断线或断电后重新连接，选取同一内容的文件再次开始。最后一包应答成功即生效，后续试算和点动共用新表。可用 `0x02` 试算已知点复核。CRC 只校验内容完整性，安装方向和校正精度仍需验证。

### 文件约定

- CSV / TXT 每行两个整数 `du,dv`，首行可写列名。从左下角开始，第 0 行为 v = −0.40，行内 u 从 −0.40 增至 +0.40，再沿 +Y 换行。带 `row,col,du,dv` 表头时按 0～80 的行列号定位，允许乱序，禁止缺失和重复。页面可下载带行列号的空模板。
- BIN 为 6,561 组小端 `int16 du, int16 dv`，无头，共 26,244 字节。文本导入后也按这个顺序编码。补偿量以 10⁻⁶ 为单位，范围 −32768～32767。输入是反演后的补偿量，不能直接传实测毫米坐标。
- 本命令只更新网格，保持场中心和几何参数不变。文件 ID 是上述二进制数据的 CRC-32/ISO-HDLC，等价于 `fdb_calc_crc32(0, data, size)`。同一张表可跨格式续传。

### 0x10 载荷

沿用串口外帧，整数均为小端。每帧等待同 CMD 应答。下表末尾的 CRC32 覆盖该行载荷中在它之前的所有字节，始终启用，与外帧可选 CRC8 独立。

| 方向 | 长度 | 字段顺序 |
| --- | ---: | --- |
| 开始或续传 | 8 | 文件 ID u32、CRC32 u32 |
| 数据 | 62，末包 46 | 文件 ID u32、首节点下标 u16、13 组 du/dv（末包 9 组）、CRC32 u32 |
| 应答 | 13 | 状态 u8、文件 ID u32、下一下标 next u16、已固化节点数 saved u16、CRC32 u32 |

`0` 成功，`1` 长度错误，`2` 包校验错误，`3` 未协商、文件不符或乱序，`4` 存储失败，`5` 整表校验失败，`6` 运动通道忙。仅成功应答的进度有效。新文件从 0 开始，续传从 saved 开始，已生效的相同文件直接返回 6561。正常传输始终从 next 继续，共 505 个数据包。出错或应答丢失时重新发开始包。更新等待应答的超时为 15 秒。

### 固化与切换

[calibration_update.c](APP/task/calibration/calibration_table/calibration_update.c) 是命令表回调。[calibration_table.h](APP/task/calibration/calibration_table/calibration_table.h) 提供 `calibration_table_init` 启动加载、`calibration_table_read` 生效表单点读取、`calibration_table_begin` 续传协商、`calibration_table_write` 批量写入。初始化后仅命令任务写库。

- `fdb` 位于 0x08040000～0x0807FFFF。链接脚本为固件保留前 256 KiB。FlashDB 按 S6、S7 各 128 KiB 建库，空白分区首次启动会初始化。无法识别的非空分区拒绝挂载，更新返回存储错误。没有有效表时使用理想 TAN 映射。烧录时全片擦除会同时清除表和进度。
- A/B 是同一 KVDB 内的逻辑槽，底层扇区由 FlashDB 回收。每 16 帧（208 节点）写入一个块，回读通过后保存版本、文件 ID、已保存数量和前缀 CRC32。掉电可能需要重发未固化的部分。更换文件会复用待更新槽，只保留一张表的续传进度。
- 双表在 CCM RAM 占 52,488 字节，不由 DMA 访问。末块提交前回读完整表并检查整表 CRC32，通过后更新清单、切换指针。启动时选取最新且完整的有效版本。命令回调暂停任务调度，确认运动通道排空、DMA 两半区已同步后才处理该包。片内 Flash 擦写可能延迟中断，更新期间不要混发运动命令。

## 构建

使用 GNU Make 和 Arm GNU 工具链编译。安装 STM32CubeCLT 并将 `make` 和 `arm-none-eabi-gcc` 加入 `PATH` 后，在项目根目录运行以下命令。需要全量重编译时使用 `make -B -j4 all`。

```sh
make -j4 all
```

编译中间文件按源码路径写入 `build/obj/`。链接和格式转换生成 `build/zhenjing3.elf`、`build/zhenjing3.hex`、`build/zhenjing3.bin`，链接映射为 `build/zhenjing3.map`。

Makefile 自动收集 `APP` 下两级模块和 `APP/task/*/*/` 子模块、BSP、基础库和组件目录中的源码，另行指定 `APP/Core`、HAL、FreeRTOS 的 GCC ARM_CM4F 移植和 heap_4。修改 `host/` 后刷新浏览器即可。修改固件后需重新编译并烧录，构建命令本身不会写入控制卡。

## 测试与验证

### 离线测试

从项目根目录执行。先构建固件以创建 `build/`，或在 PowerShell 中运行 `New-Item -ItemType Directory -Force build`。以下 C 测试使用本机 GCC，JavaScript 测试使用 Node.js。两者均无需连接设备。

```powershell
gcc -std=c11 -O2 -Itests/host -IAPP/pram -IAPP/message -IAPP/task/calibration tests/calibration_test.c APP/task/calibration/calibration.c -lm -o build/calibration_test.exe
.\build\calibration_test.exe
gcc -std=c11 -O2 -Wno-pointer-to-int-cast -DTEST_FLASHDB -Itests/host -IAPP/pram -IAPP/Core/Inc -IAPP/message -IAPP/task/calibration -IAPP/task/calibration/calibration_table -Iframework/lib/flashdb -Iframework/lib/fal -Iframework/bsp/flash tests/calibration_table_test.c APP/pram/*.c APP/task/calibration/calibration_table/*.c framework/lib/flashdb/*.c framework/lib/fal/*.c -o build/calibration_table_test.exe
.\build\calibration_table_test.exe
gcc -std=c11 -O2 -Itests/host -IAPP/pram -IAPP/Core/Inc -IAPP/message -IAPP/task/calibration -IAPP/task/parser -IAPP/task/command tests/command_test.c APP/task/command/command.c APP/task/parser/parser.c APP/task/calibration/calibration.c framework/component/cmd/cmd.c -lm -o build/command_test.exe
.\build\command_test.exe
gcc -std=c11 -O2 -Itests/host/xy2 -Itests/host -IAPP/Core/Inc -IAPP/message -IAPP/task/encoder -Iframework/bsp/dma tests/xy2_test.c APP/Core/Src/app_dma.c APP/task/encoder/encoder.c framework/bsp/dma/drv_dma.c -o build/xy2_test.exe
.\build\xy2_test.exe
.\build\xy2_test.exe error
gcc -std=c11 -O2 -Itests/host/xy2 -Itests/host -IAPP/Core/Inc -IAPP/message -Iframework/bsp/dma -Iframework/lib/loopbuf tests/message_batch_test.c framework/lib/loopbuf/loopbuf.c -o build/message_batch_test.exe
.\build\message_batch_test.exe
node tests/host_protocol.cjs
node tests/trajectory.cjs
```

### 浏览器模拟串口

安装 Chrome 并确保 Node.js 可以加载 `playwright` 后，运行 [trajectory_ui.cjs](tests/trajectory_ui.cjs)。脚本通过内存串口检查 CSV 导入、坐标校验、圆形选点、连续跨圈、队列已满、停止及页面切换。截图输出至 `build/trajectory.png` 和 `build/circle.png`，需提前创建 `build/`。[calibration_ui.cjs](tests/calibration_ui.cjs) 依赖上一步生成的 `build/calibration_table_test.exe`，用内存串口连接真实 C 回调与模拟片内 Flash，验证参数读写、工作半幅校验、暂停、重启和跨格式续传。

```sh
node tests/trajectory_ui.cjs
node tests/calibration_ui.cjs
```

### 实机串口

使用默认关闭 CRC 的固件和装有 `pyserial` 的 Python。先在上位机断开串口，按设备实际端口替换 COM5。默认测试检查回显、分片、异常帧恢复和命令应答，不发送有效运动点。

```powershell
python tests/uart_loopback.py COM5
```

**验证范围**　中心点测试可以检查收发与输出状态，但 X、Y 位置字相同，无法据此判断两轴映射。轴交换已通过离线单轴编码测试。圆形和循环下发已通过模拟串口测试，实际偏转方向、轨迹精度和连续运动负载下的时序仍需上板验证。
