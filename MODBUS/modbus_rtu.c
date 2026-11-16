/**
* @file modbus_rtu.c
* @brief Modbus RTU 从站协议栈实现（非阻塞轮询、就地组帧、弱函数扩展）
*
* 所属模块：Modbus RTU 从站驱动（协议栈核心）
* 对应头文件：modbus_rtu.h / modbus_rtu_port.h / modbus_rtu_user.h
*
* 本文件实现：
*   - 帧边界判定：按 MODBUS_RTU_CFG_T35_IDLE_US 静默间隔切帧
*   - 地址过滤：本机地址 / 广播 / listen_any 三种命中条件
*   - 校验：整帧 CRC-16/Modbus，比对小端序字节
*   - 功能码：0x01/0x02/0x03/0x04/0x05/0x06/0x0F/0x10 内建，
*     0x07/0x08/0x11（诊断）与 0x16（掩码写）按配置裁剪
*   - 响应：就地覆盖请求缓冲组帧
*   - 非阻塞发送：一次只允许一帧待发；发送期间不解析新帧
*   - 全部平台/应用扩展点为弱函数，无任何函数指针表
*
* 时序假设：
*   8N1 每字节 11 位；发送时间窗 drain_us = length × 11 × 1e6 / baud，
*   与 port 的 tx_done 共同判定发送结束（取两者中较晚者）。
*/
#include "modbus_rtu.h"

#include "modbus_rtu_crc.h"

#include <stddef.h>
#include <string.h>

/* ===== 弱符号定义 ===== */

/**
 * 定义 MODBUS_RTU_CONFIG_NO_WEAK 时整段弱定义被移除，全部扩展点改由应用
 * （或宿主机测试替身）提供强符号。宿主机 MinGW-w64 的 GNU ld 无法跨目标
 * 文件解析弱定义，测试即走这条路径。
 */
#if !defined(MODBUS_RTU_CONFIG_NO_WEAK)

#if defined(__GNUC__) || defined(__clang__)
#define MODBUS_RTU_WEAK __attribute__((weak))
#else
#define MODBUS_RTU_WEAK
#endif

MODBUS_RTU_WEAK uint32_t modbus_rtu_port_now_us(void)
{
    return 0U;
}

MODBUS_RTU_WEAK uint16_t modbus_rtu_port_rx(uint8_t *dst, uint16_t capacity)
{
    (void)dst;
    (void)capacity;
    return 0U;
}

MODBUS_RTU_WEAK uint8_t modbus_rtu_port_tx(const uint8_t *adu, uint16_t length)
{
    (void)adu;
    (void)length;
    return 0U;
}

MODBUS_RTU_WEAK uint8_t modbus_rtu_port_tx_done(void)
{
    return 1U;
}

MODBUS_RTU_WEAK void modbus_rtu_port_tx_overflow(void)
{
}

