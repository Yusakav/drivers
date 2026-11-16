/** @file bl0942_app_example.h
 * @brief BL0942 周期读取应用示例。
 */
#ifndef BL0942_APP_EXAMPLE_H
#define BL0942_APP_EXAMPLE_H
#include "../bl0942.h"
/** @brief 应用状态。 */
typedef enum {
    BL0942_APP_IDLE, /**< 空闲 */
    BL0942_APP_INIT, /**< 通信检查 */
    BL0942_APP_RUN, /**< 分步采样 */
    BL0942_APP_WAIT, /**< 周期等待 */
    BL0942_APP_ERROR /**< 错误 */
} bl0942_app_state_t;
/** @brief 初始化应用。
 * @return 无
 */
void bl0942_app_init(void);
/** @brief 启动或重新启动。
 * @return 无
 */
void bl0942_app_start(void);
/** @brief 调度状态机并检查超时。
 * @return 无
 */
void bl0942_app_proc(void);
/** @brief 读取应用状态。
 * @return 当前状态
 */
bl0942_app_state_t bl0942_app_get_state(void);
/** @brief 读取最近错误。
 * @return 错误码
 */
drv_err_t bl0942_app_get_error(void);
/** @brief 获取最近一次采集的原始电参量。
 * @param value 输出结构，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 尚无结果
 * @note SPI 分寄存器读取，不保证属于同一采样周期。
 */
drv_err_t bl0942_app_get_data(bl0942_measurement_t *value);
#endif /* BL0942_APP_EXAMPLE_H */
