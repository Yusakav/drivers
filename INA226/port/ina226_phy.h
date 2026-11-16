/**
 * @file ina226_phy.h
 * @brief 用户实现的 INA226 I2C 寄存器传输接口
 */
#ifndef INA226_PHY_H
#define INA226_PHY_H
#include <stdint.h>
#include "../../common/drv_errno.h"
/**
 * @brief 读取一个 16 位寄存器
 * @param reg 寄存器地址
 * @param value 输出主机序数值，不可为 NULL
 * @return DRV_OK 传输完成；其他值表示硬件错误
 * @note 用户选择实际 7 位设备地址；I2C 数据为高字节在前。
 */
drv_err_t ina226_phy_read_reg(uint8_t reg, uint16_t *value);
/**
 * @brief 写入一个 16 位寄存器
 * @param reg 寄存器地址
 * @param value 主机序数值
 * @return DRV_OK 传输完成；其他值表示硬件错误
 * @note I2C 先发送寄存器地址，再发送高字节和低字节。
 */
drv_err_t ina226_phy_write_reg(uint8_t reg, uint16_t value);
#endif /* INA226_PHY_H */
