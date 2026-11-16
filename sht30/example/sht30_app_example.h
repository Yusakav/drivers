/** @file sht30_app_example.h
 * @brief SHT30 单次测量状态机示例。
 */
#ifndef SHT30_APP_EXAMPLE_H
#define SHT30_APP_EXAMPLE_H
#include "../sht30.h"
/** @brief 应用状态。 */
typedef enum { SHT30_APP_IDLE, /**< 空闲 */ SHT30_APP_INIT, /**< 初始化 */ SHT30_APP_RUN, /**< 执行命令 */ SHT30_APP_MEASURE_WAIT, /**< 等待测量 */ SHT30_APP_PERIOD_WAIT, /**< 等待周期 */ SHT30_APP_ERROR /**< 错误 */ } sht30_app_state_t;
/** @brief 初始化状态机。
 * @return 无
 */
void sht30_app_init(void);
/** @brief 从空闲或错误状态启动。
 * @return 无
 */
void sht30_app_start(void);
/** @brief 处理状态并统一检查计时。
 * @return 无
 */
void sht30_app_proc(void);
/** @brief 获取状态。
 * @return 当前状态
 */
sht30_app_state_t sht30_app_get_state(void);
/** @brief 获取最近错误。
 * @return 最近错误码
 */
drv_err_t sht30_app_get_error(void);
/** @brief 获取最新测量。
 * @param temperature_c 输出温度，单位摄氏度，不可为 NULL
 * @param humidity_pct 输出湿度百分比，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 暂无结果
 */
drv_err_t sht30_app_get_data(float *temperature_c, float *humidity_pct);
#endif /* SHT30_APP_EXAMPLE_H */
