/** @file sht30.h
 * @brief SHT30-DIS I2C 协议接口；调用者负责时序及模式切换。
 */
#ifndef SHT30_H
#define SHT30_H
#include <stdint.h>
#include "sht30_opts.h"
#include "../common/drv_errno.h"
/** @brief 测量重复性，按高、中、低排列。 */
typedef enum { SHT30_HIGH = 0, /**< 高 */ SHT30_MEDIUM, /**< 中 */ SHT30_LOW /**< 低 */ } sht30_repeat_t;
/** @brief 周期采样频率。 */
typedef enum { SHT30_RATE_0_5 = 0, /**< 0.5 Hz */ SHT30_RATE_1, /**< 1 Hz */ SHT30_RATE_2, /**< 2 Hz */ SHT30_RATE_4, /**< 4 Hz */ SHT30_RATE_10 /**< 10 Hz */ } sht30_rate_t;
/** @brief 告警限值类型。 */
typedef enum { SHT30_HIGH_SET = 0, /**< 高限触发 */ SHT30_HIGH_CLEAR, /**< 高限解除 */ SHT30_LOW_CLEAR, /**< 低限解除 */ SHT30_LOW_SET /**< 低限触发 */ } sht30_limit_t;
/** @brief 发送单次测量命令。
 * @param repeat 重复性
 * @param stretch 1 启用时钟延展，0 禁用
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 * @note APP 负责测量等待；启用延展时 PHY 必须支持时钟延展。
 */
drv_err_t sht30_start_single(sht30_repeat_t repeat, uint8_t stretch);
/** @brief 启动周期测量。
 * @param rate 采样频率
 * @param repeat 重复性
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t sht30_start_periodic(sht30_rate_t rate, sht30_repeat_t repeat);
/** @brief 读取测量结果并检查 CRC。
 * @param temperature_c 输出摄氏温度，不可为 NULL
 * @param humidity_pct 输出相对湿度百分比，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_ECRC 校验失败；其他错误来自 PHY
 * @note 周期模式先调用 fetch；未就绪可能返回 PHY 错误。
 */
drv_err_t sht30_read_measurement(float *temperature_c, float *humidity_pct);
/** @brief 发送周期数据读取命令。
 * @return DRV_OK 成功；其他错误来自 PHY
 */
drv_err_t sht30_fetch(void);
/** @brief 停止周期测量；调用者等待至少 1 ms。
 * @return DRV_OK 成功；其他错误来自 PHY
 */
drv_err_t sht30_break_periodic(void);
/** @brief 启动 4 Hz ART 周期测量。
 * @return DRV_OK 成功；其他错误来自 PHY
 */
drv_err_t sht30_start_art(void);
/** @brief 发送软复位；调用者负责复位等待。
 * @return DRV_OK 成功；其他错误来自 PHY
 */
drv_err_t sht30_soft_reset(void);
/** @brief 清除状态标志。
 * @return DRV_OK 成功；其他错误来自 PHY
 */
drv_err_t sht30_clear_status(void);
/** @brief 启用加热器。
 * @return DRV_OK 成功；其他错误来自 PHY
 */
drv_err_t sht30_heater_on(void);
/** @brief 关闭加热器。
 * @return DRV_OK 成功；其他错误来自 PHY
 */
drv_err_t sht30_heater_off(void);
/** @brief 读取状态寄存器并检查 CRC。
 * @param status 输出原始状态位，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_ECRC 校验失败；其他错误来自 PHY
 */
drv_err_t sht30_read_status(uint16_t *status);
/** @brief 写入告警阈值打包字。
 * @param limit 阈值类型
 * @param packed 湿度原始值高 7 位放在位 15..9，温度原始值高 9 位放在位 8..0
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t sht30_write_limit(sht30_limit_t limit, uint16_t packed);
/** @brief 读取告警阈值打包字并检查 CRC。
 * @param limit 阈值类型
 * @param packed 输出阈值，不可为 NULL，格式同写入接口
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_ECRC 校验失败；其他错误来自 PHY
 */
drv_err_t sht30_read_limit(sht30_limit_t limit, uint16_t *packed);
#if SHT30_USE_ALERT_PIN
/**
 * @brief 读取 ALERT 引脚物理电平。
 * @param level 输出 0 或 1，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 * @note 使用前由 APP 初始化 PHY；高电平表示告警条件。
 */
drv_err_t sht30_read_alert_pin(uint8_t *level);
#endif /* SHT30_USE_ALERT_PIN */
#if SHT30_USE_RESET_PIN
/**
 * @brief 设置 nRESET 引脚电平。
 * @param level 0 拉低，1 释放为高电平
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 * @note APP 须先初始化 PHY，拉低至少 1 us，并在释放后等待复位完成。
 */
drv_err_t sht30_set_reset_pin(uint8_t level);
#endif /* SHT30_USE_RESET_PIN */
#endif /* SHT30_H */
