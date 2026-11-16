/** @file bmp280.h
 * @brief BMP280 测量和配置协议。
 */
#ifndef BMP280_H
#define BMP280_H
#include <stdint.h>
#include "bmp280_opts.h"
#include "../common/drv_errno.h"
#define BMP280_STATUS_MEASURING 0x08U /**< 测量中 */
#define BMP280_STATUS_IM_UPDATE 0x01U /**< 校准参数复制中 */
/** @brief 读取芯片 ID。
 * @param id 输出值，不可为 NULL；BMP280 为 0x58
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t bmp280_read_id(uint8_t *id);
/** @brief 写软复位命令并使本地校准失效。
 * @return DRV_OK 成功；其他错误来自 PHY
 * @note 复位后 APP 必须等待 NVM 复制完成并重新读取校准；SPI3 需重新启用。
 */
drv_err_t bmp280_reset(void);
/** @brief 读取状态寄存器。
 * @param status 输出状态位，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t bmp280_read_status(uint8_t *status);
/** @brief 读取出厂校准系数。
 * @return DRV_OK 成功；DRV_ERROR 系数无效；其他错误来自 PHY
 * @note APP 须先等待状态 IM_UPDATE 清零。
 */
drv_err_t bmp280_load_calibration(void);
/** @brief 配置待机时间、滤波及 SPI 线数。
 * @param standby 待机编码 0..7
 * @param filter 滤波编码 0..4（关闭、2、4、8、16）
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 * @note 必须处于休眠模式；SPI3 选项在此写入后生效。
 */
drv_err_t bmp280_configure(uint8_t standby, uint8_t filter);
/** @brief 写入过采样和工作模式。
 * @param temperature 温度过采样编码 0..5（跳过、1、2、4、8、16）
 * @param pressure 气压过采样编码 0..5（跳过、1、2、4、8、16）
 * @param mode 0 休眠、1 或 2 强制、3 正常
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t bmp280_set_measurement(uint8_t temperature, uint8_t pressure, uint8_t mode);
/** @brief 突发读取原始温度和压力。
 * @param temperature 输出 20 位原始温度，不可为 NULL
 * @param pressure 输出 20 位原始气压，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t bmp280_read_raw(uint32_t *temperature, uint32_t *pressure);
/** @brief 读取并补偿温度和压力。
 * @param temperature_c 输出摄氏温度，不可为 NULL
 * @param pressure_pa 输出压力 Pa，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 未加载校准；DRV_ERROR 数据不可用；其他错误来自 PHY
 * @note 须启用温度和压力测量；APP 保证转换完成。输出在失败时不改变。
 */
drv_err_t bmp280_read_measurement(double *temperature_c, double *pressure_pa);
#endif /* BMP280_H */
