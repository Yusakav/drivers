/**
 * @file ws2812_app_example.h
 * @brief WS2812 非阻塞状态机示例。
 */
#ifndef WS2812_APP_EXAMPLE_H
#define WS2812_APP_EXAMPLE_H
#include "../../common/drv_errno.h"
/** @brief 示例运行状态。 */
typedef enum {
    WS2812_APP_IDLE = 0, /**< 等待启动 */
    WS2812_APP_INIT, /**< 初始化 */
    WS2812_APP_RUN, /**< 更新像素并发送 */
    WS2812_APP_WAIT, /**< 帧间等待 */
    WS2812_APP_ERROR /**< 错误 */
} ws2812_app_state_t;
/** @brief 初始化状态机变量。
 * @return 无
 */
void ws2812_app_init(void);
/** @brief 从空闲或错误状态启动。
 * @return 无
 */
void ws2812_app_start(void);
/** @brief 周期调度状态及检查超时。
 * @return 无
 * @note APP/BSP 必须提供 app_get_tick_ms；应足够频繁调用。
 */
void ws2812_app_proc(void);
/** @brief 读取状态。
 * @return 当前状态
 */
ws2812_app_state_t ws2812_app_get_state(void);
/** @brief 读取错误。
 * @return 最近错误码
 */
drv_err_t ws2812_app_get_error(void);
#endif /* WS2812_APP_EXAMPLE_H */
