/**
* @file test_all.c
* @brief 单元测试总入口（调用各分组并返回失败数作为退出码）
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应被测代码：modbus_rtu.c / modbus_rtu_crc.c / modbus_rtu_port.h / modbus_rtu_user.h
*
* 测试分组：
*   1. test_bitfield_run  位域编解码与资源表征上界
*   2. test_crc_run       CRC-16/Modbus 标准向量与查表一致性
*   3. test_frame_run     帧边界：静默判帧、长度、CRC、地址过滤、广播
*   4. test_nonblock_run  非阻塞发送状态机
*   5. test_fc_bits_run   0x01/0x02/0x05/0x0F
*   6. test_fc_regs_run   0x03/0x04/0x06/0x10/0x16 与 0x07/0x08/0x11
*
* 构建约定：
*   宿主机测试用 -DMODBUS_RTU_CONFIG_NO_WEAK 关闭驱动内的弱符号定义，
*   由 tests/test_port_double.c 提供强符号（原因见 modbus_rtu_port.h 文件头）。
*/
#include "test_util.h"

#include "test_port_double.h"

/** @brief 位域与资源表征分组 */
void test_bitfield_run(void);
/** @brief CRC 校验分组 */
void test_crc_run(void);
/** @brief 帧边界分组 */
void test_frame_run(void);
/** @brief 非阻塞发送分组 */
void test_nonblock_run(void);
/** @brief 位类功能码分组 */
void test_fc_bits_run(void);
/** @brief 寄存器类功能码分组 */
void test_fc_regs_run(void);

/**
 * @brief  测试总入口
 * @return 失败断言数（0 = 全绿）
 */
int main(void)
{
#ifdef MODBUS_RTU_TEST_ONLY_CRC
    test_crc_run();
#else
    test_bitfield_run();
    test_crc_run();
    test_frame_run();
    test_nonblock_run();
    test_fc_bits_run();
    test_fc_regs_run();
#endif
    return test_util_summary();
}
