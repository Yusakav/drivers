/**
* @file test_nonblock.c
* @brief 非阻塞发送状态机单元测试
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应被测代码：modbus_rtu.c 的 poll 阶段一/二（发送与完成判定）
*
* 测试用例覆盖：
*   1. port 报告"仍在发送"时响应只入队一次、不重复发送
*   2. 发送期间到达的字节被丢弃（收帧门控）
*   3. port 报告完成后恢复接收并正常处理下一帧
*   4. 保守发送时间窗未满时不得放行新帧
*   5. port 拒绝受理：不重试、置 tx_dropped
*   6. poll 不依赖时基推进即可把响应入队（证明不阻塞在 port 上）
*   7. 发送期间以 capacity=0 调用 port_rx（丢弃自回显）
*
* 说明：本文件的用例直接控制 port 替身与时钟，不经 test_harness_feed 的
* 自动等待，以便精确观察非阻塞边界。
*/
#include "test_harness.h"
#include "test_util.h"

#include <string.h>

/** @brief 构造一个读保持寄存器请求，返回 ADU 长度 */
static uint16_t build_read_request(uint8_t *frame, uint8_t quantity)
{
    uint8_t pdu[5];

    pdu[0] = MODBUS_RTU_FC_READ_HOLDING;
    pdu[1] = 0x00U;
    pdu[2] = 0x00U;
    pdu[3] = 0x00U;
    pdu[4] = quantity;
    return test_port_double_build(frame, pdu, 5U, TEST_UNIT_ADDR);
}

/** @brief 推进时钟并 poll，直到响应被 port 受理（最多 steps 次）；返回是否受理 */
static int poll_until_queued(uint16_t steps)
{
    uint16_t i;
    uint16_t before = g_test_port.tx_count;

    for (i = 0U; i < steps; ++i)
    {
        g_test_port.now_us += TEST_STEP_US;
        (void)modbus_rtu_poll(&g_slave, g_test_port.now_us);
        if (g_test_port.tx_count > before)
        {
            return 1;
        }
    }
    return 0;
}

/** @brief 读寄存器替身：返回 start + i，使读请求能得到正常响应 */
static uint8_t hook_read_regs(uint16_t start, uint16_t quantity, uint16_t *out_regs)
{
    uint16_t i;

    for (i = 0U; i < quantity; ++i)
    {
        out_regs[i] = (uint16_t)(start + i);
    }
    return MODBUS_RTU_EXC_OK;
}

/** @brief 按波特率估算发送窗口（与驱动同公式） */
static uint32_t drain_us(uint16_t length, uint32_t baud)
{
    uint32_t total = (uint32_t)length * MODBUS_RTU_CFG_BITS_PER_BYTE * 1000000UL;
    return (total + baud - 1UL) / baud;
}

