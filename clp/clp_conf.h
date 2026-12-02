/* CLP 工程配置：功能开关 + 设备信息 + Flash 布局
 * 全部为编译期常量，未启用的功能不产生任何代码/RAM（没有回调表）。 */
#ifndef CLP_CONF_H
#define CLP_CONF_H

/* ---------------- 功能开关 (1=启用) ---------------- */
#ifndef CLP_F_OTA
#define CLP_F_OTA        1   /* OTA 升级（需要 CodeFlash 读/擦/写） */
#endif
#ifndef CLP_F_AUTH
#define CLP_F_AUTH       1   /* HMAC 认证（需要 rand + 密钥） */
#endif
#ifndef CLP_F_CFG
#define CLP_F_CFG        1   /* 参数配置，DataFlash 持久化 */
#endif
#ifndef CLP_F_DBG
#define CLP_F_DBG        1   /* ECHO/读写内存/日志/故障转储 */
#endif
#ifndef CLP_F_SLEEP
#define CLP_F_SLEEP      0   /* SYS.SLEEP */
#endif
#ifndef CLP_F_BAUD
#define CLP_F_BAUD       0   /* SYS.LINK_CFG 改波特率（USB 传输不需要） */
#endif
#ifndef CLP_F_RTC
#define CLP_F_RTC        0   /* SYS.TIME_SYNC 写硬件 RTC */
#endif
#ifndef CLP_F_VBAT
#define CLP_F_VBAT       0   /* INFO 电压/温度 */
#endif
#ifndef CLP_F_RESET_EXT
#define CLP_F_RESET_EXT  0   /* RESET 命令清 USER/CALIB/LOG/BLE_BOND（需 clp_hal_factory_reset） */
#endif
#ifndef CLP_F_GPIO
#define CLP_F_GPIO       0
#endif
#ifndef CLP_F_ADC
#define CLP_F_ADC        0
#endif
#ifndef CLP_F_PWM
#define CLP_F_PWM        0
#endif
#ifndef CLP_F_USER_RAW
#define CLP_F_USER_RAW   1   /* USER.RAW 透传到 clp_hal_user_raw，业务自定义命令入口 */
#endif
#ifndef CLP_F_RX_FRAG
#define CLP_F_RX_FRAG    0   /* 请求分片重组（省 CLP_REASM_MAX 字节 RAM） */
#endif
#ifndef CLP_F_TX_FLUSH
#define CLP_F_TX_FLUSH   0   /* 重启前等待发送完成（USB 通常不需要） */
#endif
#ifndef CLP_F_WDT_FEED
#define CLP_F_WDT_FEED   0   /* 长时间 Flash/CRC 操作中喂狗 */
#endif

/* ---------------- 缓冲大小 ---------------- */
#ifndef CLP_MAX_PAYLOAD
#define CLP_MAX_PAYLOAD  130u   /* USB: 128B 数据块 + 2B 块号；协议上限 238 */
#endif
#ifndef CLP_DEF_PAYLOAD
#define CLP_DEF_PAYLOAD  CLP_MAX_PAYLOAD
#endif
#ifndef CLP_RSP_MAX
#define CLP_RSP_MAX      96u    /* 单次应答数据上限（超过 max_payload 自动分片发送） */
#endif
#ifndef CLP_REASM_MAX
#define CLP_REASM_MAX    128u
#endif
#ifndef CLP_CFG_STORE_MAX
#define CLP_CFG_STORE_MAX 128u  /* CFG 参数序列化上限 */
#endif
#ifndef CLP_LINK_MAX
#define CLP_LINK_MAX     3u     /* USB / BLE / Mesh 三条链路，各自独立 RX、认证与分片状态 */
#endif

#define CLP_DEF_PAYLOAD_BLE 14u   /* BLE 默认 MTU 下；协商后用 clp_set_max_payload */

/* ---- 双通道（USB CDC + BLE 0xFFF0）传输参数 ---- */
#ifndef CLP_USB_PAYLOAD
#define CLP_USB_PAYLOAD  60u      /* USB: 帧最长 66B，clp_usb_send 按 64B 分包 */
#endif
#ifndef CLP_BLE_PAYLOAD
#define CLP_BLE_PAYLOAD  14u      /* BLE: MTU 23 时 6+14=20B，单包 notify 必成功 */
#endif
#ifndef CLP_MESH_PAYLOAD
#define CLP_MESH_PAYLOAD 14u      /* Mesh 厂商模型：默认按不可分段安全长度，可在协商后调用 clp_app_set_max_payload */
#endif
#ifndef CLP_USB_PACKET
#define CLP_USB_PACKET   64u      /* usb_cdc_port_write 单次上限 */
#endif

