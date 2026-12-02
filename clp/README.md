# CLP v1.0 —— CH58X 多链路通信协议栈（USB / BLE / Mesh）

放置位置：`D:\Project\drivers\clp\`

## 文档
**完整协议规范与「如何添加新协议」见 [docs/PROTOCOL.md](docs/PROTOCOL.md)**

## 文件
| 文件 | 作用 |
|---|---|
| clp_conf.h | **唯一需要改的配置**：功能开关、缓冲大小、设备版本、Flash 布局 |
| clp_hal.h | HAL 函数声明（直接调用，无回调表；未启用功能是 inline 桩，编译器整块优化掉） |
| clp_hal_ch58x.c | CH58X 实现（Flash/DataFlash/复位/UID/IAP 标志/认证/故障转储） |
| clp_app.c/.h | 胶水层：USB/BLE/Mesh 链路注册与发送分发；USB CDC 走 `clp_usb_send` |
| clp.h clp_core.c clp_crc.c | 帧收发、重同步、去重、分片、分发、CRC |
| clp_sys/info/ota/param/user/dbg.c | 各命令组；clp_auth.c = SHA256/HMAC + 认证 |
| test/test_host.c | 主机自测（模拟 Flash） |
| clp_buzzer_proto.c/.h | 蜂鸣器 CLP 协议（`USER_BUZ_*`，完成后回 `EVT_USER_BUZ_DONE`） |
| buzzer.c/.h + buzzer_hw_ch58x.c | 蜂鸣器播放器/音效库 + CH58X TMR 硬件适配（TMR/GPIO 由 `BUZZER_CFG_*` 决定） |

## 多链路接入（USB / BLE / Mesh）
```c
#include "clp_app.h"

clp_app_init();                              // 初始化一次
clp_app_set_ble_tx(ble_tx);                  // 注册 BLE 发送（USB 已内置）
clp_app_set_mesh_tx(mesh_tx);                // 注册 Mesh 发送
clp_app_on_usb_rx(buf, n);                   // 各链路收到字节时喂入
clp_app_on_ble_rx(buf, n);
clp_app_on_mesh_rx(buf, n);
clp_app_poll();                              // 主循环 / TMOS 周期调用
```
- 每条链路独立保存接收状态、去重、认证、发送序号和 `max_payload`；CFG/OTA/统计等设备资源共用。
- 链路 ID：`CLP_APP_LINK_USB` / `CLP_APP_LINK_BLE` / `CLP_APP_LINK_MESH`。
- 帧在所有链路上都按**字节流**解析，可跨多次读取；重同步由 SOF + CRC 完成。
- BOOT 事件在每条链路首次收到数据时发送，避免 USB 未枚举时阻塞初始化。
- OTA 由首次 `OTA_START` 的链路持有；其他链路发 `OTA_DATA/END/ACTIVATE` 返回 `BUSY`。
- USB 发送先写入 136B 待发缓冲，由 `clp_app_poll()` 持续搬运；上一帧未发完时丢弃新帧（由主机重试），不阻塞 TMOS。
- 若 `usb_app.c` 自己读 CDC，在 `clp_conf.h` 设 `CLP_USB_PUMP=0`，把字节交给 `clp_app_on_usb_rx()`。
- 不要在 USB/BLE 中断里执行 Flash 擦写类命令；统一在 `clp_app_poll()` 的主循环上下文处理。

## 蜂鸣器（CLP USER 组）
- 命令：`USER_BUZ_PLAY/STOP/TONE/STATUS/LIST/GET/SET/DEL/PREVIEW`（8~16），播放完成向原链路回 `EVT_USER_BUZ_DONE`（17）。
- 播放器 `buzzer.c` 与芯片无关；`buzzer.h` 是公共接口，`buzzer_hw_ch58x.c` 负责 TMR/GPIO/重映射，具体引脚和 TMR 由 `BUZZER_CFG_*` 决定。
- 记录存储在 DataFlash 0x7100 起 8 个 256B 槽；`CLP_F_BUZZER` 依赖 `CLP_F_CFG`。

## 存储布局
### CodeFlash（CH582M 448KB，FLASH_ROM_MAX_SIZE=0x70000）
| 地址 | 大小 | 内容 | 谁写 |
|---|---|---|---|
| 0x00000 | 4K | JumpIAP：上电判断 ImageFlag，跳 App 或 IAP | 烧录 |
| 0x01000 | 152K | **ImageA**：运行中的 mesh_switch 固件 | 烧录 / IAP 拷贝 |
| 0x27000 | 152K | **ImageB**：OTA 暂存区 | **CLP OTA_DATA** |
| 0x4D000 | 4K | IAP（move IAP）：把 B 拷贝到 A | 烧录 |
| 0x4E000 | 136K | LIB：BLE/Mesh 库 | 烧录 |

### DataFlash（32KB，偏移从 0 起，擦除单位 256B）
| 偏移 | 大小 | 使用者 | 说明 |
|---|---|---|---|
| 0x0000~0x3000 | 12K | Mesh 协议栈 NVS | 3 个 4K 扇区（MESH_CFG_NVS_ADDR_DEF=0）：配网、密钥、配置等 settings |
| 0x3000~0x7000 | 16K | 应用自定义 Mesh model store | 2 个 8K bank 轮换，≤32 个 key，值≤128B；本项目裁剪为 2 个 key |
| 0x7000~0x7100 | 256B | **OTA ImageFlag** | JumpIAP/IAP 上电读取；实际只有 4 字节 `{flag,FF,FF,FF}`；**CLP 在 OTA_ACTIVATE 时写** |
| 0x7100~0x7900 | 2K | **CLP 蜂鸣器记录** | 8 个 256B 槽（`CLP_DF_BUZ_OFF` / `CLP_BUZ_SLOTS`），仅 `CLP_F_BUZZER` 使用 |
| 0x7900~0x7E00 | 1.25K | 未见使用 | 空闲 |
| 0x7E00~0x7F00 | 256B | BLE 库 SNV | BLE_CFG_SNV_BLOCK=256 × NUM=1，通常存绑定信息 |
| **0x7F00~0x8000** | 256B | **CLP 参数页** | 新增，仅 CFG 启用时使用，`CLP_DF_CFG_OFF` |

### RAM（CLP 相关）
`clp_ctx_t` 约 1.1KB（含 `CLP_LINK_MAX=3` 条链路状态，每条链路 133B 接收缓冲）；另加 CFG 缓冲 128B、Flash 写入中转 128B、USB 待发缓冲 136B、蜂鸣器播放器约 165B，以及栈上临时缓冲（CRC 校验 128B、USB 读取 64B）。可用 `CLP_LINK_MAX` 和 `CLP_MAX_PAYLOAD` 裁剪。

## OTA 与你现有 IAP 方案的衔接
```
USB 主机 ──CLP──► App(ImageA 运行中) ──OTA_DATA──► ImageB 0x27000(152K)  惰性按页擦除
                                       OTA_END：整包 CRC32 → 通过后把 ImageB 尾部擦成 0xFF（等价于原 ota_begin 整区擦除的结果）
                                       OTA_ACTIVATE：写 DataFlash 0x7000 = {IMAGE_IAP_FLAG,FF,FF,FF} → 复位
