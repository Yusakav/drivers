# Modbus RTU 从站驱动

平台无关的 Modbus RTU 从站协议栈：**非阻塞**、**位域编码**、**弱函数扩展**（无函数指针）、静态分配、按功能码裁剪。

- 目录：`drivers/MODBUS/`
- 对应 Include 路径：`${project}/drivers/MODBUS`（CH582M 各 app 与 ch32x035 工程的 `.wvproj` 已预置）
- 许可证：与仓库其余驱动一致（随工程分发）

## 1. 设计要点

| 要点 | 做法 |
|------|------|
| 非阻塞 | `modbus_rtu_poll()` 从不等待发送完成；发送交给 port 异步承接，下一次 poll 只查询完成状态 |
| 位域 | 运行时状态/事件/诊断/资源表征/地址过滤全部用位域结构，一次清零、一次判空 |
| 无函数指针 | 无 ops 表、无回调类型；平台与应用扩展点一律是**弱函数** |
| 省空间 | 请求与响应复用同一个 ADU 缓冲（响应永不长于请求）；发送只需 1 槽；功能码可裁剪 |
| 可移植 | 核心不引用任何 MCU 头文件；移植只实现 3~5 个弱函数 |

### 非阻塞收发模型

```
主机帧 ──port_rx()──► 单帧缓冲 ──判帧+校验──► 组响应（就地覆盖） ──port_tx()入队──► port 异步发送
                                                                        │
                                        poll 阶段一：port_tx_done() + 保守时间窗 ──┘
```

- `port_tx()` 只入队/启动 DMA 后立即返回，**禁止在内部等发完**。
- 完成判定 = `port_tx_done()` 为真 **且** `drain_us = 帧长 × 11 × 1e6 / baud` 的时间窗已过。两者取较晚者：
  即使 port 用阻塞发送实现（`tx_done` 恒返回 1），协议也只是保守延迟，**语义仍然正确**。
- 发送期间到达的字节由驱动以 `capacity = 0` 调 `port_rx()` 丢弃，避免发送完成后被当成新请求重复响应。
- 半双工时 RS-485 方向脚由 port 自理：`port_tx()` 内拉高，`port_tx_done()` 报告完成后释放。

### 位域布局（节选）

```c
union modbus_rtu_head_t        /* 8 字节请求前缀：字节视图 + 宏解码（不用跨字节位域） */
struct modbus_rtu_unit_wire_t  /* unit_id:5 | unit_mask:1 | unit_full:10 */
struct modbus_rtu_state_bitmap_t   /* busy|tx_active|tx_pending|tx_dropped|crc_error|...|last_exception:4 */
struct modbus_rtu_event_bitmap_t   /* frame_ok|crc_error|rx_dropped|tx_dropped|broadcast|... */
struct modbus_rtu_lines_t          /* frame_buf:9|head_bytes:2|tail_bytes:2|pdu_max:11|drain_us:20|... */
```

> **注意**：线路参数一律用**字节显式移位**（`MODBUS_RTU_HEAD_*` 宏）解码。C 的位域跨字节分配由实现定义，
> 把 `uint16_t` 叠到线路字节上会在小端宿主机得到错误参数——这是实测踩过的坑，见第 6 节。

## 2. 支持的协议内容

| 功能码 | 说明 | 裁剪宏（默认） |
|--------|------|----------------|
| 0x01 / 0x02 | 读线圈 / 读离散输入（≤ 2000 位） | 恒启用 |
| 0x03 / 0x04 | 读保持 / 输入寄存器（≤ 125 个） | 恒启用 |
| 0x05 / 0x06 | 写单个线圈 / 寄存器 | 恒启用 |
| 0x0F / 0x10 | 写多个线圈（≤ 1968）/ 多个寄存器（≤ 123） | 恒启用 |
| 0x07 / 0x08 / 0x11 | 读异常状态 / 诊断（含计数器）/ 报告服务器 ID | `MODBUS_RTU_CFG_DIAG_ENABLE` = 1 |
| 0x16 | 掩码写寄存器 | `MODBUS_RTU_CFG_MASK_WRITE_ENABLE` = 1 |
| 其他 | 默认回 `0x01`；可转交 `modbus_rtu_user_custom()` | `MODBUS_RTU_CFG_CUSTOM_FC` = 0 |

规范行为均已实现：广播帧只执行不响应、地址不匹配静默丢弃、CRC 错静默丢弃、固定长度请求长度不符静默丢弃、
异常响应格式（功能码 \| 0x80）、写多个线圈末字节按数量掩码、读位响应末字节高位清零、0x16 响应回显请求。

**不做**：Modbus ASCII、RTU over TCP、主站角色、0x14/0x15、0x2B/0x0E。

## 3. 快速上手（两步）

