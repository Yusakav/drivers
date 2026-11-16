/** @file sht30_phy.h
 * @brief 用户 I2C 适配接口。
 */
#ifndef SHT30_PHY_H
#define SHT30_PHY_H
#include <stdint.h>
#include "../sht30_opts.h"
#include "../../common/drv_errno.h"
/** @brief 向选定器件发送数据并完成事务。
 * @param data 输入字节，不可为 NULL
 * @param len 字节数
 * @return DRV_OK 事务成功，其他值表示传输错误
 * @note 用户按 ADDR 引脚选择 7 位地址 0x44 或 0x45。
 */
drv_err_t sht30_phy_write(const uint8_t *data, uint16_t len);
/** @brief 从选定器件接收数据并完成事务。
 * @param data 输出字节，不可为 NULL
 * @param len 字节数
 * @return DRV_OK 事务成功，其他值表示传输错误或 NACK
 * @note 若使用延展模式，底层必须支持 I2C 时钟延展。
 */
drv_err_t sht30_phy_read(uint8_t *data, uint16_t len);
#if SHT30_USE_ALERT_PIN
/**
 * @brief 将 MCU 侧 ALERT 配置为输入。
 * @return DRV_OK 成功；其他值为硬件错误
 */
drv_err_t sht30_phy_alert_init(void);
/**
 * @brief 读取传感器 ALERT 输出电平。
 * @param level 输出物理电平 0 或 1，不可为 NULL
 * @return DRV_OK 成功；其他值为硬件错误
 */
drv_err_t sht30_phy_alert_read(uint8_t *level);
#endif /* SHT30_USE_ALERT_PIN */
#if SHT30_USE_RESET_PIN
/**
 * @brief 初始化 MCU 的 nRESET 输出并释放为高电平。
 * @return DRV_OK 成功；其他值为硬件错误
 */
drv_err_t sht30_phy_reset_init(void);
/**
 * @brief 设置 nRESET 物理电平。
 * @param level 0 拉低复位，1 释放为高电平
 * @return DRV_OK 成功；其他值为硬件错误
 */
drv_err_t sht30_phy_reset_write(uint8_t level);
#endif /* SHT30_USE_RESET_PIN */
#endif /* SHT30_PHY_H */
