/**
 * @file device_app.h
 * @author Yusakav (YusakaVivy@gmail.com)
 * @brief 
 * @version 0.1
 * @date 2026-11-14
 * 
 * @copyright Copyright (c) 2026
 * 
 */

#ifndef DEVICE_APP_H
#define DEVICE_APP_H
#include "../common/drv_errno.h"
#include <stdint.h>
/** @brief APP 主状态，具体执行由对应 process_state_xxx() 完成。 */
typedef enum {
    DEVICE_APP_IDLE = 0,  /**< 空闲 */
    DEVICE_APP_INIT,  /**< 初始化 */
    DEVICE_APP_RUN,  /**< 执行应用业务 */
    DEVICE_APP_WAIT,  /**< 等待指定间隔 */
    DEVICE_APP_ERROR  /**< 错误状态 */
} device_app_state_t;
/**
 * @brief 初始化应用状态机
 * @return 无
 * @note 重置状态变量；不初始化 MCU 硬件。
 */
void device_app_init(void);
/**
 * @brief 请求启动应用流程
 * @return 无
 * @note 仅从 IDLE 或 ERROR 状态进入 INIT。
 */
void device_app_start(void);
/**
 * @brief 周期执行一次应用状态机
 * @return 无
 * @note 统一检查超时，并只调度当前状态处理函数。
 */
void device_app_proc(void);
/**
 * @brief 读取当前应用状态
 * @return device_app_state_t 当前状态
 * @note 不修改状态机。
 */
device_app_state_t device_app_get_state(void);
/**
 * @brief 获取最后一次错误码
 * @return drv_err_t 最近一次错误
 * @note 错误由 APP 按实际业务维护。
 */
drv_err_t device_app_get_error(void);

#endif /* DEVICE_APP_H */
