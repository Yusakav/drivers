# Modbus RTU 从站驱动设计文档

> 对应代码：`drivers/MODBUS/`，实现 `modbus_rtu.c` + `modbus_rtu_crc.c`，共 2 个 .c 文件。
> 本文面向维护者：记录状态机、时序、位域布局、边界决策与测试矩阵。

## 1. 目标与非目标

### 目标

1. **通用**：不绑定任何 MCU/RTOS，核心不含平台头文件；移植只需弱函数。
2. **非阻塞**：任何 API 都不等待发送完成；发送由 port 异步承接。
3. **省空间**：位域打包 + 单缓冲就地组帧 + 单槽待发 + 功能码裁剪。
4. **无函数指针**：扩展点全部为弱函数（`__attribute__((weak))`），应用覆盖同名强符号。

### 非目标

Modbus ASCII、RTU over TCP、主站角色、0x14/0x15（文件记录）、0x2B/0x0E（设备标识）、动态内存、
多从站实例共享缓冲（每个实例独占一份上下文）。

## 2. 分层与数据流

```
应用代码
  ├─ modbus_rtu_poll()          ← 主循环周期调用（间隔 ≤ T3.5）
  └─ 强符号实现 user_* 弱函数    ← 寄存器/线圈读写、事件、自定义功能码

modbus_rtu.c（协议栈）
  ├─ 判帧 / 地址过滤 / CRC 校验 / 功能码分派 / 就地组帧
  └─ 调用 port_* 与 user_* 弱函数

modbus_rtu_port.h（平台层，弱函数）
  ├─ now_us / rx / tx（必需）
  └─ tx_done / tx_overflow（可选）

modbus_rtu_crc.c（校验层）
```

## 3. 非阻塞发送状态机

`modbus_rtu_poll()` 分四个阶段，**每个阶段都只做有限步、不等硬件**：

| 阶段 | 条件 | 动作 |
|------|------|------|
| 一 | `tx_active` | 查 `port_tx_done()` 与时间窗；都满足则清 `tx_active`，否则调 `port_rx(NULL, 0)` 丢弃期间到达的字节并 `return` |
| 二 | `tx_pending` | `port_tx()` 入队；受理则记录 `tx_start_us`、按响应长度重算 `drain_us`、置 `tx_active` 并 `return`；拒绝则置 `tx_dropped` 丢弃该响应 |
| 三 | `drop_until_gap` | 继续丢弃字节，直到出现一个静默间隔（重新同步），`return` |
| 四 | 默认 | `port_rx()` 取字节；满帧且出现静默间隔则判帧处理；溢帧则置 `drop_until_gap` |

### 状态位域

```
busy tx_active tx_pending tx_dropped crc_error rx_dropped frame_ok exception_sent
broadcast listen_any diag_enabled drop_until_gap last_exception:4
```

### 时间窗（为什么需要一个保守窗）

`port_tx()` 的契约是"入队后立即返回"，因此**入队成功 ≠ 已在线上发完**。

- 完成判定取 `port_tx_done()` 与 `drain_us` 的**较晚者**。
- `drain_us = ceil(len × 11 × 10^6 / baud)`（8N1 每字节 11 位），`baud = 0` 时为 0（即完全依赖 `tx_done`）。
- 该设计让"port 用阻塞发送 + `tx_done` 恒 1"也能正确工作：只是保守多等一个发送时长。

### 半双工回显处理

发送期间到达的字节既可能是 RS-485 自回显，也可能是主机提前发帧。两者都必须丢弃，
否则它们会在发送完成后被当成新请求，产生**重复响应**。因此 `port_rx` 的契约明确：

> `capacity == 0`：不拷贝，但**取走并丢弃全部可用字节**，返回丢弃数量。

## 4. 帧接收与校验

1. **取字节**：`capacity = ADU 容量 - 已收字节数`，一次可取多字节。
2. **判帧**：连续 `T35_IDLE_US` 无新字节即认为一帧结束。
3. **长度过滤**：
   - `< 4` 字节 → 丢弃（置 `rx_dropped`）。
   - 固定长度请求（0x01~0x06）长度不符 → **静默丢弃**（规范建议）。
   - 0x0F/0x10/0x16 的长度与字节数域逐一校验 → 不符回 `0x03`。
   - `≥ ADU 容量` → 整帧丢弃并进入 `drop_until_gap`，等待静默后重新同步。