MODBUS_RTU_WEAK uint8_t modbus_rtu_user_read_coils(uint16_t start, uint16_t quantity, uint8_t *out_bits)
{
    (void)start;
    (void)quantity;
    (void)out_bits;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

MODBUS_RTU_WEAK uint8_t modbus_rtu_user_read_registers(uint16_t start, uint16_t quantity, uint16_t *out_regs)
{
    (void)start;
    (void)quantity;
    (void)out_regs;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

MODBUS_RTU_WEAK uint8_t modbus_rtu_user_write_coils(uint16_t start, uint16_t quantity, const uint8_t *in_bits)
{
    (void)start;
    (void)quantity;
    (void)in_bits;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

MODBUS_RTU_WEAK uint8_t modbus_rtu_user_write_registers(uint16_t start, uint16_t quantity, const uint16_t *in_regs)
{
    (void)start;
    (void)quantity;
    (void)in_regs;
    return MODBUS_RTU_EXC_ILLEGAL_ADDRESS;
}

MODBUS_RTU_WEAK void modbus_rtu_user_event(struct modbus_rtu_event_bitmap_t event)
{
    (void)event;
}

#undef MODBUS_RTU_WEAK

#endif /* !MODBUS_RTU_CONFIG_NO_WEAK */

/* ===== 内部常量 ===== */

#define MB_FUNC_OFFSET 1U   /**< ADU 内功能码偏移 */
#define MB_DATA_OFFSET 2U   /**< ADU 内 PDU 数据偏移 */
#define MB_REQUEST_MIN 4U   /**< 最小合法请求（地址 + 功能码 + CRC16） */
#define MB_WRITE_ACK_LEN 8U /**< 0x05/0x06/0x0F/0x10 的响应长度 */
#define MB_DIAG_LEN 8U      /**< 0x08 回送长度 */

/* ===== 内部辅助函数 ===== */

/**
 * @brief  从从站地址计算过滤位域
 *
 * 低地址（0..31）使 unit_mask = 0；高地址把高 3 位放进 unit_full 并置
 * unit_mask，供调用方走全值比较。
 *
 * @param slave  从站上下文
 */
static void mb_load_unit_filter(modbus_rtu_slave_t *slave)
{
    slave->unit_filter.unit_id = (uint16_t)(slave->unit_addr & 0x1FU);
    slave->unit_filter.unit_mask = 0U;
    slave->unit_filter.unit_full = (uint16_t)((uint16_t)slave->unit_addr >> 5U);
    if (slave->unit_filter.unit_full != 0U)
    {
        slave->unit_filter.unit_mask = 1U;
    }
}

/**
 * @brief  判断帧头是否属于本从站
 *
 * 命中条件依次为：listen_any 模式、广播地址 0、与本机地址相等。
 * 位域视图保证头解析只做一次，地址比较只做一次。
 *
 * @param slave  从站上下文
 * @param head  已解析的帧头
 * @return 1 = 命中；0 = 非本机帧（应静默丢弃）
 */
static uint8_t mb_filter_match(const modbus_rtu_slave_t *slave, const modbus_rtu_head_t *head)
{
    uint8_t unit_id = MODBUS_RTU_HEAD_UNIT_ID(head);

    if (slave->state.listen_any != 0U)
    {
        return 1U;
    }
    if (unit_id == 0U)
    {
        return 1U;
    }
    return (unit_id == slave->unit_addr) ? 1U : 0U;
}

/**
 * @brief  上报事件位图（弱函数，默认空操作）
 * @param slave  从站上下文
 * @param event  事件位图
 */
static void mb_emit_event(const modbus_rtu_slave_t *slave, struct modbus_rtu_event_bitmap_t event)
{
    (void)slave;
    modbus_rtu_user_event(event);
}

#if (MODBUS_RTU_CFG_DIAG_ENABLE != 0)
/**
 * @brief  诊断计数器自增（饱和到 0xFFFF）
 *
 * 计数器是位域成员、无法取地址，故以值返回自增结果。
 *
 * @param value  当前计数
 * @return 自增后的计数（饱和）
 */
static uint16_t mb_counter_next(uint16_t value)
{
    if (value == 0xFFFFU)
    {
        return value;
    }
    return (uint16_t)(value + 1U);
}
#endif

/**
 * @brief  按波特率估算单帧在线上占用的微秒数
 *
 * drain_us = length × 11 × 1e6 / baud，向上取整；baud 为 0 时返回 0
 * （表示不用时间窗，完全依赖 port 的 tx_done）。结果钳制到位域上界。
 *
 * @param length  ADU 字节数
 * @param baud  线路波特率
 * @return 估算时间（µs，最大 0xFFFFF）
 */
static uint32_t mb_drain_us(uint16_t length, uint32_t baud)
{
    uint32_t total;
    uint32_t result;

    if (baud == 0U)
    {
        return 0U;
    }
    total = (uint32_t)length * (uint32_t)MODBUS_RTU_CFG_BITS_PER_BYTE * 1000000UL;
    result = (total + baud - 1UL) / baud;
    if (result > 0xFFFFFUL)
    {
        result = 0xFFFFFUL;
    }
    return result;
}

/**
 * @brief  在 ADU 尾部追加 CRC16（Modbus 线路顺序：低字节在前）
 *
 * 校验范围 = [0, length)，其中 length 为不含 CRC 的字节数。
 *
 * @param slave  从站上下文
 * @param length  不含 CRC 的字节数
 * @return 含 CRC 的总长度；越界返回 0
 */
static uint16_t mb_append_crc(modbus_rtu_slave_t *slave, uint16_t length)
{
    uint16_t crc;
    uint16_t total = (uint16_t)(length + MODBUS_RTU_CFG_CRC_BYTES);

    if (total > MODBUS_RTU_CFG_ADU_CAPACITY)
    {
        return 0U;
    }
    crc = modbus_rtu_crc16(slave->frame.bytes, length);
    slave->frame.bytes[length] = (uint8_t)(crc & 0x00FFU);
    slave->frame.bytes[(uint16_t)(length + 1U)] = (uint8_t)((crc >> 8U) & 0x00FFU);
    return total;
}

/**
 * @brief  把执行结果落到待发送缓冲（resp_len = 0 表示不响应）
 *
 * 注意 length 是**不含 CRC** 的响应长度；含 CRC 的完整 ADU 长度由内部
 * 加上 MODBUS_RTU_CFG_CRC_BYTES 得到。
 *
 * @param slave  从站上下文
 * @param length  响应长度（不含 CRC）
 */
static void mb_finish_response(modbus_rtu_slave_t *slave, uint16_t length)
{
    uint16_t total = mb_append_crc(slave, length);

    if (total == 0U)
    {
        slave->resp_len = 0U;
        slave->state.last_exception = (uint16_t)MODBUS_RTU_EXC_SERVER_FAILURE;
        return;
    }
    slave->resp_len = total;
    slave->state.tx_pending = 1U;
}

/**
 * @brief  追加 CRC 并按完整 ADU 长度收尾（用于"响应即请求回显"的功能码）
 *
 * 0x05/0x16 的响应逐字节等于请求，CRC 必须追加在原 CRC 字段位置；
 * 入参是**含 CRC 的响应总长度**，由函数换算成不含 CRC 的长度。
 *
 * @param slave  从站上下文
 * @param adu_length  含 CRC 的响应总长度
 */
static void mb_finish_echo(modbus_rtu_slave_t *slave, uint16_t adu_length)
{
    mb_finish_response(slave, (uint16_t)(adu_length - MODBUS_RTU_CFG_CRC_BYTES));
}


/**
 * @brief  生成异常响应（功能码 | 0x80 + 异常码 + CRC）
 * @param slave  从站上下文
 * @param function  原功能码
 * @param exception  异常码
 */
static void mb_finish_exception(modbus_rtu_slave_t *slave, uint8_t function, uint8_t exception)
{
    struct modbus_rtu_event_bitmap_t event;

    slave->frame.bytes[MB_FUNC_OFFSET] = (uint8_t)(function | 0x80U);
    slave->frame.bytes[MB_DATA_OFFSET] = exception;
    slave->state.last_exception = (uint16_t)(exception & 0x0FU);
    slave->state.exception_sent = 1U;
    mb_finish_response(slave, (uint16_t)(MB_DATA_OFFSET + 1U));

    memset(&event, 0, sizeof(event));
    event.exception = 1U;
    mb_emit_event(slave, event);
}

/**
 * @brief  生成"读"响应：字节数 + 数据（数据已按规范写入 frame.bytes[3..]）
 * @param slave  从站上下文
 * @param byte_count  数据字节数（1..250）
 */
static void mb_finish_read_response(modbus_rtu_slave_t *slave, uint16_t byte_count)
{
    slave->frame.bytes[MB_DATA_OFFSET] = (uint8_t)(byte_count & 0x00FFU);
    mb_finish_response(slave, (uint16_t)(MB_DATA_OFFSET + 1U + byte_count));
}

/* ===== 功能码处理 ===== */

/**
 * @brief  处理 0x01/0x02（读线圈 / 读离散输入）
 *
 * 应用按规范把位"打包"输出：out_bits[i / 8] 的 bit (i % 8) 对应地址
 * start + i；驱动截到本字节数，并把末字节未使用的高位清零。
 *
 * @param slave  从站上下文
 * @param head  帧头
 * @param function  功能码
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_read_bits(modbus_rtu_slave_t *slave, const modbus_rtu_head_t *head, uint8_t function)
{
    uint16_t quantity = MODBUS_RTU_HEAD_SECOND(head);
    uint16_t byte_count = (uint16_t)((quantity + 7U) >> 3U);
    uint8_t exception;

    if ((quantity == 0U) || (quantity > MODBUS_RTU_MAX_READ_COILS))
    {
        mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    exception = modbus_rtu_user_read_coils(MODBUS_RTU_HEAD_START(head), quantity, &slave->frame.bytes[3]);
    if (exception != MODBUS_RTU_EXC_OK)
    {
        mb_finish_exception(slave, function, exception);
        return 1U;
    }
    /* 末字节（数据区第 byte_count 个字节）未使用的高位必须清零（规范要求） */
    if ((quantity & 7U) != 0U)
    {
        uint8_t mask = (uint8_t)((1U << (quantity & 7U)) - 1U);
        uint16_t last = (uint16_t)(3U + byte_count - 1U);
        slave->frame.bytes[last] = (uint8_t)(slave->frame.bytes[last] & mask);
    }
    mb_finish_read_response(slave, byte_count);
    return 1U;
}

/**
 * @brief  处理 0x03/0x04（读保持寄存器 / 读输入寄存器）
 *
 * 应用把 16 位值写入栈缓冲，驱动再按大端序装进 ADU，避免把奇偏移的
 * 字节数组强转成 uint16_t 指针（对齐与别名风险）。
 *
 * @param slave  从站上下文
 * @param head  帧头
 * @param function  功能码
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_read_regs(modbus_rtu_slave_t *slave, const modbus_rtu_head_t *head, uint8_t function)
{
    uint16_t quantity = MODBUS_RTU_HEAD_SECOND(head);
    uint16_t index;
    uint16_t scratch[MODBUS_RTU_MAX_READ_REGS];
    uint8_t exception;

    if ((quantity == 0U) || (quantity > MODBUS_RTU_MAX_READ_REGS))
    {
        mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    exception = modbus_rtu_user_read_registers(MODBUS_RTU_HEAD_START(head), quantity, scratch);
    if (exception != MODBUS_RTU_EXC_OK)
    {
        mb_finish_exception(slave, function, exception);
        return 1U;
    }
    for (index = 0U; index < quantity; ++index)
    {
        /* 数据区从 frame[3] 开始：frame[2] 留给"字节数"（由 finish_read_response 写） */
        uint16_t offset = (uint16_t)(3U + (index * 2U));
        slave->frame.bytes[offset] = (uint8_t)((scratch[index] >> 8U) & 0x00FFU);
        slave->frame.bytes[(uint16_t)(offset + 1U)] = (uint8_t)(scratch[index] & 0x00FFU);
    }
    mb_finish_read_response(slave, (uint16_t)(quantity * 2U));
    return 1U;
}

