/**
* @file test_fc_regs.c
* @brief 寄存器类功能码与诊断功能码单元测试
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应被测代码：modbus_rtu.c 的 mb_handle_read_regs / mb_handle_write_reg /
*               mb_handle_write_regs / mb_handle_mask_write / 诊断处理
*
* 测试用例覆盖：
*   1. 0x03/0x04 读寄存器：大端序上线、异常路径、数量上限
*   2. 0x06 写单个寄存器：回显与应用受理
*   3. 0x10 写多个寄存器：一次原子调用、回显数量、字节数校验
*   4. 0x16 掩码写：(current AND and_mask) OR (or_mask AND NOT and_mask)
*   5. 0x07/0x08/0x11 诊断；关闭诊断开关时回复非法功能码
*   6. 未支持功能码 → 0x01
*/
#include "test_harness.h"
#include "test_util.h"

#include <string.h>

/** 读寄存器钩子观测点 */
static uint16_t g_rr_start;
static uint16_t g_rr_quantity;
/** 写寄存器钩子观测点 */
static uint16_t g_wr_start;
static uint16_t g_wr_quantity;
static uint16_t g_wr_values[8];

/** @brief 读寄存器钩子：addr(i) = start + i，便于逐字节核对大端序 */
static uint8_t hook_read_regs_sequence(uint16_t start, uint16_t quantity, uint16_t *out_regs)
{
    uint16_t index;

    g_rr_start = start;
    g_rr_quantity = quantity;
    for (index = 0U; index < quantity; ++index)
    {
        out_regs[index] = (uint16_t)(start + index);
    }
    return MODBUS_RTU_EXC_OK;
}

