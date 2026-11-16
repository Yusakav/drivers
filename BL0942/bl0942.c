/** @file bl0942.c
 * @brief BL0942 通信帧与原始数据解析。
 */
#include "bl0942.h"
#if BL0942_USE_UART
#include "port/bl0942_uart_phy.h"
#else
#include "port/bl0942_spi_phy.h"
#endif
#include <stddef.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "bl0942.c"
#include "../common/logger.h"
/** @brief 计算命令及字节流的反码和。
 * @param seed 初始和
 * @param data 输入字节
 * @param len 字节数
 * @return 低 8 位反码
 */
static uint8_t checksum(uint8_t seed, const uint8_t *data, uint16_t len)
{
    uint16_t i; uint32_t sum = seed;
    for (i = 0U; i < len; ++i) sum += data[i];
    return (uint8_t)~sum;
}
/** @brief 按选择的硬件接口执行事务。
 * @param tx 输出数据
 * @param tx_len 输出长度
 * @param rx 输入数据，长度为零可为空
 * @param rx_len 输入长度
 * @return PHY 结果
 */
static drv_err_t transfer(const uint8_t *tx, uint16_t tx_len, uint8_t *rx, uint16_t rx_len)
{
#if BL0942_USE_UART
    return bl0942_uart_phy_transfer(tx, tx_len, rx, rx_len);
#else
    return bl0942_spi_phy_transfer(tx, tx_len, rx, rx_len);
#endif
}
/** @brief 将低 24 位转换为带符号值。 */
int32_t bl0942_signed24(uint32_t raw)
{
    raw &= 0xffffffU;
    return (raw & 0x800000U) ? (int32_t)raw - 16777216L : (int32_t)raw;
}
/** @brief 读取寄存器并校验数据。 */
drv_err_t bl0942_read_reg(uint8_t reg, uint32_t *value)
{
    uint8_t tx[2], rx[4]; uint32_t raw; drv_err_t ret;
    if (value == NULL) return DRV_EINVAL;
#if BL0942_USE_UART
    tx[0] = (uint8_t)(0x58U | BL0942_UART_ADDRESS);
#else
    tx[0] = 0x58U;
#endif
    tx[1] = reg; ret = transfer(tx, 2U, rx, 4U); if (ret != DRV_OK) return ret;
    if (checksum((uint8_t)(tx[0] + reg), rx, 3U) != rx[3]) { LOG_W("read checksum error"); return DRV_ECRC; }
#if BL0942_USE_UART
    raw = (uint32_t)rx[0] | ((uint32_t)rx[1] << 8) | ((uint32_t)rx[2] << 16);
#else
    raw = ((uint32_t)rx[0] << 16) | ((uint32_t)rx[1] << 8) | rx[2];
#endif
    *value = raw; return DRV_OK;
}
/** @brief 发送寄存器写帧。 */
drv_err_t bl0942_write_reg(uint8_t reg, uint32_t value)
{
    uint8_t tx[6];
    if (value > 0xffffffU) return DRV_EINVAL;
#if BL0942_USE_UART
    tx[0] = (uint8_t)(0xa8U | BL0942_UART_ADDRESS);
    tx[2] = (uint8_t)value; tx[3] = (uint8_t)(value >> 8); tx[4] = (uint8_t)(value >> 16);
#else
    tx[0] = 0xa8U;
    tx[2] = (uint8_t)(value >> 16); tx[3] = (uint8_t)(value >> 8); tx[4] = (uint8_t)value;
#endif
    tx[1] = reg; tx[5] = checksum(0U, tx, 5U);
    return transfer(tx, 6U, NULL, 0U);
}
/** @brief 发送解锁写保护命令。 */
drv_err_t bl0942_unlock(void) { return bl0942_write_reg(BL0942_REG_USR_WRPROT, 0x55U); }
/** @brief 发送软复位命令。 */
drv_err_t bl0942_reset(void) { return bl0942_write_reg(BL0942_REG_SOFT_RESET, 0x5a5a5aU); }
#if BL0942_USE_UART
/** @brief 将三个小端字节转换为 24 位数值。
 * @param p 三字节输入
 * @return 24 位数值
 */
static uint32_t little24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}
/** @brief 解析 23 字节全参数帧并校验。 */
drv_err_t bl0942_read_packet(bl0942_measurement_t *measurement)
{
    uint8_t tx[2] = {(uint8_t)(0x58U | BL0942_UART_ADDRESS), 0xaaU}, rx[23];
    bl0942_measurement_t result; drv_err_t ret;
    if (measurement == NULL) return DRV_EINVAL;
    ret = transfer(tx, 2U, rx, 23U); if (ret != DRV_OK) return ret;
    if (rx[0] != 0x55U || checksum(tx[0], rx, 22U) != rx[22]) return DRV_ECRC;
    result.current_rms = little24(rx+1); result.voltage_rms = little24(rx+4);
    result.current_fast_rms = little24(rx+7); result.power = bl0942_signed24(little24(rx+10));
    result.energy_count = little24(rx+13); result.frequency = (uint16_t)(rx[16] | ((uint16_t)rx[17] << 8));
    result.status = rx[19]; *measurement = result; return DRV_OK;
}
#else
/** @brief 重置 SPI 接口帧同步。 */
drv_err_t bl0942_spi_reset(void)
{
    const uint8_t tx[6] = {0xffU,0xffU,0xffU,0xffU,0xffU,0xffU};
    return transfer(tx, 6U, NULL, 0U);
}
#endif