/**
 * @brief  处理 0x05（写单个线圈）
 * @param slave  从站上下文
 * @param head  帧头
 * @param function  功能码
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_write_coil(modbus_rtu_slave_t *slave, const modbus_rtu_head_t *head, uint8_t function)
{
    uint16_t value = MODBUS_RTU_HEAD_SECOND(head);
    uint8_t bits;
    uint8_t exception;

    if ((value != MODBUS_RTU_COIL_OFF) && (value != MODBUS_RTU_COIL_ON))
    {
        mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    bits = (uint8_t)((value == MODBUS_RTU_COIL_ON) ? 0x01U : 0x00U);
    exception = modbus_rtu_user_write_coils(MODBUS_RTU_HEAD_START(head), 1U, &bits);
    if (exception != MODBUS_RTU_EXC_OK)
    {
        mb_finish_exception(slave, function, exception);
        return 1U;
    }
    /* 0x05 响应 = 请求回显（地址 + 功能码 + 地址 + 量值 = 8 字节） */
    mb_finish_echo(slave, 8U);
    return 1U;
}

/**
 * @brief  处理 0x06（写单个保持寄存器）
 * @param slave  从站上下文
 * @param head  帧头
 * @param function  功能码
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_write_reg(modbus_rtu_slave_t *slave, const modbus_rtu_head_t *head, uint8_t function)
{
    uint16_t value = MODBUS_RTU_HEAD_SECOND(head);
    uint8_t exception = modbus_rtu_user_write_registers(MODBUS_RTU_HEAD_START(head), 1U, &value);

    if (exception != MODBUS_RTU_EXC_OK)
    {
        mb_finish_exception(slave, function, exception);
        return 1U;
    }
    mb_finish_response(slave, 6U);
    return 1U;
}

/**
 * @brief  处理 0x0F（写多个线圈）
 * @param slave  从站上下文
 * @param head  帧头
 * @param function  功能码
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_write_coils(modbus_rtu_slave_t *slave, const modbus_rtu_head_t *head, uint8_t function)
{
    uint16_t quantity = MODBUS_RTU_HEAD_SECOND(head);
    uint16_t expected;
    uint8_t exception;

    if ((quantity == 0U) || (quantity > MODBUS_RTU_MAX_WRITE_COILS))
    {
        mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    expected = (uint16_t)((quantity + 7U) >> 3U);
    if ((slave->frame_len != (uint16_t)(expected + 9U)) || (slave->frame.bytes[6] != (uint8_t)expected))
    {
        mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    exception = modbus_rtu_user_write_coils(MODBUS_RTU_HEAD_START(head), quantity, &slave->frame.bytes[7]);
    if (exception != MODBUS_RTU_EXC_OK)
    {
        mb_finish_exception(slave, function, exception);
        return 1U;
    }
    slave->frame.bytes[4] = (uint8_t)((quantity >> 8U) & 0x00FFU);
    slave->frame.bytes[5] = (uint8_t)(quantity & 0x00FFU);
    mb_finish_response(slave, MB_WRITE_ACK_LEN - MODBUS_RTU_CFG_CRC_BYTES);
    return 1U;
}

/**
 * @brief  处理 0x10（写多个保持寄存器）
 *
 * 先把请求全部解码到栈缓冲，再以一次调用交给应用，保证多寄存器写的
 * 原子性（应用不会看到"写了一半"的中间状态）。
 *
 * @param slave  从站上下文
 * @param head  帧头
 * @param function  功能码
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_write_regs(modbus_rtu_slave_t *slave, const modbus_rtu_head_t *head, uint8_t function)
{
    uint16_t quantity = MODBUS_RTU_HEAD_SECOND(head);
    uint16_t index;
    uint16_t words[MODBUS_RTU_MAX_WRITE_REGS];
    uint8_t exception;

    if ((quantity == 0U) || (quantity > MODBUS_RTU_MAX_WRITE_REGS))
    {
        mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    if ((slave->frame_len != (uint16_t)((quantity * 2U) + 9U)) ||
        (slave->frame.bytes[6] != (uint8_t)(quantity * 2U)))
    {
        mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    for (index = 0U; index < quantity; ++index)
    {
        uint16_t offset = (uint16_t)(7U + (index * 2U));
        words[index] = (uint16_t)(((uint16_t)slave->frame.bytes[offset] << 8U) |
                                  (uint16_t)slave->frame.bytes[(uint16_t)(offset + 1U)]);
    }
    exception = modbus_rtu_user_write_registers(MODBUS_RTU_HEAD_START(head), quantity, words);
    if (exception != MODBUS_RTU_EXC_OK)
    {
        mb_finish_exception(slave, function, exception);
        return 1U;
    }
    slave->frame.bytes[4] = (uint8_t)((quantity >> 8U) & 0x00FFU);
    slave->frame.bytes[5] = (uint8_t)(quantity & 0x00FFU);
    mb_finish_response(slave, MB_WRITE_ACK_LEN - MODBUS_RTU_CFG_CRC_BYTES);
    return 1U;
}

#if (MODBUS_RTU_CFG_MASK_WRITE_ENABLE != 0)
/**
 * @brief  处理 0x16（掩码写寄存器）
 *
 * result = (current AND and_mask) OR (or_mask AND NOT and_mask)
 *
 * @param slave  从站上下文
 * @param head  帧头
 * @param function  功能码
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_mask_write(modbus_rtu_slave_t *slave, const modbus_rtu_head_t *head, uint8_t function)
{
    uint16_t and_mask;
    uint16_t or_mask;
    uint16_t current;
    uint8_t exception;

    and_mask = (uint16_t)(((uint16_t)slave->frame.bytes[4] << 8U) | (uint16_t)slave->frame.bytes[5]);
    or_mask = (uint16_t)(((uint16_t)slave->frame.bytes[6] << 8U) | (uint16_t)slave->frame.bytes[7]);

    /* 0x16 请求 ADU = 1(地址) + 7(功能码+寄存器地址+AND+OR) + 2(CRC) = 10 */
    if (slave->frame_len != (uint16_t)(8U + MODBUS_RTU_CFG_CRC_BYTES))
    {
        mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    exception = modbus_rtu_user_read_registers(MODBUS_RTU_HEAD_START(head), 1U, &current);
    if (exception != MODBUS_RTU_EXC_OK)
    {
        mb_finish_exception(slave, function, exception);
        return 1U;
    }
    current = (uint16_t)((current & and_mask) | (or_mask & (uint16_t)(~and_mask)));
    exception = modbus_rtu_user_write_registers(MODBUS_RTU_HEAD_START(head), 1U, &current);
    if (exception != MODBUS_RTU_EXC_OK)
    {
        mb_finish_exception(slave, function, exception);
        return 1U;
    }
    /* 0x16 响应 = 请求回显（地址 + 功能码 + 寄存器地址 + AND + OR = 10 字节） */
    mb_finish_echo(slave, 10U);
    return 1U;
}
#endif

