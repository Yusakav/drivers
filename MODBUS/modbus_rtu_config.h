/**
* @file modbus_rtu_config.h
* @brief Modbus RTU 从站编译期配置（容量、时序、功能码裁剪）
*
* 所属模块：Modbus RTU 从站驱动（配置层，驱动内部头）
* 对应实现：modbus_rtu.c / modbus_rtu_crc.c
* 依赖：无（纯宏定义，可被编译参数 -D 提前覆盖）
*
* 内容/覆盖范围：
*   - 容量：最大单元地址、PDU/ADU 长度、接收缓冲下限建议值
*   - 时序：帧间静默时间 T3.5 默认值（单位 µs）
*   - 裁剪：各功能码组的开关宏
*
* 使用约定：
*   1. 所有宏均以 #ifndef 包裹，可在 CFLAGS 中提前定义覆盖默认值
*   2. T35_IDLE_US 默认 1750（≥19200bps 时规范固定值）；低于 19200bps 时
*      必须改为 ceil(3.5 × 11 / baud × 1e6) 并向上取整，否则会切分长帧
*   3. ADU_MAX 必须同时满足 port 侧接收环形缓冲 ≥ RX_BUF_MIN，否则会丢帧
*   4. 驱动不使用动态内存：所有缓冲都由 modbus_rtu_slave_t 静态持有
*/
#ifndef MODBUS_RTU_CONFIG_H
#define MODBUS_RTU_CONFIG_H

/* ===== 容量 ===== */

/** 最大合法单元地址（248..255 保留，0 为广播地址） */
#define MODBUS_RTU_CFG_UNIT_ADDR_MAX 247U

/** Modbus 协议规定的协议数据单元（PDU）最大长度（字节）：功能码 + 数据 */
#define MODBUS_RTU_CFG_PDU_MAX 253U

/** 应用数据单元（ADU）最大长度（字节）= 单元地址 + PDU + CRC16 */
#define MODBUS_RTU_CFG_ADU_MAX (MODBUS_RTU_CFG_PDU_MAX + 4U)

/** CRC 在 ADU 尾部占用的字节数 */
#define MODBUS_RTU_CFG_CRC_BYTES 2U

/**
 * 单元内单帧缓冲字节数（默认 260 = 257 向上取整到 4 字节对齐）。
 * 必须 ≥ ADU_MAX，否则 modbus_rtu_init 返回 ERR_BUFFER。
 */
#ifndef MODBUS_RTU_CFG_ADU_CAPACITY
#define MODBUS_RTU_CFG_ADU_CAPACITY 260U
#endif

/** 建议的 port 侧接收环形缓冲下限（字节）——低于此值长帧来不及被取走 */
#define MODBUS_RTU_CFG_RX_BUF_MIN (MODBUS_RTU_CFG_ADU_CAPACITY + 16U)

/* ===== 时序 ===== */

#ifndef MODBUS_RTU_CFG_T35_IDLE_US
#define MODBUS_RTU_CFG_T35_IDLE_US 1750UL
#endif

/** 传输一字节所需位数（8N1 起始位 + 8 数据位 + 停止位）= 11 */
#define MODBUS_RTU_CFG_BITS_PER_BYTE 11UL

/* ===== 功能码裁剪矩阵 ===== */

/** 1=编译进诊断类功能码 0x07 / 0x08 / 0x11 */
#ifndef MODBUS_RTU_CFG_DIAG_ENABLE
#define MODBUS_RTU_CFG_DIAG_ENABLE 1
#endif

/** 1=编译进掩码写功能码 0x16 */
#ifndef MODBUS_RTU_CFG_MASK_WRITE_ENABLE
#define MODBUS_RTU_CFG_MASK_WRITE_ENABLE 1
#endif

/**
 * 1=未知功能码先交给 modbus_rtu_user_custom() 处理，
 * 该函数返回负值时才回复非法功能码异常
 */
#ifndef MODBUS_RTU_CFG_CUSTOM_FC
#define MODBUS_RTU_CFG_CUSTOM_FC 0
#endif

/* ===== 配置合法性自查 ===== */

#if (MODBUS_RTU_CFG_ADU_CAPACITY < MODBUS_RTU_CFG_ADU_MAX)
#error "MODBUS_RTU_CFG_ADU_CAPACITY must be at least MODBUS_RTU_CFG_ADU_MAX"
#endif

#if (MODBUS_RTU_CFG_T35_IDLE_US == 0UL)
#error "MODBUS_RTU_CFG_T35_IDLE_US must be greater than zero"
#endif

#endif /* MODBUS_RTU_CONFIG_H */
