/**
* @file test_port_double.c
* @brief port 层测试替身的强符号实现与帧构造辅助
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应头文件：test_port_double.h
*
* 本文件实现：
*   - modbus_rtu_port_* 全部强符号（编译时配合 -DMODBUS_RTU_CONFIG_NO_WEAK）
*   - modbus_rtu_user_* 的应用侧替身（寄存器读写在 test_fc_* 内按用例重绑）
*   - 接收注入 / 发送捕获 / CRC 补写 / ADU 构造
*
* 说明：
*   宿主机 MinGW-w64 的 GNU ld 无法跨目标文件解析弱定义，因此测试二进制
*   统一以 -DMODBUS_RTU_CONFIG_NO_WEAK 编译被测源码，由本文件提供全部强符号。
*/
#include "test_port_double.h"

#include "modbus_rtu_crc.h"

#include <stdio.h>
#include <string.h>

test_port_double_t g_test_port;

/* ===== 应用侧替身（经函数指针派发，默认行为：寄存器区未实现） ===== */

/**
 * @brief 默认应用钩子：一律返回非法数据地址
 * @return MODBUS_RTU_EXC_ILLEGAL_ADDRESS
 */
static uint8_t default_read_coils(uint16_t start, uint16_t quantity, uint8_t *out_bits)
{
    (void)start;
    (void)quantity;
    (void)out_bits;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

/** @brief 默认应用钩子：一律返回非法数据地址 */
static uint8_t default_read_regs(uint16_t start, uint16_t quantity, uint16_t *out_regs)
{
    (void)start;
    (void)quantity;
    (void)out_regs;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

/** @brief 默认应用钩子：一律返回非法数据地址 */
static uint8_t default_write_coils(uint16_t start, uint16_t quantity, const uint8_t *in_bits)
{
    (void)start;
    (void)quantity;
    (void)in_bits;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

/** @brief 默认应用钩子：一律返回非法数据地址 */
static uint8_t default_write_regs(uint16_t start, uint16_t quantity, const uint16_t *in_regs)
{
    (void)start;
    (void)quantity;
    (void)in_regs;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

test_user_read_coils_fn g_test_read_coils = default_read_coils;
test_user_read_regs_fn g_test_read_regs = default_read_regs;
test_user_write_coils_fn g_test_write_coils = default_write_coils;
test_user_write_regs_fn g_test_write_regs = default_write_regs;

/** @brief 应用读线圈钩子（强符号，派发到测试重绑的实现） */
uint8_t modbus_rtu_user_read_coils(uint16_t start, uint16_t quantity, uint8_t *out_bits)
{
    return g_test_read_coils(start, quantity, out_bits);
}

/** @brief 应用读寄存器钩子（强符号，派发到测试重绑的实现） */
uint8_t modbus_rtu_user_read_registers(uint16_t start, uint16_t quantity, uint16_t *out_regs)
{
    return g_test_read_regs(start, quantity, out_regs);
}

/** @brief 应用写线圈钩子（强符号，派发到测试重绑的实现） */
uint8_t modbus_rtu_user_write_coils(uint16_t start, uint16_t quantity, const uint8_t *in_bits)
{
    return g_test_write_coils(start, quantity, in_bits);
}

/** @brief 应用写寄存器钩子（强符号，派发到测试重绑的实现） */
uint8_t modbus_rtu_user_write_registers(uint16_t start, uint16_t quantity, const uint16_t *in_regs)
{
    return g_test_write_regs(start, quantity, in_regs);
}

/** @brief 事件钩子（强符号，记录事件位图供断言） */
void modbus_rtu_user_event(struct modbus_rtu_event_bitmap_t event)
{
    uint16_t bits = *(const uint16_t *)(const void *)&event;
    uint16_t *accumulated = (uint16_t *)(void *)&g_test_port.last_event;

    ++g_test_port.event_count;
    *accumulated = (uint16_t)(*accumulated | bits);
}

/* ===== port 层强符号 ===== */

uint32_t modbus_rtu_port_now_us(void)
{
    return g_test_port.now_us;
}

uint16_t modbus_rtu_port_rx(uint8_t *dst, uint16_t capacity)
{
    uint16_t taken = 0U;

    if (capacity == 0U)
    {
        /* 驱动契约：capacity == 0 表示取走并丢弃全部可用字节 */
        ++g_test_port.rx_call_capacity_zero;
        taken = (uint16_t)((g_test_port.rx_tail + TEST_PORT_RX_CAPACITY - g_test_port.rx_head) % TEST_PORT_RX_CAPACITY);
        g_test_port.rx_head = g_test_port.rx_tail;
        return taken;
    }
    while ((taken < capacity) && (g_test_port.rx_head != g_test_port.rx_tail))
    {
        dst[taken] = g_test_port.rx[g_test_port.rx_head];
        g_test_port.rx_head = (uint16_t)((g_test_port.rx_head + 1U) % TEST_PORT_RX_CAPACITY);
        ++taken;
    }
    return taken;
}

uint8_t modbus_rtu_port_tx(const uint8_t *adu, uint16_t length)
{
    if ((g_test_port.tx_accept == 0U) || (length > TEST_PORT_MAX_TX_LEN) ||
        (g_test_port.tx_count >= TEST_PORT_TX_SLOTS))
    {
        return 0U;
    }
    memcpy(g_test_port.tx[g_test_port.tx_count], adu, (size_t)length);
    g_test_port.tx_len[g_test_port.tx_count] = length;
    ++g_test_port.tx_count;
    return 1U;
}

uint8_t modbus_rtu_port_tx_done(void)
{
    return g_test_port.tx_done_ready;
}

void modbus_rtu_port_tx_overflow(void)
{
    ++g_test_port.tx_overflow_calls;
}

/* ===== 替身控制 ===== */

void test_port_double_reset(void)
{
    memset(&g_test_port, 0, sizeof(g_test_port));
    g_test_port.tx_accept = 1U;
    g_test_port.tx_done_ready = 1U;
    g_test_read_coils = default_read_coils;
    g_test_read_regs = default_read_regs;
    g_test_write_coils = default_write_coils;
    g_test_write_regs = default_write_regs;
}

uint16_t test_port_double_inject(const uint8_t *data, uint16_t length)
{
    uint16_t injected = 0U;

    while (injected < length)
    {
        uint16_t next = (uint16_t)((g_test_port.rx_tail + 1U) % TEST_PORT_RX_CAPACITY);
        if (next == g_test_port.rx_head)
        {
            ++g_test_port.rx_overflow;
            break;
        }
        g_test_port.rx[g_test_port.rx_tail] = data[injected];
        g_test_port.rx_tail = next;
        ++injected;
    }
    return injected;
}

const uint8_t *test_port_double_last_tx(void)
{
    if (g_test_port.tx_count == 0U)
    {
        return NULL;
    }
    return g_test_port.tx[g_test_port.tx_count - 1U];
}

uint16_t test_port_double_last_tx_len(void)
{
    if (g_test_port.tx_count == 0U)
    {
        return 0U;
    }
    return g_test_port.tx_len[g_test_port.tx_count - 1U];
}

uint16_t test_port_double_append_crc(uint8_t *frame, uint16_t length)
{
    uint16_t crc = modbus_rtu_crc16(frame, length);

    frame[length] = (uint8_t)(crc & 0x00FFU);
    frame[(uint16_t)(length + 1U)] = (uint8_t)((crc >> 8U) & 0x00FFU);
    return (uint16_t)(length + 2U);
}

uint16_t test_port_double_build(uint8_t *out, const uint8_t *pdu, uint16_t pdu_length, uint8_t unit_addr)
{
    out[0] = unit_addr;
    memcpy(&out[1], pdu, (size_t)pdu_length);
    return test_port_double_append_crc(out, (uint16_t)(pdu_length + 1U));
}
