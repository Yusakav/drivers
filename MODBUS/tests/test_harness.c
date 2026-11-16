/**
* @file test_harness.c
* @brief 单元测试公共脚手架的实现
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应头文件：test_harness.h
*
* 本文件实现：
*   - 从站装配（固定测试配置）与替身复位
*   - 注入整帧 + 推进时基直到判帧、响应入队、发送完成
*   - 响应逐字节比对与异常响应断言
*/
#include "test_harness.h"

#include "test_util.h"

#include <stdio.h>
#include <string.h>

modbus_rtu_slave_t g_slave;

/**
 * @brief  装配从站并复位替身
 * @return modbus_rtu_init 的返回值
 */
int test_harness_init(uint16_t unit_addr, uint16_t listen_mode, uint16_t diag_enable)
{
    modbus_rtu_config_t config;
    int result;

    memset(&config, 0, sizeof(config));
    config.unit_addr = unit_addr;
    config.baud = TEST_BAUD;
    config.listen_mode = listen_mode;
    config.broadcast_enable = 1U;
    config.diag_enable = diag_enable;
    config.report_server_id = 0x42U;

    test_port_double_reset();
    g_test_port.now_us = 1000U; /* 从非 0 起，避免与"未移植时基恒 0"混淆 */
    result = modbus_rtu_init(&g_slave, &config);
    test_harness_clean_state();
    return result;
}

/**
 * @brief  复位替身但保留从站配置
 */
void test_harness_reset_port(void)
{
    uint32_t now = g_test_port.now_us;
    test_port_double_reset();
    g_test_port.now_us = now;
}

/**
 * @brief  注入一帧并推进到发送完成
 * @return 1 = 已发送完毕；0 = 超时仍在发送
 */
int test_harness_feed(const uint8_t *adu, uint16_t length, uint16_t max_polls)
{
    uint16_t step;

    test_harness_clean_state();
    (void)test_port_double_inject(adu, length);

    /* 阶段 1：一路推进到"RX 已取空 + 无残留帧 + 无待发/在发"的稳定态 */
    for (step = 0U; step < max_polls; ++step)
    {
        g_test_port.now_us += TEST_STEP_US;
        (void)modbus_rtu_poll(&g_slave, g_test_port.now_us);
        if ((g_test_port.rx_head == g_test_port.rx_tail) && (g_slave.frame_len == 0U) &&
            (g_slave.state.tx_pending == 0U) && (g_slave.state.tx_active == 0U) && (step > 3U))
        {
            break;
        }
    }

    /* 阶段 2：等发送窗口走完（仅当 port 报告可完成时） */
    for (step = 0U; (step < 2000U) && (modbus_rtu_busy(&g_slave) != 0U); ++step)
    {
        if (g_test_port.tx_done_ready == 0U)
        {
            break; /* 用例故意让 port 卡住：交给用例自己控制 */
        }
        g_test_port.now_us += TEST_STEP_US;
        (void)modbus_rtu_poll(&g_slave, g_test_port.now_us);
    }
    return (modbus_rtu_busy(&g_slave) == 0U) ? 1 : 0;
}

void test_harness_clean_state(void)
{
    uint8_t discard[32];

    while (g_test_port.rx_head != g_test_port.rx_tail)
    {
        (void)modbus_rtu_port_rx(discard, (uint16_t)sizeof(discard));
    }
    g_slave.frame_len = 0U;
}

/**
 * @brief  只推进时基并 poll
 * @return modbus_rtu_poll 的返回值
 */
int test_harness_idle(uint16_t steps)
{
    uint16_t step;
    int last = MODBUS_RTU_OK;

    for (step = 0U; step < steps; ++step)
    {
        g_test_port.now_us += TEST_STEP_US;
        last = modbus_rtu_poll(&g_slave, g_test_port.now_us);
    }
    return last;
}

/**
 * @brief  断言最近一帧响应逐字节等于期望
 * @param what  用例描述
 * @param expected  期望 ADU
 * @param length  期望字节数
 */
void test_harness_expect_tx(const char *what, const uint8_t *expected, uint16_t length)
{
    const uint8_t *actual = test_port_double_last_tx();
    uint16_t actual_len = test_port_double_last_tx_len();
    uint16_t index;

    if ((actual == NULL) || (actual_len != length))
    {
        printf("  FAIL %s: actual_len=%u expected_len=%u captured_frames=%u\n", what, (unsigned)actual_len,
               (unsigned)length, (unsigned)g_test_port.tx_count);
        if (actual != NULL)
        {
            printf("    actual  :");
            for (index = 0U; index < actual_len; ++index)
            {
                printf(" %02X", actual[index]);
            }
            printf("\n");
        }
        printf("    expected:");
        for (index = 0U; index < length; ++index)
        {
            printf(" %02X", expected[index]);
        }
        printf("\n");
        ++g_test_failed;
        return;
    }
    for (index = 0U; index < length; ++index)
    {
        if (actual[index] != expected[index])
        {
            printf("  FAIL %s: byte[%u] actual=0x%02X expected=0x%02X\n", what, (unsigned)index, actual[index],
                   expected[index]);
            ++g_test_failed;
            return;
        }
    }
    ++g_test_passed;
}

/**
 * @brief  构造异常响应并断言
 * @param what  用例描述
 * @param unit_addr  单元地址
 * @param function  原功能码
 * @param exception  异常码
 */
void test_harness_expect_exception(const char *what, uint8_t unit_addr, uint8_t function, uint8_t exception)
{
    uint8_t expected[5];

    expected[0] = unit_addr;
    expected[1] = (uint8_t)(function | 0x80U);
    expected[2] = exception;
    (void)test_port_double_append_crc(expected, 3U);
    test_harness_expect_tx(what, expected, 5U);
}

/**
 * @brief  断言请求未产生响应
 * @param what  用例描述
 * @param tx_count_before  调用前已捕获的帧数
 */
void test_harness_expect_no_response(const char *what, uint16_t tx_count_before)
{
    TEST_EQ(what, g_test_port.tx_count, tx_count_before);
}

/* ===== 可复用应用钩子替身 ===== */

/** 最近一次写调用捕获的目标地址（测试观测点） */
static uint16_t g_capture_start;
/** 最近一次写调用捕获的数量（测试观测点） */
static uint16_t g_capture_quantity;

/** @brief 读取最近一次写调用捕获的目标与数量 */
void test_hook_write_regs_capture(uint16_t *start, uint16_t *quantity)
{
    if (start != NULL)
    {
        *start = g_capture_start;
    }
    if (quantity != NULL)
    {
        *quantity = g_capture_quantity;
    }
}

/** @brief 写寄存器钩子替身：记录参数并返回成功 */
uint8_t test_hook_write_regs(uint16_t start, uint16_t quantity, const uint16_t *in_regs)
{
    (void)in_regs;
    g_capture_start = start;
    g_capture_quantity = quantity;
    return MODBUS_RTU_EXC_OK;
}

/** @brief 读取最近一次写线圈调用捕获的目标与数量 */
void test_hook_write_coils_capture(uint16_t *start, uint16_t *quantity)
{
    test_hook_write_regs_capture(start, quantity);
}

/** @brief 写线圈钩子替身：记录参数并返回成功 */
uint8_t test_hook_write_coils(uint16_t start, uint16_t quantity, const uint8_t *in_bits)
{
    (void)in_bits;
    g_capture_start = start;
    g_capture_quantity = quantity;
    return MODBUS_RTU_EXC_OK;
}
