/** @file bl0942.h
 * @brief BL0942 电能计量协议，返回未经电路缩放的原始寄存器值。
 */
#ifndef BL0942_H
#define BL0942_H
#include <stdint.h>
#include "bl0942_opts.h"
#include "../common/drv_errno.h"
#define BL0942_REG_I_WAVE 0x01U /**< 电流波形 */
#define BL0942_REG_V_WAVE 0x02U /**< 电压波形 */
#define BL0942_REG_I_RMS 0x03U /**< 电流有效值 */
#define BL0942_REG_V_RMS 0x04U /**< 电压有效值 */
#define BL0942_REG_I_FAST_RMS 0x05U /**< 快速电流有效值 */
#define BL0942_REG_WATT 0x06U /**< 有功功率 */
#define BL0942_REG_CF_CNT 0x07U /**< 电能脉冲计数 */
#define BL0942_REG_FREQ 0x08U /**< 频率 */
#define BL0942_REG_STATUS 0x09U /**< 状态 */
#define BL0942_REG_I_RMSOS 0x12U /**< 电流偏移 */
#define BL0942_REG_WA_CREEP 0x14U /**< 防潜动阈值 */
#define BL0942_REG_I_FAST_RMS_TH 0x15U /**< 过流阈值 */
#define BL0942_REG_I_FAST_RMS_CYC 0x16U /**< 快速电流刷新周期 */
#define BL0942_REG_FREQ_CYC 0x17U /**< 频率刷新周期 */
#define BL0942_REG_OT_FUNX 0x18U /**< 输出配置 */
#define BL0942_REG_MODE 0x19U /**< 工作模式 */
#define BL0942_REG_GAIN_CR 0x1aU /**< 电流增益 */
#define BL0942_REG_SOFT_RESET 0x1cU /**< 软件复位 */
#define BL0942_REG_USR_WRPROT 0x1dU /**< 写保护 */
/** @brief UART 全参数包原始数据；不包含波形。 */
typedef struct {
    uint32_t current_rms; /**< 电流原始值 */
    uint32_t voltage_rms; /**< 电压原始值 */
    uint32_t current_fast_rms; /**< 快速电流原始值 */
    int32_t power; /**< 24 位有符号功率原始值 */
    uint32_t energy_count; /**< 电能计数 */
    uint16_t frequency; /**< 频率原始值 */
    uint8_t status; /**< 状态低 8 位 */
} bl0942_measurement_t;
/** @brief 读取 24 位寄存器。
 * @param reg 寄存器地址
 * @param value 输出原始值，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_ECRC 校验失败；其他错误来自 PHY
 */
drv_err_t bl0942_read_reg(uint8_t reg, uint32_t *value);
/** @brief 写 24 位寄存器。
 * @param reg 寄存器地址
 * @param value 24 位数据
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 * @note 用户寄存器写入前由调用者解锁；成功返回仅表示 PHY 发送成功。
 */
drv_err_t bl0942_write_reg(uint8_t reg, uint32_t value);
/** @brief 解除用户寄存器写保护。
 * @return DRV_OK 发送成功；其他错误来自 PHY
 */
drv_err_t bl0942_unlock(void);
/** @brief 写入芯片软复位命令。
 * @return DRV_OK 发送成功；其他错误来自 PHY
 * @note APP 控制复位后等待和重新配置。
 */
drv_err_t bl0942_reset(void);
/** @brief 将寄存器低 24 位解释为有符号数。
 * @param raw 寄存器原始值
 * @return 有符号数值
 */
int32_t bl0942_signed24(uint32_t raw);
#if BL0942_USE_UART
/** @brief 请求并读取 UART 全参数包。
 * @param measurement 输出结果，不可为 NULL；失败时不修改
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_ECRC 格式或校验错误；其他错误来自 PHY
 */
drv_err_t bl0942_read_packet(bl0942_measurement_t *measurement);
#endif /* BL0942_USE_UART */
#if BL0942_USE_SPI
/** @brief SPI 发送 6 个 FF 复位接口。
 * @return DRV_OK 发送成功；其他错误来自 PHY
 */
drv_err_t bl0942_spi_reset(void);
#endif /* BL0942_USE_SPI */
#endif /* BL0942_H */
