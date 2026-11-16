/**
* @file test_port_double.h
* @brief port 层测试替身：可控时基、字节注入、发送捕获、完成/溢出注入
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应被测代码：modbus_rtu_port.h 全部弱函数
*
* 替身能力：
*   - 时基：g_test_port.now_us 由测试直接推进
*   - 接收：g_test_port.rx[] 环形缓冲由测试注入（含注入长度上限校验）
*   - 发送：捕获每一帧 ADU 到 tx[]，供断言逐字节比对
*   - 完成：tx_done_ready 可置 0 模拟"仍在发送"（覆盖非阻塞路径）
*   - 拒绝：tx_accept = 0 模拟 port 队列满
*   - 溢出：tx_overflow_calls 记录 modbus_rtu_port_tx_overflow 调用
*/
#ifndef TEST_PORT_DOUBLE_H
#define TEST_PORT_DOUBLE_H

#include "modbus_rtu.h"

#include <stdint.h>

/** @brief port 层替身规模常量 */
#define TEST_PORT_RX_CAPACITY 1024U /**< 接收环形缓冲容量（≥ RX_BUF_MIN） */
#define TEST_PORT_TX_CAPACITY 512U  /**< 发送捕获容量（一帧一存） */
#define TEST_PORT_TX_SLOTS 64U      /**< 最多捕获的帧数 */
#define TEST_PORT_MAX_TX_LEN 264U   /**< 单帧最大长度（= ADU 缓冲 + 对齐） */

/** @brief 应用钩子替身签名（测试经函数指针重绑，不用弱符号覆盖） */
typedef uint8_t (*test_user_read_coils_fn)(uint16_t start, uint16_t quantity, uint8_t *out_bits);
typedef uint8_t (*test_user_read_regs_fn)(uint16_t start, uint16_t quantity, uint16_t *out_regs);
typedef uint8_t (*test_user_write_coils_fn)(uint16_t start, uint16_t quantity, const uint8_t *in_bits);
typedef uint8_t (*test_user_write_regs_fn)(uint16_t start, uint16_t quantity, const uint16_t *in_regs);

/** @brief port 层替身全局状态 */
typedef struct
{
    uint8_t rx[TEST_PORT_RX_CAPACITY];      /**< 接收环形缓冲 */
    uint16_t rx_head;                       /**< 环形缓冲读指针 */
    uint16_t rx_tail;                       /**< 环形缓冲写指针 */
    uint8_t tx[TEST_PORT_TX_SLOTS][TEST_PORT_MAX_TX_LEN]; /**< 已捕获的响应帧 */
    uint16_t tx_len[TEST_PORT_TX_SLOTS];    /**< 各响应帧长度 */
    uint16_t tx_count;                      /**< 已捕获帧数 */
    uint32_t now_us;                        /**< 测试可推进的时基 */
    uint8_t tx_accept;                      /**< tx 受理返回值（0 = 拒绝） */
    uint8_t tx_done_ready;                  /**< tx_done 返回值（0 = 仍在发送） */
    uint16_t tx_overflow_calls;             /**< tx_overflow 被调用次数 */
    uint16_t rx_overflow;                   /**< 注入时因缓冲满丢弃的字节数 */
    uint32_t rx_call_capacity_zero;         /**< 被以 capacity=0 调用的次数（驱动丢弃回显） */
    uint32_t event_count;                   /**< modbus_rtu_user_event 调用次数 */
    struct modbus_rtu_event_bitmap_t last_event; /**< 最近一次事件位图（多次事件按位累积） */
} test_port_double_t;

extern test_port_double_t g_test_port; /**< 测试替身的全局实例 */

/** @brief 应用侧钩子替身（默认全部返回非法数据地址） */
extern test_user_read_coils_fn g_test_read_coils;
extern test_user_read_regs_fn g_test_read_regs;
extern test_user_write_coils_fn g_test_write_coils;
extern test_user_write_regs_fn g_test_write_regs;

/** @brief 复位替身到上电初态（不改变 now_us） */
void test_port_double_reset(void);

/**
 * @brief  向接收环形缓冲注入字节（模拟主机发车）
 * @param data  字节
 * @param length  字节数
 * @return 实际注入的字节数（缓冲不足时小于 length）
 */
uint16_t test_port_double_inject(const uint8_t *data, uint16_t length);

/**
 * @brief  取走最近一帧捕获的响应
 * @return 响应指针；NULL = 尚未捕获任何响应
 */
const uint8_t *test_port_double_last_tx(void);

/**
 * @brief  取最近一帧捕获的响应长度
 * @return 字节数；0 = 尚未捕获
 */
uint16_t test_port_double_last_tx_len(void);

/**
 * @brief  按 Modbus 规则把两字节 CRC（低字节在前）追加到帧缓冲
 * @param frame  帧缓冲（含 CRC 之后的空间）
 * @param length  不含 CRC 的字节数
 * @return 含 CRC 的总长度
 */
uint16_t test_port_double_append_crc(uint8_t *frame, uint16_t length);

/**
 * @brief  构造一帧完整 ADU（自动补 CRC）
 * @param out  输出缓冲
 * @param pdu  PDU 字节（功能码 + 数据）
 * @param pdu_length  PDU 字节数
 * @param unit_addr  单元地址
 * @return 总长度
 */
uint16_t test_port_double_build(uint8_t *out, const uint8_t *pdu, uint16_t pdu_length, uint8_t unit_addr);

#endif /* TEST_PORT_DOUBLE_H */
