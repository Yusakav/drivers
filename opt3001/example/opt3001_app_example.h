/** @file opt3001_app_example.h
 * @brief OPT3001 非阻塞采集示例。
 */
#ifndef OPT3001_APP_EXAMPLE_H
#define OPT3001_APP_EXAMPLE_H
#include "../opt3001.h"
/** @brief 应用状态。 */
typedef enum {
    OPT3001_APP_IDLE, /**< 未启动 */
    OPT3001_APP_INIT, /**< 检测并配置 */
    OPT3001_APP_RUN, /**< 检查转换并读取 */
    OPT3001_APP_WAIT, /**< 等待下次检查 */
    OPT3001_APP_ERROR /**< 错误 */
} opt3001_app_state_t;
/** @brief 初始化应用变量。
 * @return 无
 */
void opt3001_app_init(void);
/** @brief 从空闲或错误状态启动。
 * @return 无
 */
void opt3001_app_start(void);
/** @brief 推进状态机并统一处理计时。
 * @return 无
 */
void opt3001_app_proc(void);
/** @brief 获取状态。
 * @return 应用状态
 */
opt3001_app_state_t opt3001_app_get_state(void);
/** @brief 获取最近错误。
 * @return 错误码，成功时为 DRV_OK
 */
drv_err_t opt3001_app_get_error(void);
/** @brief 获取最近有效照度。
 * @param lux 输出 lux，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 无有效数据
 */
drv_err_t opt3001_app_get_lux(float *lux);
#endif /* OPT3001_APP_EXAMPLE_H */
