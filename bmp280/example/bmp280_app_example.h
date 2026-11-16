/** @file bmp280_app_example.h
 * @brief BMP280 强制模式周期采样示例。
 */
#ifndef BMP280_APP_EXAMPLE_H
#define BMP280_APP_EXAMPLE_H
#include "../bmp280.h"
/** @brief 应用状态。 */
typedef enum {
    BMP280_APP_IDLE, /**< 空闲 */
    BMP280_APP_INIT, /**< 检测及配置 */
    BMP280_APP_RUN, /**< 开始或检查测量 */
    BMP280_APP_WAIT, /**< 等待指定时间 */
    BMP280_APP_ERROR /**< 错误 */
} bmp280_app_state_t;
/** @brief 初始化状态机。
 * @return 无
 */
void bmp280_app_init(void);
/** @brief 从空闲或错误状态启动。
 * @return 无
 */
void bmp280_app_start(void);
/** @brief 周期执行并检查超时。
 * @return 无
 */
void bmp280_app_proc(void);
/** @brief 获取应用状态。
 * @return 当前状态
 */
bmp280_app_state_t bmp280_app_get_state(void);
/** @brief 获取最后错误。
 * @return 最后错误码
 */
drv_err_t bmp280_app_get_error(void);
/** @brief 获取最新测量。
 * @param temperature_c 输出摄氏温度，不可为 NULL
 * @param pressure_pa 输出压力 Pa，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 没有有效样本
 */
drv_err_t bmp280_app_get_data(double *temperature_c, double *pressure_pa);
#endif /* BMP280_APP_EXAMPLE_H */