/* ---------------- 蜂鸣器外设扩展（GRP=4 USER, CMD 8~17）---------------- */
#ifndef CLP_F_BUZZER
#define CLP_F_BUZZER     0
#endif
#ifndef CLP_BUZ_MAX_NOTES
#define CLP_BUZ_MAX_NOTES 40u
#endif
#define CLP_BUZ_RECORD_MAX (4u + 3u * CLP_BUZ_MAX_NOTES)   /* 124B */
/* 旧版 128B 槽布局保留给仍使用旧协议实现的其他工程 */
#define CLP_BUZ_SLOT_BASE  0x7100u   /* DataFlash 覆盖槽区，止于 0x7900（SNV 0x7E00 之前） */
#define CLP_BUZ_SLOT_SIZE  128u
#define CLP_BUZ_SLOT_NUM   16u

/* 新版播放器：每条记录独占 256B 页，槽区仍为 0x7100~0x7900 */
#ifndef CLP_DF_BUZ_OFF
#define CLP_DF_BUZ_OFF     0x7100u
#endif
#ifndef CLP_BUZ_SLOTS
#define CLP_BUZ_SLOTS      8u
#endif

#if CLP_F_BUZZER && !CLP_F_CFG
#error "CLP_F_BUZZER requires CLP_F_CFG for DataFlash access"
#endif
#define CLP_BYTE_TIMEOUT_MS  20u    /* 帧内字节间隔超时，仅 UART 传输生效（USB/BLE 靠 CRC 重同步） */
#define CLP_AUTH_IDLE_MS     60000u
#define CLP_AUTH_MAX_FAIL    5u
#define CLP_AUTH_LOCK_MS     5000u
#define CLP_AUTH_KEY_LEN     32u
#define CLP_BAUD_REVERT_MS   3000u

/* ---------------- 设备信息（INFO 命令返回）---------------- */
#ifndef CLP_HW_VER
#define CLP_HW_VER      HW_VER(1,0,0)         /* HW_VER(1,0,0) */
#endif
#ifndef CLP_FW_VER
#define CLP_FW_VER      FW_VER(0,1,1)         /* FW_VER(0,1,0) = (1<<6)；按项目版本修改 */
#endif
#ifndef CLP_BL_VER
#define CLP_BL_VER      0x0000u
#endif
#ifndef CLP_BUILD_TIME
#define CLP_BUILD_TIME  0u              /* 可在编译选项里 -DCLP_BUILD_TIME=$(date +%s) */
#endif
#ifndef CLP_CODE_KB
#define CLP_CODE_KB     448u
#endif
#ifndef CLP_DATA_KB
#define CLP_DATA_KB     32u
#endif

/* ---------------- Flash 布局：复用工程现有 WCH IAP 方案 ----------------
 * JumpIAP(0x0,4K) | ImageA(0x1000,152K 运行) | ImageB(0x27000,152K 暂存) | IAP(0x4D000,4K) | LIB(0x4E000~)
 * CLP 只把固件收进 ImageB 并校验，ACTIVATE 写 ImageFlag=IMAGE_IAP_FLAG 后复位，由现有 JumpIAP/IAP 拷贝 B→A。
 * 以下数值必须与工程的 OTA_IMAGE_* 宏、链接脚本一致（hal 里有 _Static_assert 自动校验）。 */
#define CLP_FLASH_PAGE       4096u
#define CLP_APP_BASE         0x01000u   /* OTA_IMAGE_A_ADDR */
#define CLP_APP_SIZE         0x26000u
#define CLP_STAGE_BASE       0x27000u   /* OTA_IMAGE_B_ADDR */
#define CLP_STAGE_SIZE       0x26000u   /* OTA_IMAGE_SIZE，止于 0x4D000 */
#define CLP_DF_IAP_OFF       0x7000u    /* OTA_DATAFLASH_ADDR = 0x77000 - FLASH_ROM_MAX_SIZE */
#define CLP_FLASH_END        0x70000u   /* FLASH_ROM_MAX_SIZE；DBG 读内存白名单上界 */

/* ---------------- DataFlash（偏移从 0 起，擦除单位 256B）----------------
 *  0x0000~0x3000 Mesh NVS | 0x3000~0x7000 Mesh 模型存储 | 0x7000 OTA 标志页
 *  0x7E00 BLE SNV(256B)   | 0x7F00 ← CLP 参数页（本协议使用，1 页）            */
#define CLP_DF_PAGE          256u
#define CLP_DF_CFG_OFF       0x7F00u

#ifndef CLP_USB_PUMP
#define CLP_USB_PUMP     0u      /* 1=clp_app_poll() 自己调用 usb_cdc_read 取数据；0=由 usb_app.c 喂 clp_app_on_usb_rx */
#endif
#define CLP_USB_TX_TIMEOUT_MS 50u /* usb_cdc_write 持续写不进去的放弃时间（主机没开串口时不卡死） */

#define CLP_RAM_BASE         0x20000000u
#define CLP_RAM_SIZE         0x8000u

#endif