#if (MODBUS_RTU_CFG_DIAG_ENABLE != 0)
/**
 * @brief  处理 0x07（读异常状态，仅串行链路）
 * @param slave  从站上下文
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_read_exception(modbus_rtu_slave_t *slave)
{
    if (slave->frame_len != 4U)
    {
        mb_finish_exception(slave, (uint8_t)MODBUS_RTU_FC_READ_EXCEPTION, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    slave->frame.bytes[MB_DATA_OFFSET] = 0x00U;
    mb_finish_response(slave, 3U);
    return 1U;
}

/**
 * @brief  处理 0x08（诊断，仅串行链路）
 * @param slave  从站上下文
 * @param head  帧头（子功能码位于 start_addr 位域）
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_diagnostics(modbus_rtu_slave_t *slave, const modbus_rtu_head_t *head)
{
    uint16_t sub = MODBUS_RTU_HEAD_START(head);
    uint16_t value;

    if (slave->frame_len != MB_DIAG_LEN)
    {
        mb_finish_exception(slave, (uint8_t)MODBUS_RTU_FC_DIAGNOSTICS, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    switch (sub)
    {
    case MODBUS_RTU_DIAG_RETURN_QUERY_DATA:
        /* 回送请求数据（响应 = 请求），无需改动缓冲 */
        mb_finish_response(slave, (uint16_t)(MB_DIAG_LEN - MODBUS_RTU_CFG_CRC_BYTES));
        return 1U;
    case MODBUS_RTU_DIAG_BUS_MESSAGE:
        value = slave->counters.bus_message;
        break;
    case MODBUS_RTU_DIAG_BUS_CRC:
        value = slave->counters.bus_crc_error;
        break;
    case MODBUS_RTU_DIAG_SERVER_MSG:
        value = slave->counters.server_message;
        break;
    case MODBUS_RTU_DIAG_SERVER_NO_RESPONSE:
        value = slave->counters.server_no_response;
        break;
    case MODBUS_RTU_DIAG_CLEAR_COUNTERS:
        slave->counters.bus_message = 0U;
        slave->counters.bus_crc_error = 0U;
        slave->counters.server_message = 0U;
        slave->counters.server_no_response = 0U;
        {
            struct modbus_rtu_event_bitmap_t event;
            memset(&event, 0, sizeof(event));
            event.counters_cleared = 1U;
            mb_emit_event(slave, event);
        }
        mb_finish_response(slave, (uint16_t)(MB_DIAG_LEN - MODBUS_RTU_CFG_CRC_BYTES));
        return 1U;
    default:
        mb_finish_exception(slave, (uint8_t)MODBUS_RTU_FC_DIAGNOSTICS, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_FUNCTION);
        return 1U;
    }
    slave->frame.bytes[4] = (uint8_t)((value >> 8U) & 0x00FFU);
    slave->frame.bytes[5] = (uint8_t)(value & 0x00FFU);
    mb_finish_response(slave, MB_DIAG_LEN);
    return 1U;
}

