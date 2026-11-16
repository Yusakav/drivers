/**
* @file modbus_rtu_crc.h
* @brief CRC-16/Modbus 校验接口（查表实现，可选逐位裁剪）
*
* 所属模块：Modbus RTU 从站驱动（校验层）
* 对应实现：modbus_rtu_crc.c
* 依赖：modbus_rtu_config.h
*
* 内容/覆盖范围：
*   - modbus_rtu_crc16()：整帧单趟 CRC 计算
*   - 表模式宏 MODBUS_RTU_CONFIG_CRC_USE_TABLE 的取值约定
*
* 使用约定：
*   1. 校验范围不含 CRC 本身；响应组帧时把原请求头一并算入，
*      因此整帧只过一次 CRC，无需为头部单独重算
*   2. 表模式 1 = 256 项查表（512 字节 flash，推荐）
*      表模式 2 = 256 项静态表（不外露符号，省链接符号空间）
*      表模式 0 = 逐位版（零表占用，约慢 8 倍）
*/
#ifndef MODBUS_RTU_CRC_H
#define MODBUS_RTU_CRC_H

#include "modbus_rtu_config.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 查表模式：1 = 内部 256 项静态查表（推荐）；0 = 逐位版（零表占用，约慢 8 倍） */
#ifndef MODBUS_RTU_CONFIG_CRC_USE_TABLE
#define MODBUS_RTU_CONFIG_CRC_USE_TABLE 1
#endif

/**
 * @brief  计算 CRC-16/Modbus（多项式 0xA001 反射，初值 0xFFFF）
 *
 * @param data  帧数据（必须非 NULL，length 必须 > 0）
 * @param length  参与校验的字节数
 * @return 16 位 CRC（低字节应在线路上先发）
 */
uint16_t modbus_rtu_crc16(const uint8_t *data, uint16_t length);

#ifdef __cplusplus
}
#endif

#endif /* MODBUS_RTU_CRC_H */