4. **地址过滤**：`listen_any` / 广播 0 / 本机地址；不匹配则静默丢弃且不计数。
5. **CRC**：整帧计算并与线路尾部两字节（低字节在前）比对；不符则丢弃 + `crc_error` 计数。
   `unit_id + function` 一并算入，因此组响应时**无需重算头部**，整帧只过一次 CRC。

## 5. 位域布局

### 5.1 线路视图（`modbus_rtu_head_t`）

8 字节联合体，**只用字节数组 + `MODBUS_RTU_HEAD_*` 宏**解码：

| 宏 | 字节 | 含义 |
|----|------|------|
| `MODBUS_RTU_HEAD_UNIT_ID` | 0 | 单元地址 |
| `MODBUS_RTU_HEAD_FUNCTION` | 1 | 功能码 |
| `MODBUS_RTU_HEAD_START` | 2..3 | 起始地址 / 子功能码 |
| `MODBUS_RTU_HEAD_SECOND` | 4..5 | 数量 / 输出值 / AND 掩码 |

> **实测教训**：最初把 `uint16_t` 位域叠到线路字节上，`start_addr` 在小端宿主机解出错误值
> （位域跨字节分配由实现定义，GCC 与 ARMCC 结果不同）。故线路一律显式移位，位域只用于运行时状态。

### 5.2 从站过滤（`modbus_rtu_unit_wire_t`，2 字节）

```
unit_id:5 | unit_mask:1 | unit_full:10
```

低地址（0..31）落在快路径；高地址置 `unit_mask` 走全值比较。

### 5.3 协议栈资源表征（`modbus_rtu_lines_t`）

```
frame_buf:9 | head_bytes:2 | tail_bytes:2 | pdu_max:11 | drain_us:20 | unit_bits:5 | port_flags:4
```

`init()` 时一次赋值即完成"占用报告"；测试据其断言各字段上界（`frame_buf` 覆盖 `ADU_MAX`、
`pdu_max` 覆盖 `PDU_MAX`、`drain_us` 不超过 20 位）。

### 5.4 诊断计数器（`modbus_rtu_counters_bitmap_t`）

`bus_message:16 | bus_crc_error:16 | server_message:16 | server_no_response:16`，整型 8 字节。
计数器是位域成员无法取地址，自增走 `mb_counter_next()`（饱和到 0xFFFF）。

## 6. 内存占用（实测）

`arm-none-eabi-gcc 14.3 -Os -mcpu=cortex-m0` + `arm-none-eabi-size -A`：

| 项 | 大小 | 说明 |
|----|------|------|
| `modbus_rtu_slave_t` | 320 字节 RAM | 主体是 `frame[260]`（由 `MODBUS_RTU_CFG_ADU_CAPACITY` 决定）；测试断言 `<= 320` 防膨胀 |
| `modbus_rtu.c` | 2144 B text + 112 B rodata | 含全部功能码分支 |
| `modbus_rtu_crc.c` | 44 B text + 512 B rodata | 查表版；置 `MODBUS_RTU_CONFIG_CRC_USE_TABLE=0` 退化为逐位、省下表 |
| 栈（单次 poll 峰值） | ≈ 260 字节 | 读寄存器 `scratch[125]` 最大；写寄存器 `words[123]` 为 246 字节 |
| 合计 ROM | ≈ 2.8 KB + 512 B | 关闭诊断/掩码/查表可继续下降 |

**就地组帧**：响应写入请求所在缓冲。依据是 Modbus 响应永不长于请求（读响应 5+qty ≥ 请求 8；
写响应恒 8 ≤ 请求 ≥ 9）。故无需第二份等长缓冲。

## 7. 关键设计决策记录（ADR）

| 决策 | 理由 |
|------|------|
| 扩展点用弱函数而非回调表 | 用户明确要求"不要函数指针"；弱函数无间接跳转、无表占用、可整函数被 GC 掉 |
| `port_tx` 三段式（tx / tx_done / tx_overflow） | 一刀切"阻塞发送"会破坏非阻塞前提；把方向控制留 port 可覆盖 RS-485 |
| `capacity == 0` 表示丢弃 | 半双工必须排空回显，而 port 才持有缓冲，只有它能丢 |
| 长度参数区分"含/不含 CRC" | 曾因此产生 10 字节的 0x0F 响应；现在 `mb_finish_response` 一律"不含 CRC"，回显类走 `mb_finish_echo`（含 CRC） |
| 0x0F/0x10 严格校验长度与字节数域 | 防止畸形帧触发越界读；不符回 `0x03` |
| 0x10 先整批解码再调应用 | 保证多寄存器写的原子性（应用不会看到"写了一半"） |
| 读寄存器用栈 `scratch[125]` | 避免把奇偏移的字节数组强转成 `uint16_t*`（对齐与别名风险） |

