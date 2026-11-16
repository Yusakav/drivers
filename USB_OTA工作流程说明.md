# USB OTA 工作流程与调用说明

本文基于 CH582M 工程现有源码，说明 mesh_demo 的 USB OTA 接收、协议处理、Flash 写入和复位后的搬运。仅描述源码行为；设备实际烧录内容和硬件运行未验证。

## 1. 数据入口与调用链

应用 [app_main.c](../CH582M/apps/ble_mesh/mesh_demo/app/app_main.c) 的初始化调用 `usb_app_init()`。该函数初始化 USB，并在 `USB_CFG_TMOS` 启用时注册周期事件；事件调用 `usb_app_process()`。mesh_demo 的配置将 `USB_CDC_CLI` 和 `USB_CDC_OTA` 默认设为 TRUE，`USB_CFG_TMOS` 为 TRUE；具体编译宏可覆盖默认值。HID OTA 路径存在，但公共默认配置为关闭。

`usb_app_process()` 先执行 `usb_process()`；USB 未配置时清除 OTA 帧缓存并返回。已配置时按编译选项调用：

- CDC：`cdc_process()` → `usb_cdc_port_available(USB_OTA_CDC_PORT)` → `usb_cdc_port_read()` → 首字节为 OTA 命令时 `ota_app_process(buf, len, cdc_ota_write)`。响应经 `usb_cdc_port_write()` 发回。非 OTA 数据交给 `app_mesh_cli_process()`。默认端口为 0。
- HID：`hid_process()` → `usb_vendor_hid_available()` → `usb_vendor_hid_read()` → 首字节为 OTA 命令时 `ota_app_process(report, len, hid_ota_write)`；响应经 `usb_vendor_hid_write()` 发回。

入口文件：[usb_app.c](../CH582M/apps/ble_mesh/mesh_demo/app/usb/usb_app.c)、[config.h](../CH582M/apps/ble_mesh/mesh_demo/app/config.h)、[usb_config.h](../CH582M/config/usb_config.h)。

**分片限制：** `ota_app_process()` 虽然可以累积片段，但 USB 上层对每次读取都检查首字节是否为 `0xA0..0xA5`，没有根据已有缓存识别后续片段。因此若 64 字节帧被拆成多次读取，后续片段首字节通常不是命令，CDC 会被送往 CLI，HID 则不会交给 OTA；任意 USB 分片不能保证成功。CDC/HID 共用同一应用层帧缓存，也没有在此处按接口分离。

## 2. 整体流程

```mermaid
flowchart TD
    A[主机 USB CDC 或 HID] --> B[usb_app_process 读取并判断命令]
    B --> C[ota_app_process 缓存 64 字节]
    C --> D[ota_protocol_process 命令分派]
    D --> E[BEGIN 检查大小并擦除整个 B]
    E --> F[DATA 检查 CRC16 和连续偏移]
    F --> G[写入 B 更新 CRC32 和偏移]
    G --> F
    G --> H[FINISH 检查长度和 CRC32]
    H -->|通过| I[DataFlash 写 IAP 标志]
    I --> J[REBOOT 或之后由其他方式复位]
    J --> K[搬运程序读取标志]
    K -->|IAP| L[擦除 A 并将 B 复制到 A]
    L --> M[标记 A 擦除 B 并跳转 A]
```

应用层累积 64 字节后调用 `ota_protocol_process(s_ota_frame, 64, response, 8)`，清空帧缓存，再通过传入的回调发送响应。缓存超出 64 字节则清空并返回 0；无效参数或尚未凑够帧也返回 0。[ota_app.c](../CH582M/apps/ble_mesh/mesh_demo/app/ota/ota_app.c)

## 3. 主机操作和报文

源码自带 [fw_downloader_gui.py](../CH582M/tools/fw_downloader_gui.py)。它支持选择 CDC 或 HID、选择 BIN/HEX 固件，设置版本、板卡 ID、超时、重试和分块大小；CDC 需要 pyserial，HID 使用工具所需 USB 库和设备访问权限。运行前应根据脚本依赖和目标 USB 配置准备环境。