```c
/* ① 静态分配从站上下文（不用动态内存） */
static modbus_rtu_slave_t g_slave;

static void my_app_init(void)
{
    modbus_rtu_config_t cfg = {
        .unit_addr = 0x11U,
        .baud = 115200UL,
        .listen_mode = MODBUS_RTU_LISTEN_OWN,
        .broadcast_enable = 1U,
        .diag_enable = 1U,
        .report_server_id = 0x42U,
    };
    (void)modbus_rtu_init(&g_slave, &cfg);
}

/* ② 主循环：poll 间隔必须 ≤ T3.5（默认 1750µs），通常每轮都调 */
static void my_app_loop(void)
{
    (void)modbus_rtu_poll(&g_slave, modbus_rtu_port_now_us());
}
```

再来两个弱函数强符号即可跑起来（寄存器区实现）：

```c
uint8_t modbus_rtu_user_read_registers(uint16_t start, uint16_t quantity, uint16_t *out_regs)
{
    for (uint16_t i = 0; i < quantity; ++i) {
        if ((start + i) >= REG_COUNT) return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
        out_regs[i] = g_regs[start + i];
    }
    return MODBUS_RTU_EXC_OK;   /* 0 = 受理；正数 = 要回复的异常码 */
}

uint8_t modbus_rtu_user_write_registers(uint16_t start, uint16_t quantity, const uint16_t *in_regs)
{
    for (uint16_t i = 0; i < quantity; ++i) {
        if ((start + i) >= REG_COUNT) return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
        g_regs[start + i] = in_regs[i];   /* 一次调用即整批，保证原子性 */
    }
    return MODBUS_RTU_EXC_OK;
}
```

线圈类用 `modbus_rtu_user_read_coils` / `modbus_rtu_user_write_coils`（按 Modbus 位打包：`out_bits[i/8]` 的 `bit (i%8)` 对应地址 `start+i`）。

## 4. 移植清单（平台侧 5 个弱函数）

| 弱函数 | 必需 | 要求 |
|--------|------|------|
| `modbus_rtu_port_now_us()` | ✅ | 单调递增微秒时基，允许回绕 |
| `modbus_rtu_port_rx(dst, cap)` | ✅ | 取走已收字节；**`cap == 0` 表示取走并丢弃全部可用字节** |
| `modbus_rtu_port_tx(adu, len)` | ✅ | 只入队/启动 DMA 后立即返回；1 = 受理，0 = 拒绝 |
| `modbus_rtu_port_tx_done()` | ○ | 1 = 上帧已全部移出；默认实现返回 1 |
| `modbus_rtu_port_tx_overflow()` | ○ | **由 port 在自身发送缓冲溢出时调用**（驱动只提供空实现），可用于置位诊断 |

**RX 环形缓冲要求**：容量 ≥ `MODBUS_RTU_CFG_RX_BUF_MIN`（默认 276 字节 = ADU 容量 260 + 16）；
`poll()` 间隔 ≤ `MODBUS_RTU_CFG_T35_IDLE_US`，否则多帧会被读成一批导致 CRC 失败。

### CH582M 参考配方

CH582M 的板级 UART 层（`board/peripherals/uart.c`）已提供环形缓冲与接收，移植时：

1. 配置 `config/peripherals_config.h`：使能 UART1（已默认使能，115200、8N1、RX 缓冲 256，满足要求）。
2. 强符号实现：

```c
uint32_t modbus_rtu_port_now_us(void)      { return RTC_TO_US(R32_RTC_CNT); }        /* system.h */
uint16_t modbus_rtu_port_rx(uint8_t *dst, uint16_t cap) { return uart_read(UART_CHANNEL_1, dst, cap); }
uint8_t  modbus_rtu_port_tx(const uint8_t *adu, uint16_t len) { /* 见下方注意事项 */ }
```

3. **重要**：`uart_write()` → `UART1_SendString()` 会在 `R8_UART1_TFC` 上自旋（`CH58x_uart1.c:116`），
   那是**阻塞发送**。若要严格非阻塞，需自建 TX 环形缓冲，用 THR-empty 中断驱动发送：
   使能 `R8_UART1_IER |= RB_IER_THR_EMPTY`（`CH583SFR.h:900`，标志 `UART_II_THR_EMPTY` = `0x02`），
   并在 `UART1_IRQHandler`（`board/peripherals/uart.c:555`，目前只处理接收）中补上发送分支。
   若接受"发送期间阻塞主循环"，可直接调 `uart_write()` 并让 `tx_done()` 保持默认返回 1。

### 其他平台

- **CH32X035**：USART2（USART1 已被 `board/debug.c` 占用做控制台）。可仿照 `drivers/USB_PD/platform/ch32x035/` 的
  组织方式新增 `platform/ch32x035/` 目录，用寄存器 + 中断收发。
