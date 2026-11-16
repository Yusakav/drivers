/** @file bmp280_spi_phy.h
 * @brief BMP280 SPI 用户硬件接口。
 */
#ifndef BMP280_SPI_PHY_H
#define BMP280_SPI_PHY_H
#include <stdint.h>
#include "../../common/drv_errno.h"
/** @brief 读取连续寄存器。
 * @param cmd SPI 读取命令字节
 * @param data 输出缓冲，不可为 NULL
 * @param len 字节数
 * @return DRV_OK 成功；其他值为硬件错误
 * @note cmd 已由 Driver 设置读写位；用户控制 CSB、时钟及数据；SPI3 写配置时仍使用四线，之后切换单线双向模式。
 */
drv_err_t bmp280_spi_phy_read(uint8_t cmd, uint8_t *data, uint16_t len);
/** @brief 写单个寄存器。
 * @param cmd SPI 写入命令字节
 * @param value 写入字节
 * @return DRV_OK 成功；其他值为硬件错误
 * @note cmd 已由 Driver 设置读写位；用户控制 CSB、时钟及数据；SPI3 写配置时仍使用四线，之后切换单线双向模式。
 */
drv_err_t bmp280_spi_phy_write(uint8_t cmd, uint8_t value);
#endif /* BMP280_SPI_PHY_H */
