/** @file opt3001_phy.h
 * @brief 用户 I2C 寄存器访问接口。
 */
#ifndef OPT3001_PHY_H
#define OPT3001_PHY_H
#include <stdint.h>
#include "../../common/drv_errno.h"
/** @brief 读取寄存器。
 * @param reg 8 位寄存器地址
 * @param value 输出 16 位主机序值，不可为 NULL
 * @return DRV_OK 成功；其他值为传输错误
 * @note 用户选择 ADDR 对应的 7 位地址，I2C 数据高字节先传。
 */
drv_err_t opt3001_phy_read_reg(uint8_t reg, uint16_t *value);
/** @brief 写入寄存器。
 * @param reg 8 位寄存器地址
 * @param value 16 位主机序值
 * @return DRV_OK 成功；其他值为传输错误
 * @note I2C 数据高字节先传，操作完成后返回。
 */
drv_err_t opt3001_phy_write_reg(uint8_t reg, uint16_t value);
#endif /* OPT3001_PHY_H */
