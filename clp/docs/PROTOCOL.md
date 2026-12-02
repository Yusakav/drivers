# CLP v1.0 通信协议规范

**CLP（Compact Link Protocol）**：CH582M ⇄ 上位机的紧凑二进制协议，当前传输层为 USB CDC，帧格式与传输无关（UART / BLE 同样适用）。

- 协议版本：`PROTO_VER = 0x10`（MAJOR[7:4] MINOR[3:0]）
- 字节序：多字节字段一律**小端**
- 本文描述的是**当前代码实际实现**的行为；标注「需开关」的命令要在 `clp_conf.h` 里启用对应 `CLP_F_xxx` 才可用，否则返回 `UNSUPPORTED`

---

## 目录

1. [帧格式](#1-帧格式)
2. [通用规则](#2-通用规则)
3. [命令参考](#3-命令参考)：SYS / INFO / OTA / CFG / USER / DBG
4. [事件](#4-事件)
5. [能力位与功能开关](#5-能力位与功能开关)
6. [存储布局](#6-存储布局)
7. [主机侧参考流程](#7-主机侧参考流程)
8. [**如何添加新协议**](#8-如何添加新协议)
9. [兼容性与版本规则](#9-兼容性与版本规则)
10. [代码结构与测试](#10-代码结构与测试)

---

## 1. 帧格式

```
| SOF  | HDR0 | HDR1 | LEN | PAYLOAD (0~N) | CRC16 |
| 0xA5 | 1B   | 1B   | 1B  | LEN 字节      | 2B LE |
```

固定开销 6 字节。`N` 上限由 `CLP_MAX_PAYLOAD` 决定（当前 130；协议上限 238）。

### 1.1 HDR0（类型 / 序号）

```
 bit: 7 6 | 5      | 4    | 3 2 1 0
      TYPE| ACKREQ | FRAG | SEQ
```

| 字段 | 说明 |
|---|---|
| TYPE[7:6] | `0`=CMD 命令　`1`=RSP 应答　`2`=EVT 事件　`3`=DATA 数据流 |
| ACKREQ[5] | CMD/DATA：`1`=要求应答。为 0 时**成功不回复，失败仍会回复** |
| FRAG[4] | `1`=后面还有分片 |
| SEQ[3:0] | 序号 0~15。主机、从机各自维护；RSP 原样回填请求的 SEQ |

### 1.2 HDR1（命令组 / 命令号）

```
 bit: 7 6 5 | 4 3 2 1 0
      GRP   | CMD
```

3 位命令组 × 5 位命令号 = 每组 32 条命令。RSP 回填请求的 GRP/CMD；EVT 的 GRP/CMD 即事件 ID。

| GRP | 名称 | 状态 |
|---|---|---|
| 0 | SYS 系统 | 已实现 |
| 1 | INFO 信息 | 已实现 |
| 2 | OTA 升级 | 已实现 |
| 3 | CFG 参数 | 已实现（需开关 `CLP_F_CFG`） |
| 4 | USER 用户 | 已实现（GPIO/ADC/PWM 需开关，`RAW` 默认开） |
| 5 | DBG 调试 | 已实现（需开关 `CLP_F_DBG`） |
| 6 | RSV 保留 | 未实现（返回 UNSUPPORTED） |
| 7 | VND 厂商私有 | 未实现，**新增私有协议的首选位置** |

### 1.3 CRC16

CRC-16/CCITT-FALSE：多项式 `0x1021`，初值 `0xFFFF`，无反转，无异或输出。
覆盖 `HDR0 ~ PAYLOAD`（**不含 SOF**）。自测向量：`"123456789"` → `0x29B1`。

### 1.4 示例帧（已用真实代码验证）

| 说明 | 帧 |
|---|---|
| PING 请求（SEQ=0，要应答） | `A5 20 00 00 5A 4A` |
| PING 应答（STATUS=OK，版本 0x10，max_payload=130，CAPS=0x0047） | `A5 40 00 05 00 10 82 47 00 29 5E` |
| REBOOT 请求（SEQ=1，模式 0，延迟 500ms） | `A5 21 01 01 05 9E 91` |
| REBOOT 应答（STATUS=OK + DEFERRED 标志 0x10） | `A5 41 01 01 10 D8 8A` |

### 1.5 分片

- **应答**超过 `max_payload` 时，从机自动分片：每片 GRP/CMD 相同，`FRAG=1` 表示后续还有，最后一片 `FRAG=0`，SEQ 逐片 +1。主机按序拼接。
- **请求**分片仅在 `CLP_F_RX_FRAG=1` 时支持（默认关）；关闭时收到 `FRAG=1` 的请求返回 `UNSUPPORTED`。开启后只对**最后一片**应答，重组缓冲 `CLP_REASM_MAX`（128B）。
- OTA 数据靠"块"机制，不使用分片。

---

## 2. 通用规则

### 2.1 应答 Payload

TYPE=RSP 时 Payload[0] 为状态字，命令的返回数据紧随其后。

```
 bit: 7 6 5 4 | 3 2 1 0
      FLAGS   | STATUS
```

**STATUS**

| 值 | 名称 | 含义 | 值 | 名称 | 含义 |
|---|---|---|---|---|---|
| 0 | OK | 成功 | 7 | AUTH_ERR | 未认证 / 认证失败 |
| 1 | UNSUPPORTED | 命令未实现或功能未开启 | 8 | TIMEOUT | 超时（保留） |
| 2 | BAD_PARAM | 参数非法 | 9 | LEN_ERR | Payload 长度不对 |
| 3 | BUSY | 忙 / 认证锁定中 | 10 | NO_MEM | 缓冲不够 |
| 4 | CRC_ERR | 数据校验错（OTA 整包 CRC32） | 11 | VER_ERR | 版本低于当前 |
| 5 | STATE_ERR | 当前状态不允许 | 12 | SIZE_ERR | 大小超限 |
| 6 | FLASH_ERR | Flash 擦写 / 读取失败 | 13~15 | — | 保留 |

**FLAGS**

| 位 | 名称 | 含义 |
|---|---|---|
| bit4 `0x10` | DEFERRED | 动作将在应答发出之后执行（重启、改链路参数等） |
| bit5 `0x20` | AUTHED | 当前会话已通过认证 |
| bit6 `0x40` | OTA_BUSY | OTA 正在接收 |
| bit7 | — | 保留 |

### 2.2 何时回复

从机在以下任一条件满足时回复：`ACKREQ=1`、`STATUS≠OK`、或命令本身要求立即应答（OTA 缺块）。
从机收到 `RSP` / `EVT` 类型的帧一律忽略。

### 2.3 可靠性

| 机制 | 规则 |
|---|---|
| 超时重传 | 主机请求后超时未收到应答则重发，最多 3 次，**重发保持 SEQ 不变** |
| 去重 | 从机缓存最近一条 CMD 的 SEQ+GRP/CMD 及其应答；收到完全相同的请求直接回放缓存，**不重复执行**（重启、写参数、OTA_ACTIVATE 都因此安全）。`SYS.PING` 不去重，并会清空去重缓存 |
| 重同步 | 帧 CRC 失败后，不是整帧丢弃，而是从该帧 SOF 的下一字节重新扫描，嵌在垃圾数据中的有效帧仍能被找出 |
| 字节间隔超时 | 仅 UART 传输生效（20ms）。USB / BLE 不启用 |
| 并发 | 每条链路同一时刻只允许 1 个未应答请求；OTA 由 `OTA_START` 所在链路独占 |

**主机建议超时**

| 命令 | 超时 |
|---|---|
| 普通命令（含 OTA_START） | 100 ms |
| OTA_DATA（窗口末尾） | 300 ms（写入跨页时包含一次 4KB 擦除） |
| OTA_END | 5 s（整包 CRC32 + 尾部擦除） |

### 2.4 认证

标 🔒 的命令需先认证，否则返回 `AUTH_ERR`。当前需认证的命令：`SYS.RESET`、`OTA.START`、`OTA.ACTIVATE`、`DBG.WRITE_MEM`，以及 `DBG.READ_MEM` 读取 **CodeFlash** 时（读 RAM 无需认证）。

**握手时序**

```
主机                                         MCU
 │── SYS.AUTH_REQ  (GRP0 CMD7, LEN=0) ─────►│  生成一次性 nonce[8]，置 nonce_ok=1
 │◄──────── RSP: STATUS(1) + NONCE(8) ──────│  STATUS=0x00（若已认证则带 FL_AUTHED 0x20）
 │── SYS.AUTH_RESP (GRP0 CMD8, LEN=8) ─────►│  载荷 = HMAC-SHA256(Key, NONCE)[0..7]
 │◄──────────── RSP: STATUS ────────────────│  通过：authed=1，此后所有 RSP 的 Payload[0] 带 FL_AUTHED
```

**MCU 端规则**

| 规则 | 说明 |
|---|---|
| 受保护命令拦截 | 命令表中标 `CMDF_AUTH` 的命令，分发前先检查会话是否过期、`authed` 是否为真；否则直接返回 `AUTH_ERR(7)` |
| 一次性 nonce | `AUTH_RESP` 收到后**无论成败**立即作废并擦除 nonce，同一组 NONCE+MAC 无法重放；没有 nonce 时发 `AUTH_RESP` 返回 `STATE_ERR` |
| 恒定时间比较 | 逐字节异或累加后统一判断，避免计时侧信道 |
| 失败不撤销会话 | 已认证状态下，一个失败的 `AUTH_RESP` 只计入失败次数，**不会**把当前会话踢掉（防止 OTA 中途被一个坏包打断） |
| 防暴力破解 | 连续失败 5 次，锁定 5 s；锁定期内 `AUTH_REQ` 和 `AUTH_RESP`（不论有无 nonce）一律返回 `BUSY(3)`；锁定期满重新计数；成功一次清零 |
| 空闲超时与保活 | 会话在**空闲 60 s** 或重启后失效。每收到一个合法帧（含 `OTA_DATA`、`OTA_END`）都会刷新计时，所以只在 `OTA_START` 前认证一次、传输超过 60 s 也不会让 `OTA_ACTIVATE` 误判超时；只要相邻两帧间隔不超过 60 s 即可 |
| nonce 生成 | `SHA-256(UID ‖ CHIP_ID ‖ 毫秒时钟 ‖ 递增计数器 ‖ HAL熵16B)` 取前 8 字节。HAL 熵在 `clp_hal_rand()`：有 TRNG 就接 TRNG；没有则混合 `tmos_rand`、系统时钟，并建议在 `CLP_ENTROPY_EXTRA()` 里加入 ADC 悬空/温度传感器噪声、定时器低位。重要的是**重启后序列不能重复**，否则攻击者可以录下一次合法响应、重启设备后重放 |
| 会话标志 | 认证成功后 `FL_AUTHED(0x20)` 出现在**该链路**的 RSP 状态字里；认证会话按链路独立 |

**密钥**：32 字节，由 `clp_secret.h` 的 `CLP_SECRET_KEY` 提供。当前是联调用的测试密钥 `"CLP_SECRET_KEY_1234567890ABCDEF!"`，**量产必须替换**为独立密钥（构建加 `-DCLP_PRODUCTION` 会在使用测试密钥时直接报错），并开启芯片的代码读保护，否则密钥能从 Flash 读出。

**跨端测试向量**（主机与 MCU 实现对拍用）

| 项 | 值 |
|---|---|
| Key | `CLP_SECRET_KEY_1234567890ABCDEF!`（ASCII，32 字节） |
| NONCE | `00 01 02 03 04 05 06 07` |
| HMAC-SHA256 前 8 字节（AUTH_RESP 载荷） | `21 F7 6C B8 81 A9 2C 5B` |

### 2.5 延迟动作

重启、改链路参数、睡眠不会在处理请求时立刻执行，而是先发应答（带 `DEFERRED` 标志），再在 `clp_poll()` 中到点执行，保证主机一定能收到应答。同一时刻只保留一个延迟动作，新的会覆盖旧的。

---

## 3. 命令参考

> 记号：`TYPE` 默认 CMD；Payload 中 `(n)` 表示字节数；应答只写 STATUS 之后的数据。

### 3.1 SYS（GRP=0）

| CMD | 名称 | 请求 Payload | 应答数据 | 说明 |
|---|---|---|---|---|
| 0 | PING | 无 | `PROTO_VER(1) MAX_PAYLOAD(1) CAPS(2)` | 握手；每次建立连接先发一次 |
| 1 | REBOOT | `MODE[7:5] DELAY[4:0]` (1) | — (DEFERRED) | 见下 |
| 2 | RESET 🔒 | `MASK(1) MAGIC(1)` | — | 见下，需开关 `CLP_F_RESET_EXT`（仅 CFG 位不需要） |
| 3 | *（保留）* | | | `ENTER_BL`：IAP 方案下 OTA 在 App 内完成，**未实现** |
| 4 | SLEEP | `MODE[7:6] WAKE[5:0]` `RTC_S(2)` (3) | — (DEFERRED) | 需开关 `CLP_F_SLEEP` |
| 5 | TIME_SYNC | `UTC秒(4)` | — | 置 `TIME_VALID`；写硬件 RTC 需开关 `CLP_F_RTC` |
| 6 | LINK_CFG | `BAUD[7:4] 保留[3:0]` `MAX_PAYLOAD(1)` (2) | `BAUD[7:4]` `MAX_PAYLOAD` (2) (DEFERRED) | 见下 |
| 7 | AUTH_REQ | 无 | `N(8)` | |
| 8 | AUTH_RESP | `MAC8(8)` | — | |

**PING 应答 CAPS**：见 [5. 能力位](#5-能力位与功能开关)。

**REBOOT**

| MODE | 行为 |
|---|---|
| 0 | 软复位 |
| 1 | 看门狗复位（当前 HAL 同样走软复位，需要可替换 `clp_hal_reset`） |
| 2 | **UNSUPPORTED**（无独立 Bootloader） |
| 3 | 复位进 App（等同 0） |
| 4 | 关机，GPIO 唤醒（需开关 `CLP_F_SLEEP`） |
| 5~7 | BAD_PARAM |

`DELAY` 单位 100 ms（0~3.1 s）。

**RESET**：`MASK` 位 `bit0 USER  bit1 CFG  bit2 CALIB  bit3 LOG  bit4 BLE_BOND`；`MAGIC` 必须为 `0x5A`；`MASK` 为 0 或含 bit5~7 返回 `BAD_PARAM`。CFG 位由协议栈自己清（恢复默认并擦除参数页），其余位交给 `clp_hal_factory_reset`。

**LINK_CFG**：`BAUD` 码 `0=9600 1=19200 2=38400 3=57600 4=115200 5=230400 6=460800 7=921600 8=1M 9=2M`，**`0xF`=不变**；`MAX_PAYLOAD` 为 0 表示不变，否则范围 16~238。USB 传输请用 `BAUD=0xF`，只改 `MAX_PAYLOAD`。应答之后才生效，**3 s 内未收到合法帧则自动回退**到旧值。

### 3.2 INFO（GRP=1）

| CMD | 名称 | 请求 | 应答数据 |
|---|---|---|---|
| 0 | GET_INFO | `MASK(2)`；长度 0=全部，长度 1=低 8 位 | `MASK_ACK(2)` + 被置位字段按位序依次拼接 |
| 1 | GET_STATS | 无 | `rx_frames(4) tx_frames(4) crc_err(2) timeout(2) overrun(2)` |
| 2 | CLR_STATS | 无 | — |

`MASK_ACK` 返回从机**实际提供**的位，不支持的位清零且不占字节，主机据此解析。

| 位 | 字段 | 字节 | 格式 |
|---|---|---|---|
| 0 | UID | 8 | 芯片 MAC（6B）+ 补 0 |
| 1 | HW_VER | 2 | `MAJOR[15:12] MINOR[11:8] REV[7:0]` |
| 2 | FW_VER | 2 | `MAJOR[15:12] MINOR[11:6] PATCH[5:0]` |
| 3 | BUILD_TIME | 4 | UTC 秒 |
| 4 | UPTIME | 4 | 秒 |
| 5 | RST_REASON | 1 | `[3:0]` 0=上电 1=软复位 2=看门狗 3=外部复位 4=关机唤醒；`[7:4]` 故障码 |
| 6 | STATE_FLAGS | 2 | 见下 |
| 7 | OTA_INFO | 6 | `APP_VER(2) STAGE_VER(2) BL_VER(2)`；`STAGE_VER=0` 表示暂存区无效 |
| 8 | MEM_INFO | 6 | `CODE_KB(2) DATA_KB(2) FREE_HEAP(2)`（FREE_HEAP 当前恒 0） |
| 9 | VBAT_TEMP | 4 | `mV(u16) 0.1℃(i16)`，需开关 `CLP_F_VBAT` |
| 10 | LINK_INFO | 3 | `TRANSPORT(1: 0=UART 1=USB 2=BLE 3=Mesh) MAX_PAYLOAD(1) RSSI(i8，恒 0)` |
| 11 | CHIP_ID | 2 | `0x0500 | R8_CHIP_ID` |

**STATE_FLAGS**

```
bit0 IN_BL(恒0)   bit1 OTA_BUSY     bit2 LOW_BAT*     bit3 FLASH_ERR
bit4 CFG_DIRTY    bit5 TIME_VALID   bit6 STAGE_VALID  bit7 AUTHED
bit8 BLE_CONN*    bit9 USB_CONN*    bit10 SLEEP_PEND  bit11~15 用户位*
                                            (* 由应用写 clp_app_ctx()->ext_flags)
```

### 3.3 OTA（GRP=2）

固件先下载到 **ImageB（暂存区 `0x27000`，152 KB）**，校验通过后置 IAP 标志并复位，由已有的 JumpIAP / IAP 完成 B→A 拷贝。**不支持断点续传**：中断后需重新 `OTA_START`，从头发送。

OTA 状态为设备共享：`OTA_START` 成功后由该链路独占，其他链路发送 `OTA_DATA`、`OTA_END`、`OTA_ACTIVATE` 返回 `BUSY`；`OTA_QUERY` 仍可读取共享状态。

| CMD | 名称 | TYPE | Payload |
|---|---|---|---|
| 0 | OTA_START 🔒 | CMD | 13B |
| 1 | OTA_DATA | DATA | `BLK_IDX(2) + DATA` |
| 2 | OTA_END | CMD | 无 |
| 3 | OTA_QUERY | CMD | 无 |
| 4 | OTA_ABORT | CMD | 无 |
| 5 | OTA_ACTIVATE 🔒 | CMD | 1B |

**OTA_START（13B）**

```
Byte0  FLAGS:
  [7:6] BLK_CODE   请求的块大小：0=32B 1=64B 2=128B 3=224B
  [5:4] TARGET     0=App（仅支持 0；3→BAD_PARAM；1/2→UNSUPPORTED）
  [3]   ENCRYPT    必须为 0（否则 UNSUPPORTED）
  [2]   COMPRESS   必须为 0（否则 UNSUPPORTED）
  [1]   FORCE      忽略版本比较
  [0]   保留       忽略
Byte1-2   FW_VER   新固件版本（格式同 INFO.FW_VER）
Byte3-6   SIZE     固件字节数（≤ 152KB，否则 SIZE_ERR）
Byte7-10  CRC32    整包 CRC32（IEEE/zlib），对 SIZE 字节
Byte11    WINDOW   建议窗口 1~32（0 按 1）
Byte12    保留
```

应答数据：`BLK_CODE_GRANTED(1) WINDOW_GRANTED(2)`。

- 实际块大小取"不超过请求、且 `块大小 + 2 ≤ max_payload`"的最大档（max_payload=130 时 128B 可用）。
- 校验顺序：状态（ACTIVATING→`STATE_ERR`）→ TARGET/ENCRYPT/COMPRESS → SIZE → 版本（`FW_VER < 当前` 且无 FORCE → `VER_ERR`）→ 块大小。
- START 不擦 Flash（按页惰性擦除），所以很快返回。
- 任意状态（除 ACTIVATING）均可重新 START，重新开始。

**OTA_DATA**

- `TYPE=DATA`，`BLK_IDX` 从 0 起，偏移 = `BLK_IDX × 块大小`，无需传地址。
- 除最后一块外，数据长度 = 块大小；**最后一块补齐到 4 字节倍数**（`SIZE` 仍是真实字节数，CRC 只算前 `SIZE` 字节）。
- 窗口模式：主机连发至多 `WINDOW` 块，只在窗口最后一块置 `ACKREQ`。
- 应答数据：`NEXT_IDX(2)`（期望的下一块号）。
- 从机规则：

| 收到 | 行为 |
|---|---|
| `idx == next` | 写入，`next++`，写满后状态 → RECEIVED |
| `idx < next` | 重复块，忽略 |
| `idx > next` | 丢弃，**立即应答** `NEXT_IDX`（即使没要求），主机据此回退重发 |

- 状态不是 RECEIVING → `STATE_ERR`；长度不对 → `LEN_ERR`；写 Flash 失败 → `FLASH_ERR`。

**OTA_END**：要求所有块已收齐（状态 RECEIVED），否则 `STATE_ERR`。对 ImageB 前 `SIZE` 字节计算 CRC32 与 START 中的值比对。
应答数据：`CRC32_CALC(4)`（失败时也带）。不一致返回 `CRC_ERR`，状态置 ERROR。通过后把 ImageB 尾部擦成 `0xFF`，状态 → VERIFIED，随后发出事件 `OTA/1 DONE`。

**OTA_QUERY**：应答数据 `STATE(1) NEXT_IDX(2) TOTAL_BLKS(2)`。

| STATE | 含义 |
|---|---|
| 0 | IDLE |
| 1 | RECEIVING |
| 2 | RECEIVED（块已收齐，待校验） |
| 3 | VERIFIED |
| 4 | ACTIVATING |
| 5 | ERROR |

**OTA_ABORT**：回到 IDLE；ACTIVATING 状态下返回 `STATE_ERR`。

**OTA_ACTIVATE（1B）**：`bit0 REBOOT_NOW`。要求状态为 VERIFIED，否则 `STATE_ERR`。写 DataFlash 中的 IAP 标志 `{IMAGE_IAP_FLAG, FF, FF, FF}`，状态 → ACTIVATING；`REBOOT_NOW=1` 时 50 ms 后复位（应答带 `DEFERRED`）；为 0 则下次复位生效。

### 3.4 CFG（GRP=3，需开关 `CLP_F_CFG`）

| CMD | 名称 | 请求 | 应答数据 |
|---|---|---|---|
| 0 | GET_PARAM | `PARAM_ID(2)` × N | 每项 `PARAM_ID(2) + VALUE` |
| 1 | SET_PARAM | `PARAM_ID(2) + VALUE` × N | — |
| 2 | SAVE | 无 | — |
| 3 | LOAD_DEFAULT | 无 | — |

**PARAM_ID（16bit）** = `TYPE[15:14] | ID[13:0]`。`TYPE`：`0=U8`（1B）、`1=U16`（2B）、`2=U32`（4B）、`3=BLOB`（值前带 1B 长度，≤ 定义的最大长度）。值的长度由 TYPE 隐含，无需额外长度字段。

- `SET_PARAM` **先整体校验再应用**：任一项出错则整条失败，不修改任何参数，返回 `BAD_PARAM` 并附上首个出错的 ID（2B）。只改 RAM 并置 `CFG_DIRTY`。
- `SAVE` 才写 DataFlash（减少擦写）；上电时自动加载。

**内置参数**（线路上的 PARAM_ID 已含 TYPE 位）

| PARAM_ID | 类型 | 名称 | 默认值 |
|---|---|---|---|
| `0x0001` | U8 | LOG_LEVEL | 3 |
| `0x0002` | U8 | UART_BAUD_CODE | 4 |
| `0x0003` | U8 | BLE_TX_POWER 档位 | 4 |
| `0x4004` | U16 | BLE_ADV_INTERVAL（×0.625 ms） | 800 |
| `0x4005` | U16 | AUTO_SLEEP_S（0=禁用） | 0 |
| `0x4006` | U16 | WDT_TIMEOUT_MS | 2000 |
| `0xC007` | BLOB≤16 | DEVICE_NAME | "CLP" |
| `ID 0x0100~0x1FFF` | | 用户自定义（约定） | |
| `ID 0x2000~0x3FFF` | | 厂商保留（约定） | |

> 内置参数只负责**存取**，不会自动产生副作用。业务代码通过 `clp_app_cfg()->xxx` 读取当前值并自行生效。

持久化格式（DataFlash `0x7F00`，1 页 256B）：`C1 5A 01 个数 { ID(2) 长度(1) 数据 }… CRC16`，总长上限 `CLP_CFG_STORE_MAX`（128B）。

### 3.5 USER（GRP=4）

| CMD | 名称 | 请求 | 应答数据 | 开关 |
|---|---|---|---|---|
| 0 | GPIO_SET | `GPIO_ITEM(2)` × N | — | `CLP_F_GPIO` |
| 1 | GPIO_GET | `PIN(1)` × N | 位打包电平，`ceil(N/8)` 字节，第 i 位 = 第 i 个引脚 | `CLP_F_GPIO` |
| 2 | ADC_READ | `CH_MASK(2)` | 每个置位通道 `mV(2)` | `CLP_F_ADC` |
| 3 | PWM_SET | 5B | — | `CLP_F_PWM` |
| 31 | RAW | 自定义 | 自定义 | `CLP_F_USER_RAW`（默认开） |

- **PIN**（6 bit）：0~15 = PA0~PA15，16~39 = PB0~PB23，超出返回 `BAD_PARAM`。
- **GPIO_ITEM**（u16）：`PIN[15:10] MODE[9:7] LEVEL[6] IRQ[5:4] DRV[3] 保留[2:0]`；`MODE`：0 浮空输入 1 上拉输入 2 下拉输入 3 推挽输出 4 仅改电平。批量命令先整体校验再执行。
- **PWM_SET**：`Byte0: CH[7:5] EN[4]`，`Byte1-2: FREQ_HZ`，`Byte3-4: DUTY‰ (0~1000)`。
- **RAW**：交给 `clp_hal_user_raw()`（`clp_app.c`），**业务自定义命令的最省事入口**，见 [8.2](#82-方式二用-userraw-做子命令不改协议栈)。

### 3.6 DBG（GRP=5，需开关 `CLP_F_DBG`）

| CMD | 名称 | 请求 | 应答数据 |
|---|---|---|---|
| 0 | ECHO | 任意（≤ `CLP_RSP_MAX`） | 原样返回 |
| 1 | READ_MEM | `ADDR(4) LEN(1)`，LEN ≤ 128 | 数据（读 Flash 需认证） |
| 2 | WRITE_MEM 🔒 | `ADDR(4) + DATA` | — |
| 3 | LOG_CTRL | `LEVEL(1) ENABLE(1)` | — |
| 4 | FAULT_DUMP | 无 | `mcause(4) mepc(4) mtval(4) sp(4)`；无记录返回 `STATE_ERR` |
| 5 | *（保留）* | | 原 SELFTEST，未实现 |

内存白名单：读 = RAM（`0x20000000` 起 32KB，免认证）+ CodeFlash（`< 0x70000`，**需认证**，因为固件里含认证密钥）；写 = 仅 RAM（需认证）。不在白名单返回 `BAD_PARAM`。
`FAULT_DUMP` 需要在异常入口调用 `clp_ch58x_fault_record(mcause, mepc, mtval, sp)` 保存现场。

---

## 4. 事件

从机主动上报，`TYPE=EVT`，GRP/CMD 即事件 ID，主机**不需要**应答。事件在主循环上下文发出（不要在中断里发）。

| GRP/CMD | 名称 | Payload | 触发 |
|---|---|---|---|
| SYS/0 | BOOT | `RST_REASON(1) FW_VER(2)` | `clp_app_init()` 末尾 |
| SYS/1 | ALERT | `ALERT_BITS(1) VALUE(2)` | 应用调用 `clp_evt_alert()` |
| SYS/2 | WAKE | `WAKE_SRC(1)` | 睡眠唤醒后 |
| OTA/1 | DONE | `RESULT(1)`，0=校验通过 | `OTA_END` 成功之后（在应答之后发出） |
| USER/0 | GPIO | `GPIO_ITEM(2)`（IRQ 位为 0，LEVEL 为当前电平） | 应用调用 `clp_evt_gpio()` |
| DBG/0 | LOG | `LEVEL[7:5] MODULE[4:0]` + 文本（≤96B） | 应用调用 `clp_log()`；`LOG_CTRL` 开启且 `level ≤` 阈值才发 |

已定义但未实现发送：`OTA/0 PROGRESS`、`USER/1 RAW`、`DBG/1 FAULT`。

---

## 5. 能力位与功能开关

`PING` 应答里的 `CAPS(2)` 反映编译期开关，主机据此决定可用特性。

| CAPS 位 | 含义 | 对应开关 |
|---|---|---|
| bit0 | OTA | `CLP_F_OTA` |
| bit1 | AUTH | `CLP_F_AUTH` |
| bit2 | CFG | `CLP_F_CFG` |
| bit3 | GPIO | `CLP_F_GPIO` |
| bit4 | ADC | `CLP_F_ADC` |
| bit5 | PWM | `CLP_F_PWM` |
| bit6 | DBG | `CLP_F_DBG` |
| bit7 | BLE / Mesh 传输 | 传输类型 |
| bit10 | RTC | `CLP_F_RTC` |
| bit8/9/11~15 | 保留 | |

`clp_conf.h` 其它开关：`CLP_F_SLEEP`、`CLP_F_BAUD`、`CLP_F_VBAT`、`CLP_F_RESET_EXT`、`CLP_F_USER_RAW`、`CLP_F_RX_FRAG`、`CLP_F_TX_FLUSH`、`CLP_F_WDT_FEED`。
**所有开关都是编译期常量**：关闭的功能不占代码和 RAM，其 HAL 函数不需要实现。

---

## 6. 存储布局

### 6.1 CodeFlash（448 KB）

| 地址 | 大小 | 内容 | 谁写 |
|---|---|---|---|
| `0x00000` | 4K | JumpIAP | 烧录 |
| `0x01000` | 152K | **ImageA**：运行固件 | 烧录 / IAP 拷贝 |
| `0x27000` | 152K | **ImageB**：OTA 暂存区 | **CLP OTA_DATA** |
| `0x4D000` | 4K | IAP（move IAP） | 烧录 |
| `0x4E000` | 136K | LIB（BLE/Mesh 库） | 烧录 |

CLP 对 CodeFlash 的擦写**只允许落在 ImageB 内**，其余区域一律拒绝。

### 6.2 DataFlash（32 KB，偏移从 0，擦除单位 256 B）

| 偏移 | 大小 | 使用者 |
|---|---|---|
| `0x0000~0x3000` | 12K | Mesh 协议栈 NVS（3×4K） |
| `0x3000~0x7000` | 16K | 自定义 Mesh model store（2×8K bank） |
| `0x7000~0x7100` | 256B | OTA ImageFlag（**CLP 在 ACTIVATE 时写**） |
| `0x7100~0x7E00` | 3.3K | 未见使用 |
| `0x7E00~0x7F00` | 256B | BLE 库 SNV |
| **`0x7F00~0x8000`** | 256B | **CLP 参数页**（`CLP_DF_CFG_OFF`） |

### 6.3 RAM

`clp_ctx_t` 约 632B + CFG 缓冲 128B + Flash 写入中转 128B + 栈上临时缓冲（CRC 校验 128B、USB 读取 64B），合计约 0.9KB。

---

## 7. 主机侧参考流程

### 7.1 连接

```
PING ──► 取得 PROTO_VER / MAX_PAYLOAD / CAPS
GET_INFO(0x0FFF) ──► 设备信息，确认型号/版本
```

### 7.2 固件升级

```
AUTH_REQ → AUTH_RESP(HMAC)                      # 需要认证
OTA_START(BLK_CODE=2, WINDOW=8, SIZE, CRC32)    # 返回实际块大小 blk 与窗口 win
for 每个窗口:
    连发 win 块 OTA_DATA(idx, data)，仅窗口最后一块 ACKREQ=1
    收到 RSP(NEXT_IDX)：
        NEXT_IDX == 期望     → 继续下一窗口
        NEXT_IDX <  已发     → 回退到 NEXT_IDX 重发
        超时                 → 从上次确认的 NEXT_IDX 重发（最多 3 次）
OTA_END (超时 5s) → 核对 CRC32_CALC
OTA_ACTIVATE(REBOOT_NOW=1) → 设备复位 → IAP 拷贝 → 新固件启动
设备重新枚举后 PING + GET_INFO(FW_VER) 确认新版本
```

### 7.3 吞吐估算

CDC 全速约 1 MB/s 理论值，实际受轮询周期限制：每次 `clp_app_poll()` 最多读 256 B。150 KB 固件在 10 ms 轮询下约 6~25 s，取决于你的调用频率。

---

## 8. 如何添加新协议

先判断属于哪种需求：

| 需求 | 推荐方式 | 改动范围 |
|---|---|---|
| 业务功能（开关控制、读 mesh 状态…）想快速做 | **8.2 USER.RAW 子命令** | 只改 `clp_app.c` |
| 想要独立、有名字、可鉴权的命令 | **8.1 在已有命令组加命令** | 3 个文件 |
| 一整类私有功能 | **8.3 新增命令组（VND）** | 新文件 + 1 处注册 |
| 主动上报 | **8.4 新增事件** | 调用一个函数 |
| 可配置项 | **8.5 新增参数** | 一张表 |

### 8.1 方式一：在已有命令组里加一条命令

以"在 USER 组增加 `SWITCH`（控制开关通道）"为例，命令号取 4。

**① 分配命令号（`clp.h`）**——在对应枚举里加一项，**永远不要改动已有编号**：

```c
enum { USER_GPIO_SET, USER_GPIO_GET, USER_ADC_READ, USER_PWM_SET,
       USER_SWITCH = 4,                       /* 新增 */
       USER_RAW = 31 };
```

**② 写处理函数（`clp_user.c`）**

```c
static int h_switch(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    if (q->len != 2) return ST_LEN_ERR;                 /* 先校验长度 */
    uint8_t ch = q->p[0], on = q->p[1];
    if (ch >= 8 || on > 1) return ST_BAD_PARAM;         /* 再校验取值 */
    if (app_switch_set(ch, on) != 0) return ST_BUSY;

    r->d[0] = app_switch_get_all();                     /* 返回数据写 r->d，长度写 r->len */
    r->len  = 1;
    return ST_OK;                                       /* 返回 STATUS */
}
```

**③ 注册到命令表（同文件末尾）**

```c
const clp_cmd_t clp_tbl_user[32] = {
    ...
    [USER_SWITCH] = { h_switch, 0 },                    /* 需要认证则写 CMDF_AUTH */
};
```

**④ 写测试（`test/test_host.c`）**，**⑤ 更新本文档**。完成。

**处理函数的约定**

| 项 | 规则 |
|---|---|
| 签名 | `int fn(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)`，返回 `ST_xxx` |
| 请求 | `q->p` / `q->len` 为 Payload；`q->p` **仅在函数返回前有效**，要保留请拷贝；`q->type/seq/ack` 可读 |
| 应答 | 数据写 `r->d[]`，长度写 `r->len`，上限 `CLP_RSP_MAX`（96B，超过 `max_payload` 时自动分片发送） |
| 发送 | **不要自己发应答**，返回即可；协议栈负责组帧、SEQ 回填、去重缓存 |
| 失败 | 返回非 `ST_OK`，协议栈自动回复，`r->d` 可附带错误细节 |
| 延迟动作 | 需要"先应答再执行"时：`clp_defer(c, kind, delay_ms, a0, a1, a2)` + `r->flags |= FL_DEFERRED`（新增动作种类需在 `clp_core.c` 的 `run_pending` 里加 case 和 `PEND_xxx` 枚举） |
| 耗时 | 在主循环里执行，**不要长时间阻塞**（会拖慢 USB 轮询和 Mesh 任务）；确需长耗时的拆成"启动 + 查询状态"两条命令 |
| 幂等 | 请求会被去重缓存，主机重发不会再次执行；但**不同 SEQ 的相同请求会再次执行**，写成幂等更安全 |
| 需要硬件 | 不要直接调用 SDK，见下 |

**如果新命令需要新的硬件能力**：在 `clp_hal.h` 加开关与声明、关闭时给 inline 桩，在 `clp_hal_ch58x.c`（或 `clp_app.c`）里实现：

```c
/* clp_conf.h */
#define CLP_F_RELAY 1
/* clp_hal.h */
#if CLP_F_RELAY
int clp_hal_relay_set(uint8_t ch, uint8_t on);
#else
static inline int clp_hal_relay_set(uint8_t c, uint8_t o) { (void)c; (void)o; return -1; }
#endif
```

关闭开关时，处理函数里写 `if (!CLP_F_RELAY) return ST_UNSUPPORTED;`，编译器会把整段优化掉，不占 Flash。

### 8.2 方式二：用 USER.RAW 做子命令（不改协议栈）

`USER.RAW`（CMD 31）把 Payload 原样交给 `clp_hal_user_raw()`，由你自己定义格式。适合业务逻辑频繁变化、不想碰协议栈的场景。在 `clp_app.c` 里实现：

```c
int clp_hal_user_raw(const uint8_t *in, uint16_t n, uint8_t *out, uint16_t *outn, uint16_t outmax)
{
    if (n < 1 || outmax < 2) return -1;                 /* 返回非 0 → 主机收到 BAD_PARAM */
    switch (in[0]) {                                    /* in[0] = 你自己的子命令号 */
    case 0x01:  out[0] = app_switch_get_all(); *outn = 1; return 0;
    case 0x02:  if (n != 3) return -1;                  /* in[1]=通道 in[2]=开关 */
                *outn = 0; return app_switch_set(in[1], in[2]);
    default:    return -1;
    }
}
```

代价：没有按子命令的鉴权、没有统一的错误码（只有 OK / BAD_PARAM）。需要细分时用 8.1。

### 8.3 方式三：新增命令组（VND，GRP=7）

适合一整类私有功能。以 VND 为例：

**① 新文件 `clp_vnd.c`**

```c
#include "clp.h"
#include "clp_hal.h"

enum { VND_HELLO = 0, VND_FOO = 1 };

static int h_hello(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{ CLP_UNUSED(c); CLP_UNUSED(q); r->d[0] = 0x42; r->len = 1; return ST_OK; }

const clp_cmd_t clp_tbl_vnd[32] = {
    [VND_HELLO] = { h_hello, 0 },
    [VND_FOO]   = { 0, 0 },          /* fn 为 0 的槽位 = UNSUPPORTED */
};
```

**② 在 `clp_core.c` 注册**（带功能开关，关闭时不占空间）。只改两处：加 `extern` 声明，并把 `g_tbl` 末尾的 `0, 0` 改成 `0, clp_tbl_vnd`（第 6 槽保留，第 7 槽是 VND）：

```c
#if CLP_F_VND
extern const clp_cmd_t clp_tbl_vnd[32];
#endif

static const clp_cmd_t *const g_tbl[8] = {
    /* 0..5 保持原样 ... */
    0,                                 /* 6 RSV */
#if CLP_F_VND
    clp_tbl_vnd                        /* 7 VND */
#else
    0
#endif
};
```

**③ `clp_conf.h` 加开关** `#define CLP_F_VND 1`，**④ `clp_sys.c` 的 `caps()` 里分配一个 CAPS 位**，**⑤ 把新文件加入工程**。

### 8.4 方式四：新增事件

事件无需注册，直接发送（主循环上下文，**不要在中断里调用**）：

```c
#include "clp_app.h"

enum { EVT_VND_SWITCH_CHANGED = 0 };

void app_on_switch_changed(uint8_t state)
{
    /* 事件必须显式指定链路：CLP_APP_LINK_USB / BLE / MESH */
    clp_app_send_event(CLP_APP_LINK_USB, G_VND, EVT_VND_SWITCH_CHANGED, &state, 1);
}
```

事件 ID 在 `clp.h` 里按组登记，并更新 [第 4 节](#4-事件)。主机需要实现"忽略不认识的事件"。若事件由中断触发，在中断里置标志，到主循环再发。

### 8.5 方式五：新增可配置参数

不改协议栈，在 `clp_app_init()` 之后通过 `clp_app_ctx()` 注册一张参数表。`ID` 用 `0x0100~0x1FFF`：

```c
static uint8_t  g_default_channel;
static uint16_t g_debounce_ms;

static const clp_param_def_t k_my_params[] = {
    /*  PARAM_ID          最大长度 偏移  变量地址          默认值  默认字符串 */
    { PID(0, 0x0100),     0,       0,   &g_default_channel,  1,     0 },   /* U8  → 线路 ID 0x0100 */
    { PID(1, 0x0101),     0,       0,   &g_debounce_ms,    500,     0 },   /* U16 → 线路 ID 0x4101 */
};

/* 在 clp_app_init() 之后调用 */
void app_clp_params_init(void)
{
    clp_param_register_user(clp_app_ctx(), k_my_params, 2);   /* 注册后自动加载已保存的值 */
}
```

主机用 `CFG.GET/SET/SAVE` 读写，应用直接读变量。限制：全部参数序列化后不超过 `CLP_CFG_STORE_MAX`（128B，内置约占 40B）；超出返回 `NO_MEM`，调大该宏即可（页大小 256B 为硬上限）。

### 8.6 新协议检查清单

- [ ] 命令号在 `clp.h` 里登记，**没有改动已有编号**
- [ ] 处理函数先校验 `q->len`（`LEN_ERR`）再校验取值（`BAD_PARAM`）
- [ ] 应答数据 ≤ `CLP_RSP_MAX`
- [ ] 危险操作加 `CMDF_AUTH`
- [ ] 需要"先应答再执行"的用 `clp_defer` + `FL_DEFERRED`
- [ ] 新硬件能力走 `clp_hal_xxx` + `CLP_F_xxx` 开关，关闭时有 inline 桩
- [ ] 新功能在 `caps()` 里分配了能力位（或明确不需要）
- [ ] `test/test_host.c` 增加用例并通过
- [ ] 本文档更新；`PROTO_VER` 的 MINOR 加 1（见第 9 节）
- [ ] 在 `-Os` 下确认 Flash 增量可接受

---

## 9. 兼容性与版本规则

| 规则 | 说明 |
|---|---|
| 新增 = 兼容 | 新增命令、事件、参数、能力位、INFO 字段不破坏旧主机；旧固件收到新命令返回 `UNSUPPORTED`，主机据此探测 |
| 不改编号 | 已发布的命令号、字段顺序、位含义永不修改，废弃的编号保留（如 `SYS.ENTER_BL`） |
| 版本号 | 新增特性：`MINOR + 1`；不兼容改动（帧格式、已有字段含义）：`MAJOR + 1` |
| 特性探测 | 优先看 `PING` 的 `CAPS`，其次看版本号，最后才试探命令 |
| 主机容错 | 主机必须忽略不认识的事件；解析 `GET_INFO` 必须依据 `MASK_ACK` 而不是请求的 `MASK` |
| 状态码 | STATUS 只有 4 位，`13~15` 是仅剩的空位，尽量用现有码 + 返回数据里附加细节 |
| 变更日志 | 每次改协议在本文档末尾追加一行 |

### 变更日志

| 版本 | 变更 |
|---|---|
| 1.0 | 初版：SYS/INFO/OTA/CFG/USER/DBG；OTA 复用 WCH IAP（ImageB 暂存，无断点续传） |
| 1.0（修订） | 认证加固：nonce 经 SHA-256 混合生成并在使用后擦除；锁定期内 AUTH_RESP 一律 BUSY；失败不撤销已有会话；`DBG.READ_MEM` 读 Flash 需认证 |
| 1.0（多链路） | USB/BLE/Mesh 链路状态独立；应答/事件按链路发送；认证、去重、max_payload 隔离；OTA 由发起链路独占；BOOT 改为各链路首帧上报；移除 BLE 单包强制重置 RX |

---

## 10. 代码结构与测试

| 文件 | 作用 |
|---|---|
| `clp_conf.h` | **配置**：功能开关、缓冲、版本、Flash 布局 |
| `clp.h` | 公共定义：位域宏、命令号、状态码、结构、API |
| `clp_hal.h` / `clp_hal_ch58x.c` | 硬件抽象（直接函数调用，无回调表） |
| `clp_app.c/.h` | USB CDC 胶水：读取、发送、实例、访问器 |
| `clp_core.c` | 接收状态机、重同步、发送分片、去重、重组、分发、延迟动作 |
| `clp_crc.c` / `clp_auth.c` | CRC16/CRC32、SHA-256/HMAC、认证命令 |
| `clp_sys.c` `clp_info.c` `clp_ota.c` `clp_param.c` `clp_user.c` `clp_dbg.c` | 各命令组 |
| `test/test_host.c` | 主机自测（内存模拟 Flash / DataFlash） |

**运行主机测试**（Linux / WSL / MSYS2）：

```sh
cd drivers/clp/test
gcc -std=gnu11 -Wall -Wextra -O1 -fsanitize=address,undefined -DCLP_F_RX_FRAG=1 -I.. \
    test_host.c ../clp_core.c ../clp_crc.c ../clp_auth.c ../clp_sys.c ../clp_info.c \
    ../clp_ota.c ../clp_param.c ../clp_user.c ../clp_dbg.c -o t && ./t
```

覆盖：CRC/SHA/HMAC 向量、重同步、同 SEQ 去重、认证保护、延迟重启、请求重组与应答分片、USER.RAW、OTA 全流程（缺块、重复块、中断后整包重传、尾部擦除、IAP 标志）、CFG 设置/保存/重启保持。
