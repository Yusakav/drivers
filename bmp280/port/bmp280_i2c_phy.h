/** @file bmp280_i2c_phy.h
 * @brief BMP280 I2C 用户硬件接口。
 */
#ifndef BMP280_I2C_PHY_H
#define BMP280_I2C_PHY_H
#include <stdint.h>
#include "../../common/drv_errno.h"
/** @brief 读取连续寄存器。
 * @param cmd 寄存器地址
 * @param data 输出缓冲，不可为 NULL
 * @param len 字节数
 * @return DRV_OK 成功；其他值为硬件错误
 * @note 寄存器地址为完整 8 位地址；用户选择 I2C 7 位地址 0x76 或 0x77。
 */
drv_err_t bmp280_i2c_phy_read(uint8_t cmd, uint8_t *data, uint16_t len);
/** @brief 写单个寄存器。
 * @param cmd 寄存器地址
 * @param value 写入字节
 * @return DRV_OK 成功；其他值为硬件错误
 * @note 寄存器地址为完整 8 位地址；用户选择 I2C 7 位地址 0x76 或 0x77。
 */
drv_err_t bmp280_i2c_phy_write(uint8_t cmd, uint8_t value);
#endif /* BMP280_I2C_PHY_H */