JumpIAP(0x0) 读到标志 → IAP(0x4D000) 拷贝 B→A（现有逻辑）→ 启动新 App
```
- **无断点续传**：中断后重新 OTA_START，从头发送。
- 擦写只允许落在 ImageB 内；写 Flash 前经 4 字节对齐的中转缓冲（与原 `ota_write_data` 一致）。
- 与原 `ota_protocol_process` 共用 ImageB，**二选一使用，不要同时发起传输**。要复用原置标志函数：`-DCLP_IAP_COMMIT_FN=ota_protocol_request_iap_install`。
- 不含自带 Bootloader / Meta；`ENTER_BL`、`REBOOT` 模式 2 返回 UNSUPPORTED。
- 上传的 bin 必须是按 ImageA 地址(0x1000)链接的固件，且不超过 152KB。
- 原协议里的 `board_id` 校验本协议暂未包含；需要的话在 START 里加 4 字节并比较即可。

## 需要你核对的点
1. **DataFlash 擦除单位**按 256B（EEPROM_PAGE_SIZE）；0x7F00 若被占用，改 `CLP_DF_CFG_OFF` 或关闭 `CLP_F_CFG`。
2. **SDK API**：`GetMACAddress`、`R8_RESET_STATUS`/`RB_RESET_FLAG`、`R8_CHIP_ID`、`TMOS_GetSystemClock`、`tmos_rand` 按你的 SDK 版本核对（Flash/EEPROM/SYS_* 沿用了你现有代码里的调用）。
3. **clp_secret.h**：自己新建，定义 `const uint8_t CLP_SECRET_KEY[32]`；`tmos_rand` 不是密码学随机数，量产换熵源。
4. 若工程能看到 `OTA_IMAGE_B_ADDR` 等宏，HAL 末尾的 `_Static_assert` 会自动校验布局一致。

## 默认关闭的功能
请求分片重组、睡眠、改波特率、GPIO/ADC/PWM、电压温度、出厂清除扩展（改 clp_conf.h 即可开）。
