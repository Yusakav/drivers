/** @file bmp280.c
 * @brief BMP280 寄存器协议和出厂参数补偿。
 */
#include "bmp280.h"
#if BMP280_USE_I2C
#include "port/bmp280_i2c_phy.h"
#else
#include "port/bmp280_spi_phy.h"
#endif
#include <stddef.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "bmp280.c"
#include "../common/logger.h"
#define BMP280_REG_CALIB 0x88U /**< 校准参数起始地址 */
#define BMP280_REG_ID 0xd0U /**< 芯片 ID */
#define BMP280_REG_RESET 0xe0U /**< 软复位 */
#define BMP280_REG_STATUS 0xf3U /**< 状态 */
#define BMP280_REG_CTRL 0xf4U /**< 过采样与模式 */
#define BMP280_REG_CONFIG 0xf5U /**< 待机和滤波 */
#define BMP280_REG_DATA 0xf7U /**< 测量值起始地址 */
/** @brief 校准系数，索引依次为 T1..T3、P1..P9。 */
static int32_t calibration[12];
static uint8_t calibration_valid;
/** @brief 读取连续寄存器，SPI 读位由此设置。
 * @param reg 原始地址
 * @param data 接收缓冲
 * @param len 字节数
 * @return PHY 结果
 */
static drv_err_t read_regs(uint8_t reg, uint8_t *data, uint16_t len)
{
#if BMP280_USE_I2C
    return bmp280_i2c_phy_read(reg, data, len);
#else
    return bmp280_spi_phy_read((uint8_t)(reg | 0x80U), data, len);
#endif
}
/** @brief 写入寄存器，SPI 写位由此设置。
 * @param reg 原始地址
 * @param value 写入值
 * @return PHY 结果
 */
static drv_err_t write_reg(uint8_t reg, uint8_t value)
{
#if BMP280_USE_I2C
    return bmp280_i2c_phy_write(reg, value);
#else
    return bmp280_spi_phy_write((uint8_t)(reg & 0x7fU), value);
#endif
}
/** @brief 读取器件 ID。 */
drv_err_t bmp280_read_id(uint8_t *id)
{
    if (id == NULL) return DRV_EINVAL;
    return read_regs(BMP280_REG_ID, id, 1U);
}
/** @brief 发送软复位并清除本地校准状态。 */
drv_err_t bmp280_reset(void)
{
    calibration_valid = 0U;
    return write_reg(BMP280_REG_RESET, 0xb6U);
}
/** @brief 读取测量及 NVM 状态。 */
drv_err_t bmp280_read_status(uint8_t *status)
{
    if (status == NULL) return DRV_EINVAL;
    return read_regs(BMP280_REG_STATUS, status, 1U);
}
/** @brief 获取并解析出厂参数。 */
drv_err_t bmp280_load_calibration(void)
{
    uint8_t data[24], i; int32_t parsed[12]; drv_err_t ret;
    calibration_valid = 0U;
    ret = read_regs(BMP280_REG_CALIB, data, 24U); if (ret != DRV_OK) return ret;
    for (i = 0U; i < 12U; ++i) {
        uint16_t value = (uint16_t)((uint16_t)data[2U*i] | ((uint16_t)data[2U*i+1U] << 8));
        parsed[i] = (i == 0U || i == 3U || value < 0x8000U) ? (int32_t)value : (int32_t)value - 65536L;
    }
    if (parsed[0] == 0 || parsed[3] == 0 || parsed[0] == 65535 || parsed[3] == 65535) { LOG_E("invalid calibration"); return DRV_ERROR; }
    for (i = 0U; i < 12U; ++i) calibration[i] = parsed[i];
    calibration_valid = 1U; return DRV_OK;
}
/** @brief 写入待机、滤波和 SPI 三线选项。 */
drv_err_t bmp280_configure(uint8_t standby, uint8_t filter)
{
    if (standby > 7U || filter > 4U) return DRV_EINVAL;
    return write_reg(BMP280_REG_CONFIG, (uint8_t)((standby << 5) | (filter << 2) | BMP280_USE_SPI3));
}
/** @brief 设置过采样与测量模式。 */
drv_err_t bmp280_set_measurement(uint8_t temperature, uint8_t pressure, uint8_t mode)
{
    if (temperature > 5U || pressure > 5U || mode > 3U) return DRV_EINVAL;
    return write_reg(BMP280_REG_CTRL, (uint8_t)((temperature << 5) | (pressure << 2) | mode));
}
/** @brief 一次突发读取原始温度和气压。 */
drv_err_t bmp280_read_raw(uint32_t *temperature, uint32_t *pressure)
{
    uint8_t d[6]; drv_err_t ret;
    if (temperature == NULL || pressure == NULL) return DRV_EINVAL;
    ret = read_regs(BMP280_REG_DATA, d, 6U); if (ret != DRV_OK) return ret;
    *pressure = ((uint32_t)d[0] << 12) | ((uint32_t)d[1] << 4) | (d[2] >> 4);
    *temperature = ((uint32_t)d[3] << 12) | ((uint32_t)d[4] << 4) | (d[5] >> 4);
    return DRV_OK;
}
/** @brief 使用 Bosch 双精度补偿公式处理最新原始数据。 */
drv_err_t bmp280_read_measurement(double *temperature_c, double *pressure_pa)
{
    uint32_t raw_t, raw_p; double a, b, fine, temp, pressure; drv_err_t ret;
    if (temperature_c == NULL || pressure_pa == NULL) return DRV_EINVAL;
    if (!calibration_valid) return DRV_EBUSY;
    ret = bmp280_read_raw(&raw_t, &raw_p); if (ret != DRV_OK) return ret;
    if (raw_t == 0x80000U || raw_p == 0x80000U) return DRV_ERROR;
    a = ((double)raw_t / 16384.0 - calibration[0] / 1024.0) * calibration[1];
    b = ((double)raw_t / 131072.0 - calibration[0] / 8192.0);
    b = b * b * calibration[2]; fine = (double)(int32_t)(a + b); temp = (a + b) / 5120.0;
    a = fine / 2.0 - 64000.0;
    b = a * a * calibration[8] / 32768.0 + a * calibration[7] * 2.0;
    b = b / 4.0 + calibration[6] * 65536.0;
    a = (calibration[5] * a * a / 524288.0 + calibration[4] * a) / 524288.0;
    a = (1.0 + a / 32768.0) * calibration[3];
    if (a == 0.0) return DRV_ERROR;
    pressure = (1048576.0 - raw_p - b / 4096.0) * 6250.0 / a;
    a = calibration[11] * pressure * pressure / 2147483648.0;
    b = pressure * calibration[10] / 32768.0;
    pressure += (a + b + calibration[9]) / 16.0;
    *temperature_c = temp; *pressure_pa = pressure; return DRV_OK;
}
