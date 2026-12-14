# 工程改动记录

## 2026-12-14 · 消息通道与编码任务重构（未发布）

对比基线为 Git 提交 `bf4a81c`。当前目录、通道容量和启动顺序见 [README](README.md)。

### 模块变更

| 类型 | 文件 | 职责变化 |
| --- | --- | --- |
| 新增 | [message.h](APP/message/message.h) · [message.c](APP/message/message.c) | 替代原来的 `framework/component/pipeline/`。用 `message_handle_t` 选择通道，`channels[]` 统一登记静态存储、元素大小和初始化回调。 |
| 迁移并扩展 | [encoder.h](APP/task/encoder.h) · [encoder.c](APP/task/encoder.c) | 将 `framework/component/encode/` 的 XY2-100 算法移入应用层，新增 FreeRTOS 编码任务和三状态处理流程。 |
| 扩展 | [loopbuf_static.h](framework/lib/loopbuf/loopbuf_static.h) · [loopbuf.h](framework/lib/loopbuf/loopbuf.h) · [loopbuf.c](framework/lib/loopbuf/loopbuf.c) | 增加静态存储和整条消息读写，保留动态创建与字节流接口。每个环只支持一个生产者和一个消费者。 |
| 扩展 | [drv_uart.h](framework/bsp/uart/drv_uart.h) · [drv_uart.c](framework/bsp/uart/drv_uart.c) · [drvp_uart.c](framework/bsp/uart/drvp_uart.c) | 允许应用提供接收环，保留初始化前注册的接收回调。 |
| 接入 | [main.c](APP/Core/Src/main.c) · [app_dma.c](APP/Core/Src/app_dma.c) | 启动时初始化通道、创建编码任务。DMA 回调从帧通道取数据，缺帧时复制另一半区的内容。 |

### 新增应用接口

#### 消息收发 · `#include "message.h"`

| 函数签名 | 调用约定 |
| --- | --- |
| `bool message_init(void)` | 上电调用一次，早于 UART 初始化和任务调度。任一通道初始化或串口绑定失败时返回 `false`。 |
| `bool message_send(message_handle_t handle, const void *item, uint32_t size)` | 非阻塞复制一个元素。写满、参数无效、命令载荷超过 64 字节或尝试写入 `uart_to_parser` 时返回 `false`。 |
| `bool message_receive(message_handle_t handle, void *item, uint32_t size)` | 非阻塞取出最早写入的一个元素。读空或参数无效时返回 `false`。 |
| `void message_wait(message_handle_t handle, message_event_t event)` | 仅任务调用。读者用 `WAIT_DATA` 等待数据，写者用 `WAIT_SPACE` 等待空间。返回后重新收发。对 `uart_to_parser` 直接返回。 |

传入的 `size` 必须等于通道的单个元素大小。收发失败不会移动读写索引。确认参数有效后再对空环或满环进行等待，参数错误不会通过等待自行恢复。等待使用 FreeRTOS 任务通知，调用任务需为此保留默认通知槽。

UART 中断由 BSP 直接写入接收环。解析任务通过 `message_receive(uart_to_parser, &byte, sizeof(byte))` 读取，避免同时用 `uart->read()` 消费同一个环。DMA 中断只做非阻塞接收。

#### 编码任务 · `#include "encoder.h"`

| 函数签名 | 调用约定 |
| --- | --- |
| `bool encoder_start(void)` | 新增。创建优先级为 2、栈深度为 256 个栈单元的任务。重复启动或创建失败返回 `false`。 |
| `void encode_center(uint32_t out[ENCODE_FRAME_WORDS])` | 保留并迁移。生成 X、Y 均为 `0x8000` 的中心帧，供 DMA 启动时预填。 |

编码任务在 `WAIT_POSITION` 取一对位置字，在 `ENCODE_FRAME` 编码一次，在 `SEND_FRAME` 尝试提交。输出满时保留当前帧，等待空间后重试发送。提交成功后才取下一对位置字。

### 新增底层接口

| 声明位置 | 函数签名 | 用途 |
| --- | --- | --- |
| `loopbuf_static.h` | `bool loopbuf_init_static(loopbuf_t *lb, void *storage, uint32_t capacity)` | 绑定调用方持有的存储，容量单位为字节。静态实例不能传给 `loopbuf_free()`。 |
| `loopbuf_static.h` | `bool loopbuf_push(loopbuf_t *lb, const void *item, uint32_t bytes)` | 空间足够才写入全部字节。 |
| `loopbuf_static.h` | `bool loopbuf_pop(loopbuf_t *lb, void *item, uint32_t bytes)` | 数据足够才取出全部字节。 |
| `loopbuf.h` | `void loopbuf_discard(loopbuf_t *lb)` | 消费者丢弃当前已发布的数据。双方均停止后才可调用原有的 `loopbuf_reset()`。 |
| `drv_uart.h` | `int (*bind_rx)(int index, loopbuf_t *buffer)` | 通过 `uart->bind_rx()` 在串口初始化前绑定接收环。成功返回 `UART_OK`，无效参数或重复绑定返回 `UART_ERR_INVALID`。 |

### 旧接口迁移

| 原调用或类型 | 当前用法 |
| --- | --- |
| `pipeline_init()` | 改为 `message_init()`，检查返回值。 |
| `pipeline_rx_push/pop` | 由 BSP 写入 `uart_to_parser`，解析任务每次读取一个 `uint8_t`。 |
| `pipeline_cmd_push/pop` | 在 `parser_to_command` 收发 `cmd_msg_t`。即使载荷较短也传 `sizeof(cmd_msg_t)`。 |
| `pipeline_point_push/pop` | 在 `parser_to_calibration` 收发 `point_t`。点数据由解析任务直接分流到校正任务。 |
| `pipeline_angle_push/pop`、`angle_t` | 上游先把弧度值量化为两个 `uint16_t` 位置字，再通过 `calibration_to_encoder` 发送 `position_msg_t`。不能直接复制原来的两个 `float`。 |
| `pipeline_frame_publish/take` | 在 `encoder_to_dma` 按 FIFO 顺序收发 `frame_msg_t`。原来只保留最新帧，现在可缓存 32 帧，读取时复制到调用方缓冲区。 |
| `pipeline_*_count()` | 当前无对应的应用层计数接口。直接检查收发结果。 |
| `encode_frame()`、`PIPELINE_FRAME_WORDS` | 编码函数改为任务内部函数。帧长度使用 `message.h` 的 `ENCODE_FRAME_WORDS`，每帧 20 个 `uint32_t`。 |

### 接入示例

下面的代码供后续校正任务提交已量化的位置。示例使用固定句柄和匹配的消息类型，发送失败时等待空位，保留当前点。

```c
#include "message.h"

void submit_position(uint16_t wx, uint16_t wy)
{
    position_msg_t pos = { .wx = wx, .wy = wy };
    while (!message_send(calibration_to_encoder, &pos, sizeof(pos))) {
        message_wait(calibration_to_encoder, WAIT_SPACE);
    }
}
```

该示例需要下游持续消费，不能在中断中调用。当前解析、命令、校正任务及 TIM1 触发尚未接入，持续发送可能因帧环和位置环先后写满而一直等待。