/**
 * @brief  处理 0x11（报告服务器 ID，仅串行链路）
 * @param slave  从站上下文
 * @return 1 = 已生成响应
 */
static uint8_t mb_handle_report_id(modbus_rtu_slave_t *slave)
{
    if (slave->frame_len != 4U)
    {
        mb_finish_exception(slave, (uint8_t)MODBUS_RTU_FC_REPORT_SERVER_ID, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_VALUE);
        return 1U;
    }
    slave->frame.bytes[2] = 0x02U;             /* 字节数（服务器 ID + 运行指示） */
    slave->frame.bytes[3] = slave->report_server_id; /* 服务器 ID */
    slave->frame.bytes[4] = 0xFFU;             /* run indicator status：0xFF = ON */
    mb_finish_read_response(slave, 2U);
    return 1U;
}
#endif

/**
 * @brief  执行请求并生成响应（resp_len = 0 表示广播，不响应）
 * @param slave  从站上下文
 */
static void mb_execute(modbus_rtu_slave_t *slave)
{
    modbus_rtu_head_t *head = (modbus_rtu_head_t *)(void *)slave->frame.bytes;
    uint8_t function = MODBUS_RTU_HEAD_FUNCTION(head);
    uint16_t pdu_length = (uint16_t)(slave->frame_len - 2U);

    /* 固定长度请求先做长度过滤：长度不符时静默丢弃（规范建议不响应） */
    switch (function)
    {
    case MODBUS_RTU_FC_READ_COILS:
    case MODBUS_RTU_FC_READ_DISCRETE:
    case MODBUS_RTU_FC_READ_HOLDING:
    case MODBUS_RTU_FC_READ_INPUT:
    case MODBUS_RTU_FC_WRITE_COIL:
    case MODBUS_RTU_FC_WRITE_REGISTER:
        if (pdu_length != 6U)
        {
            return;
        }
        break;
    default:
        break;
    }

    slave->state.broadcast = (uint8_t)((MODBUS_RTU_HEAD_UNIT_ID(head) == 0U) ? 1U : 0U);

    switch (function)
    {
    case MODBUS_RTU_FC_READ_COILS:
    case MODBUS_RTU_FC_READ_DISCRETE:
        (void)mb_handle_read_bits(slave, head, function);
        break;
    case MODBUS_RTU_FC_READ_HOLDING:
    case MODBUS_RTU_FC_READ_INPUT:
        (void)mb_handle_read_regs(slave, head, function);
        break;
    case MODBUS_RTU_FC_WRITE_COIL:
        (void)mb_handle_write_coil(slave, head, function);
        break;
    case MODBUS_RTU_FC_WRITE_REGISTER:
        (void)mb_handle_write_reg(slave, head, function);
        break;
    case MODBUS_RTU_FC_WRITE_COILS:
        (void)mb_handle_write_coils(slave, head, function);
        break;
    case MODBUS_RTU_FC_WRITE_REGISTERS:
        (void)mb_handle_write_regs(slave, head, function);
        break;
#if (MODBUS_RTU_CFG_MASK_WRITE_ENABLE != 0)
    case MODBUS_RTU_FC_MASK_WRITE_REGISTER:
        (void)mb_handle_mask_write(slave, head, function);
        break;
#endif
#if (MODBUS_RTU_CFG_DIAG_ENABLE != 0)
    case MODBUS_RTU_FC_READ_EXCEPTION:
        if (slave->state.diag_enabled != 0U)
        {
            (void)mb_handle_read_exception(slave);
        }
        else
        {
            mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_FUNCTION);
        }
        break;
    case MODBUS_RTU_FC_DIAGNOSTICS:
        if (slave->state.diag_enabled != 0U)
        {
            (void)mb_handle_diagnostics(slave, head);
        }
        else
        {
            mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_FUNCTION);
        }
        break;
    case MODBUS_RTU_FC_REPORT_SERVER_ID:
        if (slave->state.diag_enabled != 0U)
        {
            (void)mb_handle_report_id(slave);
        }
        else
        {
            mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_FUNCTION);
        }
        break;
