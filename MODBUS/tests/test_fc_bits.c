/**
* @file test_fc_bits.c
* @brief 位类功能码单元测试：0x01 / 0x02 / 0x05 / 0x0F
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应被测代码：modbus_rtu.c 的 mb_handle_read_bits / mb_handle_write_coil / mb_handle_write_coils
*
* 测试用例覆盖：
*   1. 0x01 读线圈：位打包、末字节高位清零、异常路径
*   2. 0x02 读离散输入
*   3. 0x05 写单个线圈：量值校验（非 0x00/0xFF 报非法数据值）
*   4. 0x0F 写多个线圈：字节数一致性、位解包、数量越界
*/
#include "test_harness.h"
#include "test_util.h"

#include <string.h>

/** 读位钩子观测点 */
static uint16_t g_rb_start;
static uint16_t g_rb_quantity;
/** 写位钩子观测点 */
static uint16_t g_wb_start;
static uint16_t g_wb_quantity;
static uint8_t g_wb_bits[8];

/** @brief 读位钩子：按"偶数位为 1"填充满足数量的位 */
static uint8_t hook_read_bits_even(uint16_t start, uint16_t quantity, uint8_t *out_bits)
{
    uint16_t index;
    uint16_t bytes = (uint16_t)((quantity + 7U) >> 3U);

    g_rb_start = start;
    g_rb_quantity = quantity;
    memset(out_bits, 0x00U, (size_t)bytes);
    for (index = 0U; index < quantity; index = (uint16_t)(index + 2U))
    {
        out_bits[index / 8U] = (uint8_t)(out_bits[index / 8U] | (uint8_t)(1U << (index % 8U)));
    }
    return MODBUS_RTU_EXC_OK;
}