void test_nonblock_run(void)
{
    uint8_t frame[64];
    uint16_t length;

    TEST_GROUP("nonblock");

    /* 1 + 2 + 7：发送未完成时只入队一次、忽略新字节、且用 capacity=0 排空回显 */
    {
        struct modbus_rtu_state_bitmap_t state;
        uint32_t echo_calls_before;

        TEST_EQ("harness init", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_regs = hook_read_regs;
        g_test_port.tx_done_ready = 0U; /* 模拟异步发送进行中 */

        length = build_read_request(frame, 1U);
        TEST_EQ("inject request", test_port_double_inject(frame, length), length);
        TEST_EQ("queued while port busy", poll_until_queued(240U), 1);
        TEST_EQ("response accepted once", g_test_port.tx_count, 1U);
        TEST_TRUE("busy while sending", modbus_rtu_busy(&g_slave) != 0U);

        /* 发送期间主机提前发下一帧：这些字节必须被丢弃，且以 capacity=0 排空 */
        echo_calls_before = g_test_port.rx_call_capacity_zero;
        length = build_read_request(frame, 1U);
        (void)test_port_double_inject(frame, length);
        (void)test_harness_idle(40U);
        TEST_EQ("no second response while busy", g_test_port.tx_count, 1U);
        TEST_TRUE("rx drained with capacity=0 while busy", g_test_port.rx_call_capacity_zero > echo_calls_before);
        TEST_EQ("state read while busy", modbus_rtu_state(&g_slave, &state), MODBUS_RTU_OK);
        TEST_EQ("state.tx_active while busy", state.tx_active, 1U);

        /* 3：发送完成后恢复接收，新帧可正常处理 */
        g_test_port.tx_done_ready = 1U;
        (void)test_harness_idle(60U);
        TEST_EQ("not busy after completion", modbus_rtu_busy(&g_slave), 0U);
        test_harness_clean_state(); /* 清掉发送期间被丢弃的残留字节 */
        length = build_read_request(frame, 1U);
        TEST_EQ("inject after completion", test_port_double_inject(frame, length), length);
        TEST_EQ("second response captured", poll_until_queued(240U), 1);
        TEST_EQ("tx count is two", g_test_port.tx_count, 2U);
    }

    /* 4：时间窗未满时即使 port 报告完成也不得放行新帧 */
    {
        uint32_t queued_at;

        TEST_EQ("harness init for window", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_regs = hook_read_regs;
        length = build_read_request(frame, 1U);
        TEST_EQ("inject for window", test_port_double_inject(frame, length), length);
        TEST_EQ("queued for window", poll_until_queued(240U), 1);
        queued_at = g_test_port.now_us;

        /* 窗口未满（同一时刻再 poll）→ 仍视为忙 */
        (void)modbus_rtu_poll(&g_slave, queued_at);
        TEST_EQ("still busy inside window", modbus_rtu_busy(&g_slave), 1U);

        /* 推进到窗口之外 → 放行 */
        (void)modbus_rtu_poll(&g_slave, queued_at + drain_us(g_test_port.tx_len[0], TEST_BAUD) + TEST_STEP_US);
        TEST_EQ("idle after window", modbus_rtu_busy(&g_slave), 0U);
    }

    /* 5：port 拒绝受理 → 丢弃且不重试 */
    {
        struct modbus_rtu_state_bitmap_t state;
        TEST_EQ("harness init for reject", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U), MODBUS_RTU_OK);
        g_test_read_regs = hook_read_regs;
        g_test_port.tx_accept = 0U;
        length = build_read_request(frame, 1U);
        TEST_EQ("inject rejected request", test_port_double_inject(frame, length), length);
        (void)test_harness_idle(40U);
        test_harness_expect_no_response("rejected tx not captured", 0U);
        TEST_EQ("state read after reject", modbus_rtu_state(&g_slave, &state), MODBUS_RTU_OK);
        TEST_EQ("state.tx_dropped", state.tx_dropped, 1U);
        TEST_EQ("tx_dropped not busy", modbus_rtu_busy(&g_slave), 0U);
        TEST_EQ("tx_dropped event recorded", g_test_port.last_event.tx_dropped, 1U);

        /* 恢复后应能正常服务 */
        g_test_port.tx_accept = 1U;
        length = build_read_request(frame, 1U);
        TEST_EQ("feed after reject recovery", test_harness_feed(frame, length, 240U), 1);
        TEST_EQ("recovered response", g_test_port.tx_count, 1U);
    }

    /* 6：判帧与发送都不依赖"时基继续推进"，且 poll 不会阻塞在 port 上 */
    {
        uint32_t t0;

        TEST_EQ("harness init for frozen clock", test_harness_init(TEST_UNIT_ADDR, MODBUS_RTU_LISTEN_OWN, 1U),
                MODBUS_RTU_OK);
        g_test_read_regs = hook_read_regs;
        length = build_read_request(frame, 1U);
        TEST_EQ("inject for frozen clock", test_port_double_inject(frame, length), length);

        /* 第 1 次 poll：取走字节并记录 last_byte，此刻静默间隔为 0 → 不判帧 */
        t0 = g_test_port.now_us + MODBUS_RTU_CFG_T35_IDLE_US;
        (void)modbus_rtu_poll(&g_slave, t0);
        TEST_EQ("bytes consumed", g_slave.frame_len, length);
        TEST_EQ("last_byte recorded at t0", g_slave.last_byte_us, t0);
        TEST_EQ("no response before the silence gap", g_test_port.tx_count, 0U);

        /* 同一时刻再 poll：仍不判帧，但 poll 正常返回（不阻塞在 port 上） */
        (void)modbus_rtu_poll(&g_slave, t0);
        TEST_EQ("still no response at the same instant", g_test_port.tx_count, 0U);

        /* 时间跨过静默阈值：判帧 + 组响应；同一时基再 poll 即交给 port */
        (void)modbus_rtu_poll(&g_slave, t0 + MODBUS_RTU_CFG_T35_IDLE_US);
        TEST_EQ("response built once the gap elapses", g_slave.state.tx_pending, 1U);
        TEST_EQ("not yet handed to port", g_test_port.tx_count, 0U);

        (void)modbus_rtu_poll(&g_slave, t0 + MODBUS_RTU_CFG_T35_IDLE_US);
        TEST_EQ("response queued on the next poll", g_test_port.tx_count, 1U);
        TEST_EQ("queued response is well formed", test_port_double_last_tx_len(), 7U);
    }

    /* 7：发送窗口公式自检（向上取整） */
    TEST_EQ("drain formula for 7 bytes at 115200", drain_us(7U, TEST_BAUD), 669U);
    TEST_EQ("drain formula for 8 bytes at 115200", drain_us(8U, TEST_BAUD), 764U);
}
