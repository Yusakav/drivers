/**
 * @file ws2812_app_example.c
 * @brief WS2812 非阻塞状态机示例，复用现有驱动接口。
 * @note CH582M 现有 PHY 启动 DMA 后即报告完成；帧间等待不是硬件完成确认。
 */
#include "ws2812_app_example.h"
#include "../ws2812.h"
#include <stdint.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "ws2812_app_example.c"
#include "../../common/logger.h"
/** @brief 获取 APP/BSP 毫秒计数。
 * @return 32 位毫秒 tick
 */
extern uint32_t app_get_tick_ms(void);
#define WS2812_APP_LED_COUNT 1U /**< 示例 LED 数量 */
#define WS2812_APP_PERIOD_MS 1000U /**< 帧间隔，毫秒 */
static ws2812_app_state_t task_state, last_state;
static uint8_t sub_step;
static uint32_t state_entry_ms, state_timeout_ms;
static drv_err_t last_error;
static ws2812_t strip;
static ws2812_rgb_t pixels[WS2812_APP_LED_COUNT];
/** @brief 设置状态计时。
 * @param ms 超时时间，0 禁用
 */
static void set_state_timeout(uint32_t ms)
{
    state_entry_ms = app_get_tick_ms(); state_timeout_ms = ms;
}
/** @brief 切换状态并重置子步骤。
 * @param state 目标状态
 * @param ms 状态超时时间，单位毫秒
 */
static void set_state(ws2812_app_state_t state, uint32_t ms)
{
    if (state == task_state) return;
    last_state = task_state; task_state = state; sub_step = 0U;
    set_state_timeout(ms);
    LOG_D("state %d -> %d", (int)last_state, (int)task_state);
}
/** @brief 记录驱动错误并进入错误状态。
 * @param error 现有驱动返回码
 */
static void fail(ws2812_ret_t error)
{
    last_error = (error == WS2812_RET_BUSY) ? DRV_EBUSY : DRV_ERROR;
    LOG_E("driver error: %d", (int)error);
    set_state(WS2812_APP_ERROR, 0U);
}
/** @brief 初始化像素和选中的后端。 */
static void process_state_init(void)
{
    ws2812_config_t config = {pixels, WS2812_APP_LED_COUNT, WS2812_ORDER_GRB};
    ws2812_ret_t ret = ws2812_init(&strip, &config);
    if (ret != WS2812_OK) { fail(ret); return; }
    set_state(WS2812_APP_RUN, 0U);
}
/** @brief 设置颜色并启动发送。 */
static void process_state_run(void)
{
    ws2812_ret_t ret;
    switch (sub_step) {
    case 0U:
        ret = ws2812_fill_rgb(&strip, 0U, 32U, 0U);
        if (ret != WS2812_OK) { fail(ret); return; }
        sub_step = 1U;
        break;
    case 1U:
        ret = ws2812_show(&strip);
        if (ret != WS2812_OK) { fail(ret); return; }
        set_state(WS2812_APP_WAIT, WS2812_APP_PERIOD_MS);
        break;
    default:
        fail(WS2812_RET_PARAM);
        break;
    }
}
/** @brief 初始化示例状态。 */
void ws2812_app_init(void)
{
    task_state = WS2812_APP_IDLE; last_state = WS2812_APP_IDLE;
    sub_step = 0U; last_error = DRV_OK; set_state_timeout(0U);
    LOG_I("application initialized");
}
/** @brief 启动示例。 */
void ws2812_app_start(void)
{
    if (task_state == WS2812_APP_IDLE || task_state == WS2812_APP_ERROR) {
        last_error = DRV_OK; set_state(WS2812_APP_INIT, 0U);
    }
}
/** @brief 检查状态超时并调度处理函数。 */
void ws2812_app_proc(void)
{
    if (state_timeout_ms != 0U && (uint32_t)(app_get_tick_ms() - state_entry_ms) >= state_timeout_ms) {
        if (task_state == WS2812_APP_WAIT) set_state(WS2812_APP_RUN, 0U);
        else { last_error = DRV_ETIMEOUT; set_state(WS2812_APP_ERROR, 0U); }
        return;
    }
    switch (task_state) {
    case WS2812_APP_INIT: process_state_init(); break;
    case WS2812_APP_RUN: process_state_run(); break;
    case WS2812_APP_IDLE: case WS2812_APP_WAIT: case WS2812_APP_ERROR: break;
    default: last_error = DRV_ERROR; set_state(WS2812_APP_ERROR, 0U); break;
    }
}
/** @brief 获取当前状态。 */
ws2812_app_state_t ws2812_app_get_state(void) { return task_state; }
/** @brief 获取最近错误。 */
drv_err_t ws2812_app_get_error(void) { return last_error; }
