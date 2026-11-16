/** @file opt3001_app_example.c
 * @brief 自动量程连续测量示例。
 */
#include "opt3001_app_example.h"
#include <stddef.h>
#include <stdint.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "opt3001_app_example.c"
#include "../../common/logger.h"
/** @brief 读取 APP/BSP 提供的毫秒计数。
 * @return 32 位毫秒计数
 */
extern uint32_t app_get_tick_ms(void);
#define OPT3001_APP_POLL_MS 100U /**< 检查转换状态的间隔 */
#define OPT3001_APP_TIMEOUT_MS 1500U /**< 允许无新结果的最长时间 */
static const opt3001_config_t config = {12U, 1U, 2U, 1U, 0U, 0U, 0U};
static opt3001_app_state_t task_state, last_state;
static uint8_t sub_step, valid;
static uint32_t state_entry_ms, state_timeout_ms, last_result_ms;
static drv_err_t last_error;
static float latest_lux;
/** @brief 设置状态计时，0 表示关闭。
 * @param ms 超时毫秒数
 */
static void set_state_timeout(uint32_t ms)
{
    state_entry_ms = app_get_tick_ms(); state_timeout_ms = ms;
}
/** @brief 切换状态并重置子步骤。
 * @param state 目标状态
 * @param ms 该状态计时毫秒数
 */
static void set_state(opt3001_app_state_t state, uint32_t ms)
{
    if (state == task_state) return;
    last_state = task_state; task_state = state; sub_step = 0U;
    set_state_timeout(ms); LOG_D("state %d -> %d", (int)last_state, (int)state);
}
/** @brief 保存错误、清除有效数据并进入错误状态。
 * @param err 错误码
 */
static void fail(drv_err_t err)
{
    last_error = err; valid = 0U; LOG_E("operation failed: %d", (int)err);
    set_state(OPT3001_APP_ERROR, 0U);
}
/** @brief 分步检查 ID 并配置连续测量。 */
static void process_state_init(void)
{
    drv_err_t ret;
    if (sub_step == 0U) { ret = opt3001_check_id(); if (ret == DRV_OK) ++sub_step; }
    else { ret = opt3001_configure(&config); if (ret == DRV_OK) { last_result_ms = app_get_tick_ms(); set_state(OPT3001_APP_WAIT, OPT3001_APP_POLL_MS); } }
    if (ret != DRV_OK) fail(ret);
}
/** @brief 检查状态，转换完成后读取照度。 */
static void process_state_run(void)
{
    uint16_t status, raw; float lux; drv_err_t ret = opt3001_read_status(&status);
    if (ret != DRV_OK) { fail(ret); return; }
    if (status & OPT3001_STATUS_READY) {
        if (status & OPT3001_STATUS_OVF) { fail(DRV_ERROR); return; }
        ret = opt3001_read_result(&raw);
        if (ret == DRV_OK) ret = opt3001_result_to_lux(raw, &config, &lux);
        if (ret != DRV_OK) { fail(ret); return; }
        latest_lux = lux; valid = 1U; last_result_ms = app_get_tick_ms();
    }
    set_state(OPT3001_APP_WAIT, OPT3001_APP_POLL_MS);
}
/** @brief 重置应用状态变量。 */
void opt3001_app_init(void)
{
    task_state = OPT3001_APP_IDLE; last_state = OPT3001_APP_IDLE; sub_step = 0U;
    valid = 0U; last_error = DRV_OK; last_result_ms = app_get_tick_ms(); set_state_timeout(0U);
    LOG_I("application initialized");
}
/** @brief 请求启动应用。 */
void opt3001_app_start(void)
{
    if (task_state == OPT3001_APP_IDLE || task_state == OPT3001_APP_ERROR) {
        valid = 0U; last_error = DRV_OK; set_state(OPT3001_APP_INIT, 0U);
    }
}
/** @brief 检查状态和采样超时并调度应用。 */
void opt3001_app_proc(void)
{
    uint32_t now = app_get_tick_ms();
    if ((task_state == OPT3001_APP_RUN || task_state == OPT3001_APP_WAIT) && (uint32_t)(now - last_result_ms) >= OPT3001_APP_TIMEOUT_MS) { fail(DRV_ETIMEOUT); return; }
    if (state_timeout_ms && (uint32_t)(now - state_entry_ms) >= state_timeout_ms) {
        if (task_state == OPT3001_APP_WAIT) set_state(OPT3001_APP_RUN, 0U);
        else fail(DRV_ETIMEOUT);
        return;
    }
    switch (task_state) {
    case OPT3001_APP_INIT: process_state_init(); break;
    case OPT3001_APP_RUN: process_state_run(); break;
    case OPT3001_APP_IDLE: case OPT3001_APP_WAIT: case OPT3001_APP_ERROR: break;
    default: fail(DRV_ERROR); break;
    }
}
/** @brief 获取应用状态。 */
opt3001_app_state_t opt3001_app_get_state(void) { return task_state; }
/** @brief 获取最近错误。 */
drv_err_t opt3001_app_get_error(void) { return last_error; }
/** @brief 获取上次成功结果。 */
drv_err_t opt3001_app_get_lux(float *lux)
{
    if (lux == NULL) return DRV_EINVAL;
    if (!valid) return DRV_EBUSY;
    *lux = latest_lux; return DRV_OK;
}
