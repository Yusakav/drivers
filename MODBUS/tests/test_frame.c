/**
* @file test_frame.c
* @brief 帧边界、地址过滤、CRC 校验与静默判帧单元测试
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应被测代码：modbus_rtu.c 的收帧状态机与校验路径
*
* 测试用例覆盖：
*   1. 合法读请求被受理并应答
*   2. CRC 校验失败：静默丢弃 + 计数器，下一帧仍能正常同步
*   3. 单元地址不匹配：静默丢弃、不计数、不响应
*   4. 帧长不足 4：丢弃
*   5. 帧长/长度域不一致：回复非法数据值
*   6. 超长帧（超出 ADU 缓冲）：丢弃整帧并重新同步
*   7. 广播写请求：执行但不响应
*   8. listen_any 模式接收任意地址
*   9. 静默阈值未到不判帧
*/
#include "test_harness.h"
#include "test_util.h"

#include <string.h>

/** @brief 复位替身后的用例起点 */
static void case_begin(void)
{
    TEST_EQ("harness init", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
}

void test_frame_run(void)
{
    uint8_t frame[64];
    uint8_t pdu[8];
    uint16_t length;

    TEST_GROUP("frame");

    /* 1. 合法读请求 */
    {
        struct modbus_rtu_state_bitmap_t state;
        case_begin();
        pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x02U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed read-holding", test_harness_feed(frame, length, 240U), 1);
        TEST_EQ("one response", g_test_port.tx_count, 1U);
        TEST_EQ("frame_ok sticky", modbus_rtu_state(&g_slave, &state), MODBUS_RTU_OK);
        TEST_EQ("state.frame_ok", state.frame_ok, 1U);
    }

    /* 2. CRC 错误后仍能同步处理下一帧 */
    {
        struct modbus_rtu_counters_bitmap_t counters;
        case_begin();
        pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x02U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        frame[length - 1U] = (uint8_t)(frame[length - 1U] ^ 0xFFU); /* 破坏 CRC 高字节 */
        TEST_EQ("feed bad-crc", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_no_response("bad crc yields no response", 0U);

        /* 下一帧必须仍然被正常受理 */
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed good after bad", test_harness_feed(frame, length, 240U), 1);
        TEST_EQ("good frame answered", g_test_port.tx_count, 1U);
        TEST_EQ("counters read", modbus_rtu_counters(&g_slave, &counters), MODBUS_RTU_OK);
        TEST_EQ("bus_crc_error", counters.bus_crc_error, 1U);
    }

    /* 3. 地址不匹配：静默丢弃 */
    {
        case_begin();
        pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x02U;
        length = test_port_double_build(frame, pdu, 5U, 0x22U); /* 别的从站 */
        TEST_EQ("feed other-address", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_no_response("other address ignored", 0U);
    }

    /* 4. 帧长不足 4（地址 + 功能码 + CRC 才合法） */
    {
        struct modbus_rtu_state_bitmap_t state;
        case_begin();
        frame[0] = TEST_UNIT_ADDR;
        frame[1] = MODBUS_RTU_FC_READ_HOLDING;
        frame[2] = 0x00U;
        TEST_EQ("feed short", test_harness_feed(frame, 3U, 240U), 1);
        test_harness_expect_no_response("short frame dropped", 0U);
        TEST_EQ("state read", modbus_rtu_state(&g_slave, &state), MODBUS_RTU_OK);
        TEST_EQ("state.rx_dropped", state.rx_dropped, 1U);
    }

    /* 5. 读请求长度域非法（PDU 长度必须为 6） */
    {
        case_begin();
        pdu[0] = MODBUS_RTU_FC_READ_COILS;
        pdu[1] = 0x00U;
        pdu[2] = 0x10U;
        pdu[3] = 0x00U;
        pdu[4] = 0x00U; /* quantity = 0 */
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed quantity=0", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("quantity=0 illegal value", TEST_UNIT_ADDR, MODBUS_RTU_FC_READ_COILS,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
    }

    /* 6. 超长帧（> ADU 缓冲）被丢弃并重新同步 */
    {
        struct modbus_rtu_state_bitmap_t state;
        uint8_t flood[400];
        case_begin();
        memset(flood, 0xA5U, sizeof(flood));
        TEST_EQ("inject flood", test_port_double_inject(flood, (uint16_t)sizeof(flood)), (uint16_t)sizeof(flood));
        (void)test_harness_idle(60U);
        TEST_EQ("state read after flood", modbus_rtu_state(&g_slave, &state), MODBUS_RTU_OK);
        TEST_EQ("state.rx_dropped after flood", state.rx_dropped, 1U);
        TEST_EQ("drop_until_gap cleared after silence", state.drop_until_gap, 0U);

        /* 重新同步后仍能处理合法帧 */
        pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x01U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed after resync", test_harness_feed(frame, length, 240U), 1);
        TEST_EQ("response after resync", g_test_port.tx_count, 1U);
    }

    /* 7. 广播写请求：执行但不响应 */
    {
        uint16_t written_quantity = 0U;
        uint16_t written_start = 0U;
        case_begin();
        /* 钩子必须在 test_harness_init 之后再绑（init 会复位替身钩子） */
        g_test_write_regs = test_hook_write_regs;
        test_hook_write_regs_capture(&written_start, &written_quantity);
        pdu[0] = MODBUS_RTU_FC_WRITE_REGISTER;
        pdu[1] = 0x00U;
        pdu[2] = 0x10U;
        pdu[3] = 0x12U;
        pdu[4] = 0x34U;
        length = test_port_double_build(frame, pdu, 5U, 0x00U); /* 地址 0 = 广播 */
        TEST_EQ("feed broadcast write", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_no_response("broadcast write not answered", 0U);
        test_hook_write_regs_capture(&written_start, &written_quantity);
        TEST_EQ("broadcast write executed", written_quantity, 1U);
        TEST_EQ("broadcast write address", written_start, 0x0010U);
    }

    /* 8. listen_any 模式接收任意地址 */
    {
        case_begin();
        TEST_EQ("re-init listen-any", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_ANY, 1U), MODBUS_RTU_OK);
        pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x01U;
        length = test_port_double_build(frame, pdu, 5U, 0x55U);
        TEST_EQ("feed foreign addr in listen-any", test_harness_feed(frame, length, 240U), 1);
        TEST_EQ("listen-any answered foreign addr", g_test_port.tx_count, 1U);
    }

    /* 9. 静默阈值未到：不判帧、不应答 */
    {
        case_begin();
        pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x01U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        (void)test_port_double_inject(frame, length);
        (void)test_harness_idle(10U); /* 10 × 100µs = 1000µs < 1750µs */
        test_harness_expect_no_response("no answer before silence", 0U);
        (void)test_harness_idle(20U); /* 越过 1750µs 后判帧 */
        TEST_EQ("answered after silence", g_test_port.tx_count, 1U);
    }
}
