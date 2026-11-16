/**
* @file test_crc.c
* @brief CRC-16/Modbus 校验单元测试（标准向量 + 边界）
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应被测代码：modbus_rtu_crc.c
*
* 测试用例覆盖：
*   1. 已知 Modbus 向量：01 03 00 00 00 02 -> 0xC40B
*   2. 已知 Modbus 向量：01 04 02 FF FF -> 0xB880
*   3. 单字节 / 全 0xFF / 全 0x00 的确定性
*   4. 逐位版与查表版结果一致（用内联逐位实现交叉验证）
*/
#include "test_util.h"

#include "modbus_rtu_crc.h"

/**
 * @brief  逐位 CRC 参考实现（用于交叉验证查表版）
 * @param data  帧数据
 * @param length  参与校验的字节数
 * @return 16 位 CRC
 */
static uint16_t reference_crc16(const uint8_t *data, uint16_t length)
{
    uint16_t crc = 0xFFFFU;
    uint16_t index;
    uint8_t bit;

    for (index = 0U; index < length; ++index)
    {
        crc = (uint16_t)(crc ^ (uint16_t)data[index]);
        for (bit = 0U; bit < 8U; ++bit)
        {
            if ((crc & 0x0001U) != 0U)
            {
                crc = (uint16_t)((crc >> 1U) ^ 0xA001U);
            }
            else
            {
                crc = (uint16_t)(crc >> 1U);
            }
        }
    }
    return crc;
}

void test_crc_run(void)
{
    static const uint8_t frame_a[] = {0x01U, 0x03U, 0x00U, 0x00U, 0x00U, 0x02U};
    static const uint8_t frame_b[] = {0x01U, 0x04U, 0x02U, 0xFFU, 0xFFU};
    static const uint8_t broadcast_write[] = {0x00U, 0x06U, 0x00U, 0x10U, 0x12U, 0x34U};
    static const uint8_t check_3030[] = {0x30U, 0x30U};
    uint8_t single[1];
    uint8_t all_ff[16];
    uint8_t all_zero[16];
    uint16_t index;

    for (index = 0U; index < 16U; ++index)
    {
        all_ff[index] = 0xFFU;
        all_zero[index] = 0x00U;
    }

    TEST_GROUP("crc");

    TEST_EQ("modbus-vector 01 03 00 00 00 02", modbus_rtu_crc16(frame_a, 6U), 0x0BC4U);
    TEST_EQ("modbus-vector 01 04 02 FF FF", modbus_rtu_crc16(frame_b, 5U), 0x80B8U);
    TEST_EQ("crc16/modbus over ASCII \"00\"", modbus_rtu_crc16(check_3030, 2U), 0xA415U);
    TEST_EQ("broadcast write frame", modbus_rtu_crc16(broadcast_write, 6U), reference_crc16(broadcast_write, 6U));
    single[0] = 0x00U;
    TEST_EQ("single byte 0x00", modbus_rtu_crc16(single, 1U), reference_crc16(single, 1U));
    single[0] = 0xA5U;
    TEST_EQ("single byte 0xA5", modbus_rtu_crc16(single, 1U), reference_crc16(single, 1U));

    TEST_EQ("16 bytes 0xFF", modbus_rtu_crc16(all_ff, 16U), reference_crc16(all_ff, 16U));
    TEST_EQ("16 bytes 0x00", modbus_rtu_crc16(all_zero, 16U), reference_crc16(all_zero, 16U));

    /* 查表版与逐位版在所有单字节取值上必须完全一致 */
    {
        uint16_t value;
        uint8_t byte;
        uint16_t mismatches = 0U;
        for (value = 0U; value < 256U; ++value)
        {
            byte = (uint8_t)value;
            if (modbus_rtu_crc16(&byte, 1U) != reference_crc16(&byte, 1U))
            {
                ++mismatches;
            }
        }
        TEST_EQ("table matches bitwise for all 256 single bytes", mismatches, 0U);
    }
}