/** @brief 读位钩子：返回非法地址 */
static uint8_t hook_read_bits_illegal(uint16_t start, uint16_t quantity, uint8_t *out_bits)
{
    (void)start;
    (void)quantity;
    (void)out_bits;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

/** @brief 写位钩子：记录地址、数量与位数据 */
static uint8_t hook_write_bits_capture(uint16_t start, uint16_t quantity, const uint8_t *in_bits)
{
    uint16_t bytes = (uint16_t)((quantity + 7U) >> 3U);

    g_wb_start = start;
    g_wb_quantity = quantity;
    memset(g_wb_bits, 0, sizeof(g_wb_bits));
    if (bytes > sizeof(g_wb_bits))
    {
        bytes = (uint16_t)sizeof(g_wb_bits);
    }
    memcpy(g_wb_bits, in_bits, (size_t)bytes);
    return MODBUS_RTU_EXC_OK;
}

void test_fc_bits_run(void)
{
    uint8_t frame[64];
    uint8_t pdu[16];
    uint8_t expected[32];
    uint16_t length;

    TEST_GROUP("fc-bits");

    /* 1. 0x01 读线圈：quantity=10 → 2 字节，末字节 bit2..7 必须为 0 */
    {
        TEST_EQ("harness init", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_coils = hook_read_bits_even;
        pdu[0] = MODBUS_RTU_FC_READ_COILS;
        pdu[1] = 0x00U;
        pdu[2] = 0x20U;
        pdu[3] = 0x00U;
        pdu[4] = 0x0AU;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc01", test_harness_feed(frame, length, 240U), 1);

        expected[0] = TEST_UNIT_ADDR;
        expected[1] = MODBUS_RTU_FC_READ_COILS;
        expected[2] = 0x02U;    /* 字节数 */
        expected[3] = 0x55U;    /* 位 0,2,4,6 */
        expected[4] = 0x01U;    /* 位 8（bit0），高位被掩码清除 */
        (void)test_port_double_append_crc(expected, 5U);
        test_harness_expect_tx("fc01 response", expected, 7U);
        TEST_EQ("read start address", g_rb_start, 0x0020U);
        TEST_EQ("read quantity", g_rb_quantity, 10U);
    }

    /* 2. 0x02 读离散输入：单字节内全置位（含末字节掩码） */
    {
        TEST_EQ("harness init fc02", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_coils = hook_read_bits_even;
        pdu[0] = MODBUS_RTU_FC_READ_DISCRETE;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x01U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc02", test_harness_feed(frame, length, 240U), 1);
        expected[0] = TEST_UNIT_ADDR;
        expected[1] = MODBUS_RTU_FC_READ_DISCRETE;
        expected[2] = 0x01U;
        expected[3] = 0x01U; /* 只有位 0 */
        (void)test_port_double_append_crc(expected, 4U);
        test_harness_expect_tx("fc02 response", expected, 6U);
    }

    /* 1b. 读位钩子报非法地址 → 异常 0x02 */
    {
        TEST_EQ("harness init fc01 illegal", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_coils = hook_read_bits_illegal;
        pdu[0] = MODBUS_RTU_FC_READ_COILS;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x01U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc01 illegal", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc01 app illegal address", TEST_UNIT_ADDR, MODBUS_RTU_FC_READ_COILS,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_ADDRESS);
    }

    /* 1c. 数量超过规范上限（0x07D1）→ 非法数据值 */
    {
        TEST_EQ("harness init fc01 over", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_coils = hook_read_bits_even;
        pdu[0] = MODBUS_RTU_FC_READ_COILS;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x07U;
        pdu[4] = 0xD1U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc01 over max", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc01 quantity over max", TEST_UNIT_ADDR, MODBUS_RTU_FC_READ_COILS,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
    }

    /* 3. 0x05 写单个线圈：0xFF00 = 闭合，响应与请求逐字节一致 */
    {
        TEST_EQ("harness init fc05", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_write_coils = hook_write_bits_capture;
        pdu[0] = MODBUS_RTU_FC_WRITE_COIL;
        pdu[1] = 0x00U;
        pdu[2] = 0x11U;
        pdu[3] = 0xFFU;
        pdu[4] = 0x00U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc05 on", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_tx("fc05 echo", frame, length);
        TEST_EQ("fc05 start", g_wb_start, 0x0011U);
        TEST_EQ("fc05 quantity", g_wb_quantity, 1U);
        TEST_EQ("fc05 bit value", g_wb_bits[0], 0x01U);
    }

    /* 3b. 0x05 量值非法（0x1234）→ 非法数据值，且不得调用应用 */
    {
        TEST_EQ("harness init fc05 bad", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_write_coils = hook_write_bits_capture;
        g_wb_quantity = 0xFFFFU;
        pdu[0] = MODBUS_RTU_FC_WRITE_COIL;
        pdu[1] = 0x00U;
        pdu[2] = 0x11U;
        pdu[3] = 0x12U;
        pdu[4] = 0x34U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc05 bad value", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc05 bad value", TEST_UNIT_ADDR, MODBUS_RTU_FC_WRITE_COIL,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        TEST_EQ("fc05 bad value not forwarded", g_wb_quantity, 0xFFFFU);
    }

    /* 4. 0x0F 写多个线圈：quantity=10 → 2 字节数据，位解包正确 */
    {
        TEST_EQ("harness init fc0f", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_write_coils = hook_write_bits_capture;
        pdu[0] = MODBUS_RTU_FC_WRITE_COILS;
        pdu[1] = 0x00U;
        pdu[2] = 0x30U;
        pdu[3] = 0x00U;
        pdu[4] = 0x0AU;
        pdu[5] = 0x02U; /* 字节数 */
        pdu[6] = 0x55U;
        pdu[7] = 0x01U; /* 末字节高位为噪声，驱动只按数量解包 */
        length = test_port_double_build(frame, pdu, 8U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc0f", test_harness_feed(frame, length, 240U), 1);
        expected[0] = TEST_UNIT_ADDR;
        expected[1] = MODBUS_RTU_FC_WRITE_COILS;
        expected[2] = 0x00U;
        expected[3] = 0x30U; /* 起始地址回显 */
        expected[4] = 0x00U;
        expected[5] = 0x0AU; /* 数量回显 */
        (void)test_port_double_append_crc(expected, 6U);
        test_harness_expect_tx("fc0f ack", expected, 8U);
        TEST_EQ("fc0f start", g_wb_start, 0x0030U);
        TEST_EQ("fc0f quantity", g_wb_quantity, 10U);
        TEST_EQ("fc0f byte0", g_wb_bits[0], 0x55U);
        TEST_EQ("fc0f byte1", g_wb_bits[1], 0x01U);
    }

    /* 4b. 0x0F 字节数与数量不符 → 非法数据值 */
    {
        TEST_EQ("harness init fc0f bad byte count", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U),
                MODBUS_RTU_OK);
        g_test_write_coils = hook_write_bits_capture;
        pdu[0] = MODBUS_RTU_FC_WRITE_COILS;
        pdu[1] = 0x00U;
        pdu[2] = 0x30U;
        pdu[3] = 0x00U;
        pdu[4] = 0x0AU;
        pdu[5] = 0x01U; /* 应为 0x02 */
        pdu[6] = 0x55U;
        length = test_port_double_build(frame, pdu, 7U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc0f bad byte count", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc0f byte count mismatch", TEST_UNIT_ADDR, MODBUS_RTU_FC_WRITE_COILS,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
    }

    /* 4c. 0x0F 数量超上限（0x07B1）→ 非法数据值 */
    {
        TEST_EQ("harness init fc0f over", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_write_coils = hook_write_bits_capture;
        pdu[0] = MODBUS_RTU_FC_WRITE_COILS;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x07U;
        pdu[4] = 0xB1U;
        pdu[5] = 0x01U;
        pdu[6] = 0x00U;
        length = test_port_double_build(frame, pdu, 7U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc0f over", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc0f quantity over max", TEST_UNIT_ADDR, MODBUS_RTU_FC_WRITE_COILS,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
    }
}
