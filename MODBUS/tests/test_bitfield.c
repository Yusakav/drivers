/**
* @file test_bitfield.c
* @brief 位域布局、编码与资源表征上界单元测试
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应被测代码：modbus_rtu_def.h / modbus_rtu.c 的位域装载
*
* 测试用例覆盖：
*   1. 状态/事件位图的位宽与整体宽度（一次清零、可按位判读）
*   2. 请求头位域对大端线路字节的解码
*   3. 资源表征位域（modbus_rtu_lines_t）各字段上界与语义
*   4. 诊断计数器位域字段位宽
*/
#include "test_harness.h"
#include "test_util.h"

#include <string.h>

void test_bitfield_run(void)
{
    TEST_GROUP("bitfield");

    /* 1. 位图宽度：16 位才能一次清零并按位判读 */
    TEST_EQ("state bitmap size", sizeof(struct modbus_rtu_state_bitmap_t), 2U);
    TEST_EQ("event bitmap size", sizeof(struct modbus_rtu_event_bitmap_t), 2U);
    TEST_EQ("counters bitmap size", sizeof(struct modbus_rtu_counters_bitmap_t), 8U);
    TEST_EQ("unit wire size", sizeof(struct modbus_rtu_unit_wire_t), 2U);
    TEST_EQ("head view size", sizeof(modbus_rtu_head_t), 8U);
    /* 上下文主体是 ADU 缓冲 + 少量标量：给出上界约束，防止无意膨胀 */
    TEST_TRUE("slave context stays within 320 bytes",
              sizeof(modbus_rtu_slave_t) <= 320U);
    TEST_TRUE("slave context holds the ADU buffer",
              sizeof(modbus_rtu_slave_t) >= (size_t)MODBUS_RTU_CFG_ADU_CAPACITY);

    /* 2. 位图可按位独立置位（不可越位影响相邻字段） */
    {
        struct modbus_rtu_state_bitmap_t state;
        memset(&state, 0, sizeof(state));
        state.tx_active = 1U;
        state.drop_until_gap = 1U;
        state.last_exception = 0x0BU;
        TEST_EQ("state.tx_active", state.tx_active, 1U);
        TEST_EQ("state.drop_until_gap", state.drop_until_gap, 1U);
        TEST_EQ("state.last_exception", state.last_exception, 0x0BU);
        TEST_EQ("state.broadcast untouched", state.broadcast, 0U);
        TEST_EQ("state raw word", *(const uint16_t *)(const void *)&state, 0xB802U);    }
    {
        struct modbus_rtu_event_bitmap_t event;
        memset(&event, 0, sizeof(event));
        event.frame_ok = 1U;
        event.counters_cleared = 1U;
        TEST_EQ("event raw word", *(const uint16_t *)(const void *)&event, 0x0081U);
    }

    /* 3. 请求头线路解码：01 03 00 10 00 04 的 6 个协议字节 */
    {
        uint8_t wire[8] = {0x01U, 0x03U, 0x00U, 0x10U, 0x00U, 0x04U, 0x00U, 0x00U};
        modbus_rtu_head_t head;
        memcpy(head.bytes, wire, sizeof(wire));
        TEST_EQ("head unit id", MODBUS_RTU_HEAD_UNIT_ID(&head), 0x01U);
        TEST_EQ("head function", MODBUS_RTU_HEAD_FUNCTION(&head), 0x03U);
        TEST_EQ("head start_addr big-endian", MODBUS_RTU_HEAD_START(&head), 0x0010U);
        TEST_EQ("head second big-endian", MODBUS_RTU_HEAD_SECOND(&head), 0x0004U);
    }
    {
        /* 诊断请求 08 00 0A 00 00：子功能码落在 start_addr 字段 */
        uint8_t wire[8] = {0x11U, 0x08U, 0x00U, 0x0AU, 0x00U, 0x00U, 0x00U, 0x00U};
        modbus_rtu_head_t head;
        memcpy(head.bytes, wire, sizeof(wire));
        TEST_EQ("diag sub-function", MODBUS_RTU_HEAD_START(&head), 0x000AU);
        TEST_EQ("diag unit", MODBUS_RTU_HEAD_UNIT_ID(&head), 0x11U);
    }

    /* 4. 资源表征位域：字段上界必须覆盖实际配置 */
    {
        struct modbus_rtu_lines_t lines;
        uint16_t frame_capacity = (uint16_t)MODBUS_RTU_CFG_ADU_CAPACITY;

        TEST_EQ("harness init", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        lines = g_slave.lines;
        TEST_EQ("lines.frame_buf", lines.frame_buf, frame_capacity);
        TEST_EQ("lines.head_bytes", lines.head_bytes, 2U);
        TEST_EQ("lines.tail_bytes", lines.tail_bytes, 2U);
        TEST_EQ("lines.pdu_max", lines.pdu_max, MODBUS_RTU_CFG_PDU_MAX);
        TEST_EQ("lines.unit_bits", lines.unit_bits, 5U);
        TEST_EQ("lines.port_flags", lines.port_flags, 0U);
        TEST_TRUE("lines.drain_us covers one max PDU at 115200", lines.drain_us >= 24000UL);
        TEST_TRUE("lines.drain_us fits 20-bit field", lines.drain_us <= 0xFFFFFUL);

        /* 上界自检：字段位宽能表达对应上限 */
        TEST_TRUE("frame_buf field holds ADU_MAX", MODBUS_RTU_CFG_ADU_MAX < (1UL << 9U));
        TEST_TRUE("pdu_max field holds PDU_MAX", MODBUS_RTU_CFG_PDU_MAX < (1UL << 11U));
    }

    /* 5. 诊断计数器位域字段位宽 */
    {
        struct modbus_rtu_counters_bitmap_t counters;
        TEST_EQ("harness init for counters", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        TEST_EQ("counters read", modbus_rtu_counters(&g_slave, &counters), MODBUS_RTU_OK);
        TEST_EQ("counters zeroed", *(const uint64_t *)(const void *)&counters, 0U);
    }
}
