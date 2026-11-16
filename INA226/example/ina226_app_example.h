/**
 * @file ina226_app_example.h
 * @brief INA226 周期采集状态机示例
 */
#ifndef INA226_APP_EXAMPLE_H
#define INA226_APP_EXAMPLE_H
#include "../ina226.h"
/** @brief 应用状态 */
typedef enum {
    INA226_APP_IDLE = 0, /**< 等待启动 */
    INA226_APP_INIT,     /**< 检测、配置和校准 */
    INA226_APP_RUN,      /**< 读取测量数据 */
    INA226_APP_WAIT,     /**< 等待下次采集 */
    INA226_APP_ERROR     /**< 错误，允许重新启动 */
} ina226_app_state_t;
/** @brief 初始化应用状态变量
 * @return 无
 */
void ina226_app_init(void);
/** @brief 从空闲或错误状态启动
 * @return 无
 */
void ina226_app_start(void);
/** @brief 周期处理状态与统一超时检查
 * @return 无
 */
void ina226_app_proc(void);
/** @brief 获取当前状态
 * @return 应用状态
 */
ina226_app_state_t ina226_app_get_state(void);
/** @brief 获取最后一次错误
 * @return DRV_OK 或最后一次错误
 */
drv_err_t ina226_app_get_error(void);
/** @brief 获取最近一次成功采样
 * @param value 输出测量值，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 尚无有效数据
 */
drv_err_t ina226_app_get_measurement(ina226_measurement_t *value);
#endif /* INA226_APP_EXAMPLE_H */
