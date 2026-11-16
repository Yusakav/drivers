/**
* @file test_harness.h
* @brief 单元测试公共脚手架：从站装配、帧收发、响应断言
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应实现：test_harness.c
*
* 内容/覆盖范围：
*   - 从站实例与默认配置（地址 0x11、115200bps、广播与诊断开启）
*   - 发送一帧请求并推进时基，返回已捕获的响应
*   - 逐字节比对辅助与异常响应断言
*/
#ifndef TEST_HARNESS_H
#define TEST_HARNESS_H

#include "modbus_rtu.h"
#include "test_port_double.h"

#include <stdint.h>

/** @brief 测试用从站地址 */
#define TEST_UNIT_ADDR 0x11U

/** @brief 测试用波特率 */
#define TEST_BAUD 115200UL

/** @brief 默认每步推进的微秒数（需 > T3.5 静默阈值 1750） */
#define TEST_STEP_US 100U

/** @brief 从站实例（各测试用例通过 test_harness_init 复位） */
extern modbus_rtu_slave_t g_slave;

/**
 * @brief  装配从站并复位替身
 * @param unit_addr  从站地址
 * @param listen_mode  MODBUS_RTU_LISTEN_OWN / ANY
 * @param diag_enable  1 = 允许诊断功能码
 * @return modbus_rtu_init 的返回值
 */
int test_harness_init(uint16_t unit_addr, uint16_t listen_mode, uint16_t diag_enable);

/** @brief 复位替身但保留从站已初始化的配置 */
void test_harness_reset_port(void);

/**
 * @brief  清理跨用例的收发残留状态（排空替身 RX + 清空从站残留帧）
 *
 * 在注入新帧前调用，避免上一个用例的字节与本帧合并成超长帧。
 */
void test_harness_clean_state(void);

/**
 * @brief  注入一帧并推进到静默超时（触发判帧），最多再推进 max_polls 步让响应入队
 * @param adu  完整 ADU（含 CRC）
 * @param length  字节数
 * @param max_polls  判帧后额外的 poll 次数
 * @return 最后一步后 modbus_rtu_busy() 的相反值（1 = 已发送完毕）
 */
int test_harness_feed(const uint8_t *adu, uint16_t length, uint16_t max_polls);

/**
 * @brief  只推进时基并 poll（不发数据）
 * @param steps  步数
 * @return MODBUS_RTU_OK / 错误码
 */
int test_harness_idle(uint16_t steps);

/**
 * @brief  断言最近一帧响应逐字节等于期望
 * @param what  用例描述
 * @param expected  期望 ADU
 * @param length  期望字节数
 */
void test_harness_expect_tx(const char *what, const uint8_t *expected, uint16_t length);

/**
 * @brief  构造异常响应并断言
 * @param what  用例描述
 * @param unit_addr  单元地址
 * @param function  原功能码
 * @param exception  异常码
 */
void test_harness_expect_exception(const char *what, uint8_t unit_addr, uint8_t function, uint8_t exception);

/**
 * @brief  断言请求得到"无响应"（广播或非本机帧）
 * @param what  用例描述
 * @param tx_count_before  调用前已捕获的帧数
 */
void test_harness_expect_no_response(const char *what, uint16_t tx_count_before);

/* ===== 可复用应用钩子替身（供 test_frame / test_fc_* 重绑） ===== */

/** @brief 记录最近一次写寄存器调用的目标与数量 */
void test_hook_write_regs_capture(uint16_t *start, uint16_t *quantity);

/** @brief 写寄存器钩子替身：记录参数并返回成功 */
uint8_t test_hook_write_regs(uint16_t start, uint16_t quantity, const uint16_t *in_regs);

/** @brief 记录最近一次写线圈调用的目标与数量 */
void test_hook_write_coils_capture(uint16_t *start, uint16_t *quantity);

/** @brief 写线圈钩子替身：记录参数并返回成功 */
uint8_t test_hook_write_coils(uint16_t start, uint16_t quantity, const uint8_t *in_bits);

#endif /* TEST_HARNESS_H */