/** @brief 读寄存器钩子：返回非法地址 */
static uint8_t hook_read_regs_illegal(uint16_t start, uint16_t quantity, uint16_t *out_regs)
{
    (void)start;
    (void)quantity;
    (void)out_regs;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

/** @brief 写寄存器钩子：记录参数（一次调用即整批） */
static uint8_t hook_write_regs_capture(uint16_t start, uint16_t quantity, const uint16_t *in_regs)
{
    uint16_t index;

    g_wr_start = start;
    g_wr_quantity = quantity;
    memset(g_wr_values, 0, sizeof(g_wr_values));
    for (index = 0U; (index < quantity) && (index < 8U); ++index)
    {
        g_wr_values[index] = in_regs[index];
    }
    return MODBUS_RTU_EXC_OK;
}

/** 掩码写用例中的"当前寄存器值" */
static uint16_t g_mask_target;

/** @brief 掩码写钩子：读返回 g_mask_target */
static uint8_t hook_mask_read(uint16_t start, uint16_t quantity, uint16_t *out_regs)
{
    (void)start;
    (void)quantity;
    out_regs[0] = g_mask_target;
    return MODBUS_RTU_EXC_OK;
}

/** @brief 掩码写钩子：写记录结果 */
static uint8_t hook_mask_write(uint16_t start, uint16_t quantity, const uint16_t *in_regs)
{
    g_wr_start = start;
    g_wr_quantity = quantity;
    g_wr_values[0] = in_regs[0];
    return MODBUS_RTU_EXC_OK;
}

void test_fc_regs_run(void)
{
    uint8_t frame[64];
    uint8_t pdu[16];
    uint8_t expected[64];
    uint16_t length;

    TEST_GROUP("fc-regs");

    /* 1. 0x03 读 2 个寄存器：0x0010 → 0x0010, 0x0011（大端序） */
    {
        TEST_EQ("harness init", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_regs = hook_read_regs_sequence;
        pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
        pdu[1] = 0x00U;
        pdu[2] = 0x10U;
        pdu[3] = 0x00U;
        pdu[4] = 0x02U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc03", test_harness_feed(frame, length, 240U), 1);

        expected[0] = TEST_UNIT_ADDR;
        expected[1] = MODBUS_RTU_FC_READ_HOLDING;
        expected[2] = 0x04U; /* 字节数 = 2 × 2 */
        expected[3] = 0x00U;
        expected[4] = 0x10U;
        expected[5] = 0x00U;
        expected[6] = 0x11U;
        (void)test_port_double_append_crc(expected, 7U);
        test_harness_expect_tx("fc03 big-endian response", expected, 9U);
        TEST_EQ("fc03 start forwarded", g_rr_start, 0x0010U);
        TEST_EQ("fc03 quantity forwarded", g_rr_quantity, 2U);
    }

    /* 1b. 0x04 读输入寄存器 */
    {
        TEST_EQ("harness init fc04", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_regs = hook_read_regs_sequence;
        pdu[0] = MODBUS_RTU_FC_READ_INPUT;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x01U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc04", test_harness_feed(frame, length, 240U), 1);
        expected[0] = TEST_UNIT_ADDR;
        expected[1] = MODBUS_RTU_FC_READ_INPUT;
        expected[2] = 0x02U;
        expected[3] = 0x00U;
        expected[4] = 0x00U;
        (void)test_port_double_append_crc(expected, 5U);
        test_harness_expect_tx("fc04 response", expected, 7U);
    }

    /* 1c. 应用报非法地址 → 异常 0x02 */
    {
        TEST_EQ("harness init fc03 illegal", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_regs = hook_read_regs_illegal;
        pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x01U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc03 illegal", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc03 app illegal address", TEST_UNIT_ADDR, MODBUS_RTU_FC_READ_HOLDING,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_ADDRESS);
    }

    /* 1d. 数量超上限（126 > 125）→ 非法数据值 */
    {
        TEST_EQ("harness init fc03 over", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_regs = hook_read_regs_sequence;
        pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x7EU;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc03 over", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc03 quantity over max", TEST_UNIT_ADDR, MODBUS_RTU_FC_READ_HOLDING,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
    }

    /* 2. 0x06 写单个寄存器：回显 + 值转发 */
    {
        TEST_EQ("harness init fc06", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_write_regs = hook_write_regs_capture;
        pdu[0] = MODBUS_RTU_FC_WRITE_REGISTER;
        pdu[1] = 0x00U;
        pdu[2] = 0x20U;
        pdu[3] = 0xABU;
        pdu[4] = 0xCDU;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc06", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_tx("fc06 echo", frame, length);
        TEST_EQ("fc06 start", g_wr_start, 0x0020U);
        TEST_EQ("fc06 quantity", g_wr_quantity, 1U);
        TEST_EQ("fc06 value", g_wr_values[0], 0xABCDU);
    }

    /* 3. 0x10 写 3 个寄存器：一次原子调用 + 回显数量 */
    {
        TEST_EQ("harness init fc10", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_write_regs = hook_write_regs_capture;
        pdu[0] = MODBUS_RTU_FC_WRITE_REGISTERS;
        pdu[1] = 0x00U;
        pdu[2] = 0x40U;
        pdu[3] = 0x00U;
        pdu[4] = 0x03U;
        pdu[5] = 0x06U; /* 字节数 */
        pdu[6] = 0x11U;
        pdu[7] = 0x11U;
        pdu[8] = 0x22U;
        pdu[9] = 0x22U;
        pdu[10] = 0x33U;
        pdu[11] = 0x33U;
        length = test_port_double_build(frame, pdu, 12U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc10", test_harness_feed(frame, length, 240U), 1);

        expected[0] = TEST_UNIT_ADDR;
        expected[1] = MODBUS_RTU_FC_WRITE_REGISTERS;
        expected[2] = 0x00U;
        expected[3] = 0x40U;
        expected[4] = 0x00U;
        expected[5] = 0x03U;
        (void)test_port_double_append_crc(expected, 6U);
        test_harness_expect_tx("fc10 ack", expected, 8U);
        TEST_EQ("fc10 start", g_wr_start, 0x0040U);
        TEST_EQ("fc10 quantity", g_wr_quantity, 3U);
        TEST_EQ("fc10 value0", g_wr_values[0], 0x1111U);
        TEST_EQ("fc10 value1", g_wr_values[1], 0x2222U);
        TEST_EQ("fc10 value2", g_wr_values[2], 0x3333U);
    }

    /* 3b. 0x10 字节数与数量不符 → 非法数据值 */
    {
        TEST_EQ("harness init fc10 bad bytes", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U),
                MODBUS_RTU_OK);
        g_test_write_regs = hook_write_regs_capture;
        pdu[0] = MODBUS_RTU_FC_WRITE_REGISTERS;
        pdu[1] = 0x00U;
        pdu[2] = 0x40U;
        pdu[3] = 0x00U;
        pdu[4] = 0x02U;
        pdu[5] = 0x06U; /* 应为 0x04 */
        pdu[6] = 0x11U;
        pdu[7] = 0x11U;
        pdu[8] = 0x22U;
        pdu[9] = 0x22U;
        pdu[10] = 0x33U;
        pdu[11] = 0x33U;
        length = test_port_double_build(frame, pdu, 12U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc10 bad bytes", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc10 byte count mismatch", TEST_UNIT_ADDR, MODBUS_RTU_FC_WRITE_REGISTERS,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
    }

    /* 4. 0x16 掩码写：current=0x1234, and_mask=0x00FF, or_mask=0x00A5
     *    结果 = (0x1234 AND 0x00FF) | (0x00A5 AND NOT 0x00FF) = 0x00F5 */
    {
        TEST_EQ("harness init fc16", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_regs = hook_mask_read;
        g_test_write_regs = hook_mask_write;
        g_mask_target = 0x1234U;
        /* PDU = 功能码 + 寄存器地址(2) + AND(2) + OR(2) = 7 字节 */
        pdu[0] = MODBUS_RTU_FC_MASK_WRITE_REGISTER;
        pdu[1] = 0x00U; /* 寄存器地址高字节 */
        pdu[2] = 0x30U; /* 寄存器地址低字节 */
        pdu[3] = 0x00U; /* and_mask 高字节 */
        pdu[4] = 0xFFU; /* and_mask 低字节 */
        pdu[5] = 0x00U; /* or_mask 高字节 */
        pdu[6] = 0xA5U; /* or_mask 低字节 */
        length = test_port_double_build(frame, pdu, 7U, TEST_UNIT_ADDR); /* ADU = 1 + 7 + 2 = 10 */
        TEST_EQ("feed fc16", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_tx("fc16 echo", frame, length);
        TEST_EQ("fc16 result", g_wr_values[0],
                (unsigned)((g_mask_target & 0x00FFU) | (0x00A5U & (uint16_t)(~0x00FFU))));
        TEST_EQ("fc16 start", g_wr_start, 0x0030U);
    }

    /* 5. 诊断：0x07 / 0x08 / 0x11 */
    {
        TEST_EQ("harness init diag", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);

        /* 0x07 读异常状态 */
        pdu[0] = MODBUS_RTU_FC_READ_EXCEPTION;
        length = test_port_double_build(frame, pdu, 1U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc07", test_harness_feed(frame, length, 240U), 1);
        expected[0] = TEST_UNIT_ADDR;
        expected[1] = MODBUS_RTU_FC_READ_EXCEPTION;
        expected[2] = 0x00U;
        (void)test_port_double_append_crc(expected, 3U);
        test_harness_expect_tx("fc07 response", expected, 5U);

        /* 0x08 子功能 0000 回送查询数据 */
        pdu[0] = MODBUS_RTU_FC_DIAGNOSTICS;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x12U;
        pdu[4] = 0x34U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc08 echo", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_tx("fc08 echo", frame, length);

        /* 0x08 子功能 000B 返回总线消息计数（应 >= 3：此前已有若干合法帧） */
        pdu[0] = MODBUS_RTU_FC_DIAGNOSTICS;
        pdu[1] = 0x00U;
        pdu[2] = 0x0BU;
        pdu[3] = 0x00U;
        pdu[4] = 0x00U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc08 bus message", test_harness_feed(frame, length, 240U), 1);
        {
            const uint8_t *tx = test_port_double_last_tx();
            uint16_t count;
            TEST_TRUE("fc08 bus message response present", tx != NULL);
            count = (uint16_t)(((uint16_t)tx[4] << 8U) | (uint16_t)tx[5]);
            TEST_TRUE("fc08 bus message count >= 3", count >= 3U);
        }

        /* 0x08 子功能 000A 清空计数器 */
        pdu[2] = 0x0AU;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc08 clear", test_harness_feed(frame, length, 240U), 1);
        {
            struct modbus_rtu_counters_bitmap_t counters;
            TEST_EQ("counters after clear read", modbus_rtu_counters(&g_slave, &counters), MODBUS_RTU_OK);
            TEST_EQ("bus_message cleared", counters.bus_message, 0U);
            TEST_EQ("bus_crc_error cleared", counters.bus_crc_error, 0U);
            TEST_EQ("counters_cleared event", g_test_port.last_event.counters_cleared, 1U);
        }

        /* 0x08 不支持的子功能 → 非法功能码 */
        pdu[1] = 0x99U;
        pdu[2] = 0x99U;
        pdu[3] = 0x00U;
        pdu[4] = 0x00U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc08 bad sub", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc08 unsupported sub-function", TEST_UNIT_ADDR, MODBUS_RTU_FC_DIAGNOSTICS,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_FUNCTION);

        /* 0x11 报告服务器 ID：配置的 0x42 + 运行指示 0xFF */
        pdu[0] = MODBUS_RTU_FC_REPORT_SERVER_ID;
        length = test_port_double_build(frame, pdu, 1U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc11", test_harness_feed(frame, length, 240U), 1);
        expected[0] = TEST_UNIT_ADDR;
        expected[1] = MODBUS_RTU_FC_REPORT_SERVER_ID;
        expected[2] = 0x02U; /* 字节数 */
        expected[3] = 0x42U; /* 服务器 ID */
        expected[4] = 0xFFU; /* 运行指示 ON */
        (void)test_port_double_append_crc(expected, 5U);
        test_harness_expect_tx("fc11 response", expected, 7U);
    }

    /* 5b. 诊断关闭时 0x07 / 0x08 / 0x11 回复非法功能码 */
    {
        TEST_EQ("harness init diag off", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 0U), MODBUS_RTU_OK);
        pdu[0] = MODBUS_RTU_FC_DIAGNOSTICS;
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        pdu[3] = 0x00U;
        pdu[4] = 0x00U;
        length = test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
        TEST_EQ("feed fc08 diag off", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("fc08 disabled", TEST_UNIT_ADDR, MODBUS_RTU_FC_DIAGNOSTICS,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_FUNCTION);
    }

    /* 6. 未支持功能码 → 非法功能码，且上报 unsupported_fc 事件 */
    {
        TEST_EQ("harness init unknown fc", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        pdu[0] = 0x64U; /* 无此功能码 */
        pdu[1] = 0x00U;
        pdu[2] = 0x00U;
        length = test_port_double_build(frame, pdu, 3U, TEST_UNIT_ADDR);
        TEST_EQ("feed unknown fc", test_harness_feed(frame, length, 240U), 1);
        test_harness_expect_exception("unknown function code", TEST_UNIT_ADDR, 0x64U,
                                      (uint8_t)MODBUS_RTU_EXC_ILLEGAL_FUNCTION);
        TEST_EQ("unsupported_fc event", g_test_port.last_event.unsupported_fc, 1U);
        TEST_EQ("exception event", g_test_port.last_event.exception, 1U);
    }
}
