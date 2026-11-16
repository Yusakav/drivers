/**
* @file modbus_rtu_port.h
* @brief 平台适配层契约（弱函数）：时基、接收取数、非阻塞发送
*
* 所属模块：Modbus RTU 从站驱动（平台抽象层）
* 对应实现：无（由应用/板级或 MCU 适配文件提供强符号）
* 依赖：modbus_rtu_def.h
*
* 内容/覆盖范围：
*   - modbus_rtu_port_now_us    单调递增微秒时基
*   - modbus_rtu_port_rx        取走已收到的字节
*   - modbus_rtu_port_tx        入队一帧响应（禁止等待发完）
*   - modbus_rtu_port_tx_done   查询上一帧是否已全部移出
*   - modbus_rtu_port_tx_overflow 发送队列溢出通知（可选）
*
* 使用约定（移植三步）：
*   1. 实现 now_us + rx + tx（必须），其余可选
*   2. rx 背后的环形缓冲 ≥ MODBUS_RTU_CFG_RX_BUF_MIN，且主循环调用
*      modbus_rtu_poll 的间隔 ≤ MODBUS_RTU_CFG_T35_IDLE_US
*   3. tx 必须先入队/启动 DMA 再立即返回；RS-485 方向脚在 tx 内拉高、
*      在 tx_done 报告完成后释放，避免总线冲突
*
* 弱符号说明：
*   - 本头文件只声明；定义在 modbus_rtu.c 中并带 __attribute__((weak))，
*     因此应用提供同名强符号即可整体替换，无需任何函数指针表
*   - 定义 MODBUS_RTU_CONFIG_NO_WEAK 可让驱动不发出弱定义（供宿主机测试
*     或需要显式实现所有 port 函数的工程使用）
*   - 非 GNU/Clang 工具链下弱属性退化为普通定义，此时应用必须提供强符号
*/
#ifndef MODBUS_RTU_PORT_H
#define MODBUS_RTU_PORT_H

#include "modbus_rtu_def.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  读取单调递增的微秒时基
 *
 * 用于判定帧间静默（T3.5）与响应发送时间窗。允许回绕（uint32 溢出），
 * 驱动内部只做无符号差值比较。
 *
 * @return 微秒计数（同一实现内必须单调递增）
 */
uint32_t modbus_rtu_port_now_us(void);

/**
 * @brief  取走已接收的字节
 *
 * 把 port 侧环形缓冲中已有的字节拷入 dst，最多 capacity 个。
 * 允许返回 0（当前无数据）。一次调用返回多个字节是允许且推荐的，
 * 驱动会按 T3.5 静默间隔判断帧结束。
 *
 * **capacity == 0 特殊语义**：不拷贝，但必须**取走并丢弃全部可用字节**并
 * 返回丢弃数量。驱动在半双工发送期间用它排空自回显/提前到达的字节；若实现
 * 在 capacity==0 时"不做任何事"，那些字节会在发送完成后被当成新请求解析，
 * 造成重复响应。
 *
 * @param dst  目标缓冲（由驱动提供；capacity == 0 时可为 NULL）
 * @param capacity  本次最多拷入的字节数；0 = 仅丢弃全部可用字节
 * @return 实际取走（拷入或丢弃）的字节数（0..capacity；capacity==0 时为可用字节数）
 */
uint16_t modbus_rtu_port_rx(uint8_t *dst, uint16_t capacity);

/**
 * @brief  受理一帧待发送的响应（非阻塞）
 *
 * 实现必须立即返回：把 adu 拷入自己的发送环形缓冲或启动 DMA；不得在
 * 函数内自旋等待发送完成。半双工 RS-485 在此拉高发送使能。
 *
 * @param adu  完整 ADU（单元地址 + PDU + CRC16），调用后驱动可复用该缓冲
 * @param length  ADU 字节数（4..MODBUS_RTU_CFG_ADU_CAPACITY）
 * @return 1 = 已受理；0 = 拒绝（发送缓冲满/硬件忙），驱动将丢弃该响应
 */
uint8_t modbus_rtu_port_tx(const uint8_t *adu, uint16_t length);

/**
 * @brief  查询上一帧是否已全部移出
 *
 * 返回 1 表示发送移位寄存器已空（可释放 RS-485 方向、可接收下一帧）。
 * 驱动同时还会等待一个按波特率计算的保守时间窗，因此本函数即使恒返回 1
 * （例如 port 用阻塞发送实现）也不会破坏协议正确性。
 *
 * @return 1 = 空闲；0 = 仍在发送
 */
uint8_t modbus_rtu_port_tx_done(void);

/**
 * @brief  发送缓冲/队列溢出通知（可选，由 port 侧调用）
 *
 * 由 **port 在丢弃待发字节时**主动调用（不是驱动调用它），用于把"发送队列
 * 溢出"这件事暴露给应用做诊断；默认弱实现为空操作。
 */
void modbus_rtu_port_tx_overflow(void);

#ifdef __cplusplus
}
#endif

#endif /* MODBUS_RTU_PORT_H */