- **STM32 / 通用**：任一 UART + 定时器（微秒时基）+ 环形缓冲即可。

## 5. 构建与测试

```sh
cmake -S drivers/MODBUS -B build-modbus -G Ninja
cmake --build build-modbus
ctest --test-dir build-modbus --output-on-failure
```

测试覆盖：位域编解码与上界、CRC 标准向量与查表一致性、帧边界（静默判帧/长度/CRC/地址过滤/广播/溢帧重同步）、
非阻塞状态机（port 卡住/拒绝/窗口未满/发送期丢弃回显）、各功能码正常与异常路径，共 219 条断言。

**宿主机测试的特殊处理**：MinGW-w64 的 GNU ld 无法跨目标文件解析弱定义，因此测试以
`-DMODBUS_RTU_CONFIG_NO_WEAK` 编译被测源码，由 `tests/test_port_double.c` 提供全部强符号。该宏在嵌入式构建中不定义。

ARM 交叉编译自检（`-Werror -Wconversion`，含弱符号构建）：

```sh
arm-none-eabi-gcc -c -mcpu=cortex-m0 -mthumb -std=c99 -Wall -Wextra -Werror \
    -Wpedantic -Wconversion -Wshadow -I drivers/MODBUS drivers/MODBUS/modbus_rtu.c
```

## 6. 资源占用（实测）

ARM Cortex-M0 / `arm-none-eabi-gcc 14.3 -Os` 实测（`arm-none-eabi-size -A`）：

| 项 | 大小 | 说明 |
|----|------|------|
| `modbus_rtu_slave_t` | 320 字节 RAM | 主体是 `frame[260]`（由 `MODBUS_RTU_CFG_ADU_CAPACITY` 决定） |
| `modbus_rtu.c` 代码 | 2144 B text + 112 B rodata | 全部功能码 |
| `modbus_rtu_crc.c` | 44 B text + 512 B rodata | 查表版；置 `MODBUS_RTU_CONFIG_CRC_USE_TABLE=0` 可退化为逐位、省下表 |
| 栈峰值 | ≈ 260 字节 | 读寄存器 `scratch[125]` 最大；写寄存器 `words[123]` 为 246 B |
| 合计 ROM | ≈ 2.8 KB（+ 512 B CRC 表） | 关闭诊断/掩码/查表可继续下降 |

**就地组帧**：响应写入请求所在缓冲。依据是 Modbus 响应永不长于请求（读响应 5+qty ≥ 请求 8；
写响应恒 8 ≤ 请求 ≥ 9）。故无需第二份等长缓冲。

## 7. 已知失效模式与坑

| 现象 | 原因 | 处理 |
|------|------|------|
| 永远不响应 | `port_now_us` 恒为 0（未覆盖弱函数）→ 静默间隔永不满足 | 实现 `port_now_us()` |
| 长帧被拆成两帧 | `poll()` 间隔 > T3.5；波特率 < 19200 时仍用默认 1750µs | 提高 poll 频率；按 `3.5 × 11 / baud` 上调 `MODBUS_RTU_CFG_T35_IDLE_US`（1200bps ≈ 32.1ms） |
| 重复响应 | `port_rx` 在 `capacity == 0` 时未丢弃字节 | 按第 4 节契约实现丢弃语义 |
| 一帧后永久不响应 | `port_tx_done()` 恒返回 0 且未实现完成路径 | 用 `modbus_rtu_state()` 观察 `tx_active` 自检 |
| 寄存器数据字节错位 | 曾把位域叠到线路字节上解码 | 只用 `MODBUS_RTU_HEAD_*` 宏（字节显式移位） |
| 应用一次收到多寄存器写 | 驱动已保证原子：0x10 先整批解码再一次调用 | 无需自行处理 |

## 8. 文件说明

| 文件 | 职责 |
|------|------|
| `modbus_rtu_config.h` | 编译期容量/时序/裁剪宏（`#ifndef` 可被 `-D` 覆盖） |
| `modbus_rtu_def.h` | 返回码、异常码、功能码、线路视图与位域类型 |
| `modbus_rtu_port.h` | 平台弱函数契约（非阻塞 + `capacity == 0` 语义） |
| `modbus_rtu_user.h` | 应用弱函数契约（线圈/寄存器读写、事件、自定义功能码） |
| `modbus_rtu.h` | 公共 API：`init` / `poll` / `busy` / `state` / `counters` |
| `modbus_rtu_crc.c/.h` | CRC-16/Modbus（默认 256 项查表，可退化为逐位） |
| `modbus_rtu.c` | 协议栈：收帧状态机、校验、功能码分派、就地组帧、非阻塞发送 |
| `.trae/documents/modbus_rtu_design.md` | 中文设计文档：状态机、时序、边界与测试矩阵 |