#endif
    default:
#if (MODBUS_RTU_CFG_CUSTOM_FC != 0)
        {
            uint8_t response[MODBUS_RTU_CFG_PDU_MAX];
            uint16_t response_length = (uint16_t)sizeof(response);
            int16_t handled = modbus_rtu_user_custom(&slave->frame.bytes[MB_FUNC_OFFSET], pdu_length, response,
                                                     &response_length);
            if ((handled >= 0) && (response_length > 0U) && (response_length <= MODBUS_RTU_CFG_PDU_MAX))
            {
                memcpy(&slave->frame.bytes[MB_FUNC_OFFSET], response, (size_t)response_length);
                mb_finish_response(slave, (uint16_t)(MB_FUNC_OFFSET + response_length));
                break;
            }
        }
#endif
        {
            struct modbus_rtu_event_bitmap_t event;
            mb_finish_exception(slave, function, (uint8_t)MODBUS_RTU_EXC_ILLEGAL_FUNCTION);
            memset(&event, 0, sizeof(event));
            event.unsupported_fc = 1U;
            mb_emit_event(slave, event);
        }
        break;
    }

    /* 广播帧只执行不响应 */
    if (slave->state.broadcast != 0U)
    {
        slave->resp_len = 0U;
        slave->state.tx_pending = 0U;
    }
}

/**
 * @brief  校验并处理已收满的一帧
 * @param slave  从站上下文
 */