工具的升级顺序是 `HELLO → BEGIN → DATA × N → FINISH → REBOOT`；可选跳过复位，取消时发送 ABORT。它默认每块 48 字节，校验 ACK 偏移并按设置重试 DATA；进度按已确认偏移除以镜像长度计算。[工具升级实现](../CH582M/tools/fw_downloader_gui.py#L625)

请求由 [ota_protocol.h](../CH582M/board/ota/ota_protocol.h) 定义，整数小端。USB 应用入口要求每次完整请求总计 64 字节；未用字节填零。

| 命令 | 值 | 请求内容和设备操作 |
|---|---:|---|
| HELLO | A0 | 探测并返回当前偏移 |
| BEGIN | A1 | 字节 4、8、12、16 分别为 32 位 image_size、version、board_id、CRC32；检查大小和活动状态，擦除 B |
| DATA | A2 | 字节 4–7 为 offset，8 为有效长度，9–10 为 CRC16，11 起为 1–48 字节数据 |
| FINISH | A3 | 检查接收总长度和累计 CRC32，成功后写 IAP 标志 |
| REBOOT | A4 | 非活动状态下关闭中断并复位；正常情况下不返回 ACK |
| ABORT | A5 | 清除 RAM 传输状态，不擦除已写数据 |

每帧字节 0 是命令、1 是序号、2–3 保留。ACK 固定 8 字节：`E0, seq, status, error_code, current_offset[4]`；状态 0 表示成功，偏移为已接受字节数。非成功状态包括长度、偏移、CRC、Flash、镜像校验和状态错误。`FINISH` 成功仅表明接收数据校验通过且标志写入成功，不证明新固件已启动。

DATA 偏移必须等于设备期望偏移，4 字节对齐；除末包外长度也须 4 字节对齐。设备识别上一包相同的序号、偏移、长度和 CRC，并直接返回成功以支持重发。包 CRC16 为 CCITT，初值 `0xFFFF`、多项式 `0x1021`；镜像 CRC32 使用反射多项式 `0xEDB88320`。version 和 board_id 被保存并记录日志，此 USB 路径没有据此拒绝不兼容镜像。

## 4. 写入与安装

默认分区见 [ota_config.h](../CH582M/config/ota_config.h)：A 为 `0x1000..0x26FFF`，B 为 `0x27000..0x4CFFF`，各 152 KiB；搬运程序区为 `0x4D000..0x4DFFF`。mesh_demo 的 [Link.ld](../CH582M/apps/ble_mesh/mesh_demo/Linker/Link.ld) 将 APP 链接到 A。宏可被构建配置覆盖。

`ota_begin()` 调用 `FLASH_ROM_ERASE(OTA_IMAGE_B_ADDR, OTA_IMAGE_SIZE)` 并检查返回值。`ota_write_data(offset, data, length)` 使用 256 字节、4 字节对齐的 RAM 缓冲，尾部补 `0xFF`，以 `FLASH_ROM_WRITE(B + offset + done, buffer, write_length)` 写入；成功后累计输入数据 CRC32 并增加偏移。头文件规定 Flash ROM 擦除块 4 KiB，写入最小 4 字节。接收路径检查擦写返回值，但没有回读校验 Flash。[ota_protocol.c](../CH582M/board/ota/ota_protocol.c)

`ota_finish()` 检查接收长度及累计 CRC32，再调用 `ota_write_image_flag()`：擦除 DataFlash 的 256 字节页并写入 `03 FF FF FF`，两步均检查返回值。默认 DataFlash 偏移为 `0x7000`。CRC32 是对接收数据计算，不是 Flash 回读结果。

复位后，若设备实际运行 [boot_updater2/app_main.c](../CH582M/apps/bootloaders/boot_updater2/app/app_main.c)，其 `main()` 调用 `ReadImageFlag()` 和 `jump_APP()`：IAP 标志为 3 时，先擦除 A，按 1024 字节从 B 读出并写 A；然后 `SwitchImageFlag(IMAGE_A_FLAG)`、擦除 B、跳转 A。其他标志包括无效值最终也跳转 A。该搬运实现未检查擦写返回值或验证搬运结果；没有新 APP 健康确认和自动回退。搬运程序链接地址为 `0x4D000`，见 [move_iap.ld](../CH582M/apps/bootloaders/boot_updater2/Linker/move_iap.ld)。复位入口实际如何到达该程序及板上烧录版本尚未验证。

## 5. 异常与使用边界

- BEGIN 擦除失败、DATA 写失败或 CRC/偏移错误会返回错误；FINISH 长度或 CRC 不匹配不会设置 IAP 标志。
- USB 断开会清帧缓存，但协议传输状态在 RAM 中；复位后丢失，USB OTA 路径未实现跨复位续传。
- FINISH 写标志前将 active 清零；若标志写失败，再发 FINISH 会被当作非活动状态拒绝。
- 接收 B 时 A 不被该路径覆盖；安装时先擦除 A。搬运中掉电、标志页擦写中掉电或 Flash 操作失败可能导致 A 不完整，代码没有完整回退保护。具体断电结果尚未硬件验证。
- REBOOT 被活动传输状态拒绝；FINISH 成功后可发送 REBOOT，也可稍后由其他方式复位。不要把发送 REBOOT 或 GUI 显示完成理解为已验证新 APP 正常运行。

本文未修改源码或配置，未运行设备擦写、烧录、复位或硬件测试。
