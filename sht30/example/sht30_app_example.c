/** @file sht30_app_example.c
 * @brief 非阻塞单次测量状态机示例。
 */
#include "sht30_app_example.h"
#include "../sht30_opts.h"
#if SHT30_USE_ALERT_PIN || SHT30_USE_RESET_PIN
#include "../port/sht30_phy.h"
#endif
#include <stddef.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "sht30_app_example.c"
#include "../../common/logger.h"
/** @brief APP 提供的毫秒计数。
 * @return 毫秒 tick
 */
extern uint32_t app_get_tick_ms(void);
#define SHT30_APP_MEASURE_MS 15U /**< 高重复性最大测量时间 ms */
#define SHT30_APP_PERIOD_MS 1000U /**< 每次读取后的等待时间 ms */
static sht30_app_state_t task_state, last_state;
static uint8_t sub_step, valid;
static uint32_t state_entry_ms, state_timeout_ms;
static drv_err_t last_error;
static float temperature, humidity;
/** @brief 设置状态计时。 */
static void set_state_timeout(uint32_t ms)
{
    state_timeout_ms = ms; state_entry_ms = app_get_tick_ms();
}
/** @brief 更新状态并记录起始时间。 */
static void set_state(sht30_app_state_t state, uint32_t ms)
{
    if (state == task_state) return;
    last_state = task_state; task_state = state; sub_step = 0U;
    set_state_timeout(ms);
    LOG_D("state %d -> %d", (int)last_state, (int)state);
}
/** @brief 保存错误并停止流程。 */
static void fail(drv_err_t err)
{
    valid = 0U; last_error = err; LOG_E("operation failed: %d", (int)err);
    set_state(SHT30_APP_ERROR, 0U);
}
/** @brief 初始化流程，转入测量。 */
static void process_state_init(void)
{
#if SHT30_USE_ALERT_PIN || SHT30_USE_RESET_PIN
    drv_err_t ret;
#endif
#if SHT30_USE_ALERT_PIN
    ret = sht30_phy_alert_init();
    if (ret != DRV_OK) { fail(ret); return; }
#endif
#if SHT30_USE_RESET_PIN
    ret = sht30_phy_reset_init();
    if (ret != DRV_OK) { fail(ret); return; }
#endif
    set_state(SHT30_APP_RUN, 0U);
}
/** @brief 按子步骤启动或读取单次测量。 */
static void process_state_run(void)
{
    drv_err_t ret;
    if (sub_step == 0U) {
        ret = sht30_start_single(SHT30_HIGH, 0U);
        if (ret != DRV_OK) { fail(ret); return; }
        set_state(SHT30_APP_MEASURE_WAIT, SHT30_APP_MEASURE_MS);
    } else if (sub_step == 1U) {
        ret = sht30_read_measurement(&temperature, &humidity);
        if (ret != DRV_OK) { fail(ret); return; }
        valid = 1U; set_state(SHT30_APP_PERIOD_WAIT, SHT30_APP_PERIOD_MS);
    } else fail(DRV_ERROR);
}
/** @brief 初始化应用状态。 */
void sht30_app_init(void)
{
    task_state = SHT30_APP_IDLE; last_state = SHT30_APP_IDLE; sub_step = 0U;
    valid = 0U; last_error = DRV_OK; set_state_timeout(0U);
    LOG_I("application initialized");
}
/** @brief 启动或重启应用。 */
void sht30_app_start(void)
{
    if (task_state == SHT30_APP_IDLE || task_state == SHT30_APP_ERROR) {
        valid = 0U; last_error = DRV_OK; set_state(SHT30_APP_INIT, 0U);
    }
}
/** @brief 状态计时与任务调度。 */
void sht30_app_proc(void)
{
    if (state_timeout_ms != 0U && (uint32_t)(app_get_tick_ms() - state_entry_ms) >= state_timeout_ms) {
        if (task_state == SHT30_APP_MEASURE_WAIT) { set_state(SHT30_APP_RUN, 0U); sub_step = 1U; }
        else if (task_state == SHT30_APP_PERIOD_WAIT) set_state(SHT30_APP_RUN, 0U);
        else fail(DRV_ETIMEOUT);
        return;
    }
    switch (task_state) {
    case SHT30_APP_INIT: process_state_init(); break;
    case SHT30_APP_RUN: process_state_run(); break;
    case SHT30_APP_IDLE: case SHT30_APP_MEASURE_WAIT: case SHT30_APP_PERIOD_WAIT: case SHT30_APP_ERROR: break;
    default: fail(DRV_ERROR); break;
    }
}
/** @brief 返回应用状态。 */
sht30_app_state_t sht30_app_get_state(void) { return task_state; }
/** @brief 返回最近错误。 */
drv_err_t sht30_app_get_error(void) { return last_error; }
/** @brief 返回最近有效测量。 */
drv_err_t sht30_app_get_data(float *temperature_c, float *humidity_pct)
{
    if (temperature_c == NULL || humidity_pct == NULL) return DRV_EINVAL;
    if (!valid) return DRV_EBUSY;
    *temperature_c = temperature; *humidity_pct = humidity; return DRV_OK;
}