## 8. 边界与失败模式

| 输入 | 行为 |
|------|------|
| 帧长 < 4 | 丢弃，`rx_dropped` |
| 帧长 ≥ ADU 容量 | 丢弃整帧 → `drop_until_gap` → 静默后重新同步 |
| CRC 错 | 静默丢弃，`bus_crc_error` 自增，不影响下一帧同步 |
| 地址不匹配（非广播） | 静默丢弃，不响应、不计数 |
| 广播读请求 | 不响应（规范） |
| 广播写请求 | 执行、不响应，`server_no_response` 自增 |
| 不支持功能码 | 异常 `0x01`，上报 `unsupported_fc` 事件 |
| 数量 0 或超上限 | 异常 `0x03` |
| 0x05 量值非 0x00/0xFF | 异常 `0x03`（不转发给应用） |
| 0x0F 字节数与数量不符 | 异常 `0x03` |
| 0x10 字节数不符 / 长度为奇数 | 异常 `0x03` |
| 0x16 长度不符 | 异常 `0x03` |
| 0x08 不支持子功能 | 异常 `0x01` |
| 应用弱函数返回异常码 | 原样转发该码 |
| `port_tx()` 拒绝 | 丢弃响应，置 `tx_dropped`，不重试 |
| `port_tx_done()` 永假 | `tx_active` 永置位 → 不再收帧；用 `modbus_rtu_state()` 可观测 |

## 9. 测试矩阵

宿主机测试（`ctest`，219 条断言，无第三方框架）：

| 分组 | 文件 | 覆盖 |
|------|------|------|
| bitfield | `test_bitfield.c` | 位图位宽与按位独立、`HEAD_*` 大端解码、资源表征上界、计数器清零 |
| crc | `test_crc.c` | 标准向量（`01 03 00 00 00 02` → 0x0BC4、`01 04 02 FF FF` → 0x80B8）、
全部 256 个单字节与逐位实现一致 |
| frame | `test_frame.c` | 合法帧应答、CRC 错后重同步、地址过滤、短帧、数量校验、400 字节溢帧后重同步、广播写不响应、listen_any、静默阈值 |
| nonblock | `test_nonblock.c` | 发送期间只入队一次、发送期丢弃回显（`capacity=0` 路径）、完成后恢复、拒绝不重试、窗口未满不放行、同刻多次 poll 不阻塞、drain 公式 |
| fc-bits | `test_fc_bits.c` | 0x01 位打包与末字节掩码、0x02、0x05 量值校验、0x0F 位解包与字节数校验 |
| fc-regs | `test_fc_regs.c` | 0x03 大端序、0x04、应用异常转发、数量上限、0x06、0x10 原子整批、0x16 掩码公式、0x07/0x08/0x11、诊断关闭、未知功能码 |

平台层由 `tests/test_port_double.c` 提供：可控时基、字节注入、TX 捕获（可按帧断言）、
`tx_done` 可置 0、`tx_accept` 可置 0（拒绝）、事件位图累积、`capacity=0` 丢弃计数。

## 10. 移植与验证状态

- **宿主机（MinGW-w64 GCC 8.1，C99）**：`-Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow` 零告警，219 断言全绿。
- **ARM 交叉编译（arm-none-eabi-gcc 14.3，Cortex-M0）**：弱符号构建与 `NO_WEAK` 构建均零告警；
  `nm` 确认 10 个扩展点以弱符号（`W`）导出。
- **CH582M / CH32X035 目标机**：本机无 RISC-V WCH 工具链，未做目标机编译；README 第 4 节给出移植配方与
  需要注意的阻塞点（`UART1_SendString` 自旋、THR-empty 中断缺失）。

## 11. 后续可扩展方向

1. 0x2B/0x0E（设备标识）：需要可变长字符串表，建议以 `MODBUS_RTU_CFG_CUSTOM_FC` + `user_custom` 实现。
2. 文件记录 0x14/0x15：极罕见，暂不计划。
3. 发送队列 > 1 槽：当前刻意单槽（省 RAM、保证顺序简单）；如需批量可在外层再加一层应用缓冲。
4. 自动波特率检测：需要 port 提供位时长测量，属平台职责。