static void mb_process_frame(modbus_rtu_slave_t *slave)
{
    modbus_rtu_head_t *head = (modbus_rtu_head_t *)(void *)slave->frame.bytes;
    uint16_t received_crc;
    uint16_t computed_crc;
    struct modbus_rtu_event_bitmap_t event;

    slave->state.busy = 1U;
    memset(&event, 0, sizeof(event));

    if (slave->frame_len < MB_REQUEST_MIN)
    {
        slave->state.rx_dropped = 1U;
        event.rx_dropped = 1U;
        mb_emit_event(slave, event);
        slave->frame_len = 0U;
        slave->state.busy = 0U;
        return;
    }

    if (mb_filter_match(slave, head) == 0U)
    {
        /* 非本机帧：静默丢弃，不响应、不计入诊断 */
        slave->frame_len = 0U;
        slave->state.busy = 0U;
        return;
    }

    received_crc = (uint16_t)((uint16_t)slave->frame.bytes[(uint16_t)(slave->frame_len - 1U)] << 8U);
    received_crc = (uint16_t)(received_crc | (uint16_t)slave->frame.bytes[(uint16_t)(slave->frame_len - 2U)]);
    computed_crc = modbus_rtu_crc16(slave->frame.bytes, (uint16_t)(slave->frame_len - 2U));

    if (received_crc != computed_crc)
    {
        slave->state.crc_error = 1U;
        event.crc_error = 1U;
#if (MODBUS_RTU_CFG_DIAG_ENABLE != 0)
        if (slave->state.diag_enabled != 0U)
        {
            slave->counters.bus_crc_error = mb_counter_next(slave->counters.bus_crc_error);
        }
#endif
        mb_emit_event(slave, event);
        slave->frame_len = 0U;
        slave->state.busy = 0U;
        return;
    }

    slave->state.frame_ok = 1U;
#if (MODBUS_RTU_CFG_DIAG_ENABLE != 0)
    if (slave->state.diag_enabled != 0U)
    {
        slave->counters.bus_message = mb_counter_next(slave->counters.bus_message);
    }
#endif

    slave->state.tx_pending = 0U;
    slave->resp_len = 0U;
    mb_execute(slave);

    memset(&event, 0, sizeof(event));
    if (slave->resp_len == 0U)
    {
        event.broadcast = (slave->state.broadcast != 0U) ? 1U : 0U;
#if (MODBUS_RTU_CFG_DIAG_ENABLE != 0)
        if (slave->state.diag_enabled != 0U)
        {
            slave->counters.server_no_response = mb_counter_next(slave->counters.server_no_response);
        }
#endif
    }
    else
    {
        event.frame_ok = 1U;
#if (MODBUS_RTU_CFG_DIAG_ENABLE != 0)
        if (slave->state.diag_enabled != 0U)
        {
            slave->counters.server_message = mb_counter_next(slave->counters.server_message);
        }
#endif
    }
    mb_emit_event(slave, event);

    slave->frame_len = 0U;
    slave->state.busy = 0U;
}

/* ===== 对外接口 ===== */

/**
 * @brief  初始化从站上下文
 *
 * @param slave  已由应用静态分配的上下文
 * @param config  初始化配置（函数内拷贝字段，不保留指针）
 * @return MODBUS_RTU_OK / ERR_NULL / ERR_PARAM / ERR_BUFFER
 */
int modbus_rtu_init(modbus_rtu_slave_t *slave, const modbus_rtu_config_t *config)
{
    if ((slave == NULL) || (config == NULL))
    {
        return MODBUS_RTU_ERR_NULL;
    }
    if ((config->unit_addr == 0U) || (config->unit_addr > MODBUS_RTU_CFG_UNIT_ADDR_MAX))
    {
        return MODBUS_RTU_ERR_PARAM;
    }
    if (sizeof(slave->frame.bytes) < MODBUS_RTU_CFG_ADU_MAX)
    {
        return MODBUS_RTU_ERR_BUFFER;
    }

    memset(slave, 0, sizeof(*slave));
    slave->frame_len = 0U;
    slave->adu_capacity = (uint16_t)sizeof(slave->frame.bytes);
    slave->gap_us = MODBUS_RTU_CFG_T35_IDLE_US;
    slave->drain_us = mb_drain_us((uint16_t)sizeof(slave->frame.bytes), config->baud);
    slave->unit_addr = (uint8_t)config->unit_addr;
    slave->baud = config->baud;
    slave->report_server_id = (uint8_t)config->report_server_id;
    slave->state.listen_any = (uint8_t)((config->listen_mode == MODBUS_RTU_LISTEN_ANY) ? 1U : 0U);
    slave->state.diag_enabled = (uint8_t)((config->diag_enable != 0U) ? 1U : 0U);

    slave->lines.frame_buf = (uint16_t)sizeof(slave->frame.bytes);
    slave->lines.head_bytes = 2U;
    slave->lines.tail_bytes = MODBUS_RTU_CFG_CRC_BYTES;
    slave->lines.pdu_max = MODBUS_RTU_CFG_PDU_MAX;
    /* mb_drain_us 运行期已钳制到 0xFFFFF，但编译器无法静态证明该 20 位位域 */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#endif
    slave->lines.drain_us = mb_drain_us(MODBUS_RTU_CFG_PDU_MAX, config->baud);
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    slave->lines.unit_bits = 5U;
    slave->lines.port_flags = 0U;

    mb_load_unit_filter(slave);
    return MODBUS_RTU_OK;
}

/**
 * @brief  非阻塞轮询
 *
 * @param slave  已初始化的上下文
 * @param now_us  当前微秒时基
 * @return MODBUS_RTU_OK / ERR_NULL / ERR_NOT_INIT
 */
