/**
* @file modbus_rtu_user.h
* @brief 应用回调契约（弱函数）：线圈/寄存器读写与事件通知
*
* 所属模块：Modbus RTU 从站驱动（应用接口层）
* 对应实现：无（由应用提供强符号）
* 依赖：modbus_rtu_def.h
*
* 内容/覆盖范围：
*   - 读线圈/离散输入（按位打包）
*   - 读保持/输入寄存器（按 16 位大端序填充）
*   - 写线圈（按位解包）
*   - 写保持寄存器
*   - 事件通知（异常、CRC 错、广播等）
*   - 自定义功能码扩展点（默认未编译）
*
* 使用约定：
*   1. 所有函数都不带上下文指针：应用用文件作用域静态量访问自身状态
*   2. 返回 MODBUS_RTU_EXC_OK(0) 表示受理；返回 0x01..0x0B 表示要回复的
*      异常码。驱动不猜测"部分成功"，应用要么整体受理要么整体拒绝
*   3. 未提供强符号时：读写类默认返回非法数据地址，事件类默认空操作，
*      即"寄存器区未实现"的安全默认
*   4. 位打包采用 Modbus 规范：每字节 D0 对应最小地址，最后一个字节
*      的未使用高位填充 0（驱动读取时按位数掩码，写入时按位数解包）
*/
#ifndef MODBUS_RTU_USER_H
#define MODBUS_RTU_USER_H

#include "modbus_rtu_def.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  读线圈或离散输入
 *
 * 应用按 Modbus 位打包规则把 quantity 个位写入 out_bits：
 *   out_bits[i / 8] 的 bit (i % 8) = 地址 (start + i) 的位值
 * 驱动会负责把末字节未使用的高位清零。
 *
 * @param start  起始地址（0-based）
 * @param quantity  读取位数（1..2000）
 * @param out_bits  输出缓冲（容量 = ceil(quantity / 8) 字节）
 * @return MODBUS_RTU_EXC_OK 受理；其他值为异常码
 */
uint8_t modbus_rtu_user_read_coils(uint16_t start, uint16_t quantity, uint8_t *out_bits);

/**
 * @brief  读保持寄存器或输入寄存器
 *
 * 应用按寄存器顺序写入 quantity 个 16 位值；驱动按 Modbus 大端序上线。
 *
 * @param start  起始寄存器地址（0-based）
 * @param quantity  读取寄存器数（1..125）
 * @param out_regs  输出缓冲（容量 = quantity 个 uint16_t）
 * @return MODBUS_RTU_EXC_OK 受理；其他值为异常码
 */
uint8_t modbus_rtu_user_read_registers(uint16_t start, uint16_t quantity, uint16_t *out_regs);

/**
 * @brief  写线圈
 *
 * 应用按 Modbus 位打包规则从 in_bits 解包 quantity 个位；
 * 末字节未使用的高位可能非 0，应用应按 quantity 掩码后使用。
 *
 * @param start  起始地址（0-based）
 * @param quantity  写入位数（1..1968）
 * @param in_bits  输入缓冲（容量 = ceil(quantity / 8) 字节）
 * @return MODBUS_RTU_EXC_OK 受理；其他值为异常码
 */
uint8_t modbus_rtu_user_write_coils(uint16_t start, uint16_t quantity, const uint8_t *in_bits);

/**
 * @brief  写保持寄存器
 *
 * 应用负责持久化（含 flash 等慢介质）；本函数在驱动中被同步调用，
 * 因此不应阻塞过久，必要时由应用把写请求入队后立即返回。
 *
 * @param start  起始寄存器地址（0-based）
 * @param quantity  写入寄存器数（1..123）
 * @param in_regs  输入缓冲（容量 = quantity 个 uint16_t，已按大端解码）
 * @return MODBUS_RTU_EXC_OK 受理；其他值为异常码
 */
uint8_t modbus_rtu_user_write_registers(uint16_t start, uint16_t quantity, const uint16_t *in_regs);

/**
 * @brief  事件通知（可选）
 *
 * 驱动在处理过程中把发生的事件按位图一次性上报（一次调用可能含多位）。
 * 未提供强符号时为空操作。不得在事件回调里调用 modbus_rtu_poll()。
 *
 * @param event  事件位图（见 modbus_rtu_event_bitmap_t）
 */
void modbus_rtu_user_event(struct modbus_rtu_event_bitmap_t event);

#if (MODBUS_RTU_CFG_CUSTOM_FC != 0)
/**
 * @brief  自定义功能码处理（仅 MODBUS_RTU_CFG_CUSTOM_FC != 0 时参与编译）
 *
 * 驱动遇到未内建支持的功能码时先把请求交给本函数。请求 PDU 位于
 * request[0] = 功能码、request[1..request_length-1] = 数据。
 *
 * @param request  请求 PDU（只读）
 * @param request_length  请求 PDU 字节数（≥ 1）
 * @param response  响应 PDU 输出缓冲（容量 = MODBUS_RTU_CFG_PDU_MAX）
 * @param response_length  输入：响应缓冲容量；输出：实际响应 PDU 字节数
 * @return ≥ 0 表示已处理（response_length 为响应长度）；
 *         < 0 表示未处理，驱动回复非法功能码异常
 */
int16_t modbus_rtu_user_custom(const uint8_t *request, uint16_t request_length, uint8_t *response,
                               uint16_t *response_length);
#endif

#ifdef __cplusplus
}
#endif

#endif /* MODBUS_RTU_USER_H */