int modbus_rtu_poll(modbus_rtu_slave_t *slave, uint32_t now_us)
{
    uint16_t capacity;

    if (slave == NULL)
    {
        return MODBUS_RTU_ERR_NULL;
    }
    if (slave->adu_capacity != (uint16_t)sizeof(slave->frame.bytes))
    {
        return MODBUS_RTU_ERR_NOT_INIT;
    }

    slave->now_us = now_us;

    /* 阶段一：等待上一帧发送完成（非阻塞；完成后才允许解析新帧） */
    if (slave->state.tx_active != 0U)
    {
        uint8_t window_done = ((uint32_t)(now_us - slave->tx_start_us) >= slave->drain_us) ? 1U : 0U;
        if ((modbus_rtu_port_tx_done() != 0U) && (window_done != 0U))
        {
            slave->state.tx_active = 0U;
        }
        else
        {
            /*
             * 半双工期间到达的字节可能是自回显或主机提前发帧，必须丢弃而不是
             * 留在 port 的环形缓冲里；否则发送完成后它们会被当成新请求解析。
             * capacity=0 的语义见 modbus_rtu_port.h：取走并丢弃全部可用字节。
             */
            (void)modbus_rtu_port_rx(NULL, 0U);
            slave->frame_len = 0U;
            return MODBUS_RTU_OK;
        }
    }

    /* 阶段二：把已组好的响应交给 port（只入队，不等待） */
    if (slave->state.tx_pending != 0U)
    {
        if (modbus_rtu_port_tx(slave->frame.bytes, slave->resp_len) == 0U)
        {
            struct modbus_rtu_event_bitmap_t event;
            slave->state.tx_dropped = 1U;
            slave->state.tx_pending = 0U;
            slave->resp_len = 0U;
            memset(&event, 0, sizeof(event));
            event.tx_dropped = 1U;
            mb_emit_event(slave, event);
        }
        else
        {
            slave->tx_start_us = now_us;
            slave->drain_us = mb_drain_us(slave->resp_len, slave->baud);
            slave->state.tx_pending = 0U;
            slave->state.tx_active = 1U;
            return MODBUS_RTU_OK;
        }
    }

    /* 阶段三：溢帧后丢弃剩余字节，直到线路出现静默间隔才算重新同步 */
    if (slave->state.drop_until_gap != 0U)
    {
        uint8_t discard[16];
        uint16_t dropped = modbus_rtu_port_rx(discard, (uint16_t)sizeof(discard));
        if (dropped > 0U)
        {
            slave->last_byte_us = now_us;
        }
        else if ((uint32_t)(now_us - slave->last_byte_us) >= slave->gap_us)
        {
            slave->state.drop_until_gap = 0U;
        }
        else
        {
            /* 仍在丢弃窗口内 */
        }
        return MODBUS_RTU_OK;
    }

    /* 阶段四：取字节并判帧（静默间隔 = 帧结束） */
    capacity = (uint16_t)((uint16_t)sizeof(slave->frame.bytes) - slave->frame_len);
    if (capacity > 0U)
    {
        uint16_t received = modbus_rtu_port_rx(&slave->frame.bytes[slave->frame_len], capacity);
        if (received > capacity)
        {
            received = capacity;
        }
        if (received > 0U)
        {
            uint32_t total = (uint32_t)slave->frame_len + (uint32_t)received;
            slave->last_byte_us = now_us;
            if (total >= (uint32_t)sizeof(slave->frame.bytes))
            {
                /* 帧长超出缓冲：丢弃整帧并等待静默，避免半帧参与解析 */
                struct modbus_rtu_event_bitmap_t event;
                slave->state.rx_dropped = 1U;
                slave->state.drop_until_gap = 1U;
                slave->frame_len = 0U;
                memset(&event, 0, sizeof(event));
                event.rx_dropped = 1U;
                mb_emit_event(slave, event);
                return MODBUS_RTU_OK;
            }
            slave->frame_len = (uint16_t)total;
        }
        else if ((slave->frame_len > 0U) && ((uint32_t)(now_us - slave->last_byte_us) >= slave->gap_us))
        {
            mb_process_frame(slave);
        }
        else
        {
            /* 无数据、无待判帧：无事可做 */
        }
    }
    else
    {
        struct modbus_rtu_event_bitmap_t event;
        slave->state.rx_dropped = 1U;
        slave->state.drop_until_gap = 1U;
        slave->frame_len = 0U;
        memset(&event, 0, sizeof(event));
        event.rx_dropped = 1U;
        mb_emit_event(slave, event);
    }

    return MODBUS_RTU_OK;
}

/**
 * @brief  查询是否仍在发送
 * @param slave  已初始化的上下文
 * @return 1 = 发送中；0 = 空闲
 */
uint8_t modbus_rtu_busy(const modbus_rtu_slave_t *slave)
{
    if (slave == NULL)
    {
        return 0U;
    }
    return (uint8_t)((slave->state.tx_active != 0U || slave->state.tx_pending != 0U) ? 1U : 0U);
}

/**
 * @brief  读取运行状态位图
 * @param slave  已初始化的上下文
 * @param state  输出状态
 * @return MODBUS_RTU_OK / ERR_NULL
 */
int modbus_rtu_state(const modbus_rtu_slave_t *slave, struct modbus_rtu_state_bitmap_t *state)
{
    if ((slave == NULL) || (state == NULL))
    {
        return MODBUS_RTU_ERR_NULL;
    }
    *state = slave->state;
    return MODBUS_RTU_OK;
}

/**
 * @brief  读取诊断计数器
 * @param slave  已初始化的上下文
 * @param counters  输出计数器
 * @return MODBUS_RTU_OK / ERR_NULL
 */
int modbus_rtu_counters(const modbus_rtu_slave_t *slave, struct modbus_rtu_counters_bitmap_t *counters)
{
    if ((slave == NULL) || (counters == NULL))
    {
        return MODBUS_RTU_ERR_NULL;
    }
    *counters = slave->counters;
    return MODBUS_RTU_OK;
}
