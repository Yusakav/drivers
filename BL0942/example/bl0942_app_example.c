/** @file bl0942_app_example.c
 * @brief BL0942 应用状态机：检查通信并周期读取原始值。
 */
#include "bl0942_app_example.h"
#include <stddef.h>
#include <stdint.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "bl0942_app_example.c"
#include "../../common/logger.h"
/** @brief 获取 APP/BSP 提供的系统时间。
 * @return 32 位毫秒计数
 */
extern uint32_t app_get_tick_ms(void);
#define BL0942_APP_PERIOD_MS 1000U /**< 采样间隔 ms */
#define BL0942_APP_RUN_TIMEOUT_MS 5000U /**< 采样流程上限 ms */
static bl0942_app_state_t task_state, last_state;
static uint8_t sub_step, valid;
static uint32_t state_entry_ms, state_timeout_ms;
static drv_err_t last_error;
static bl0942_measurement_t latest, pending;
/** @brief 设置状态计时。
 * @param ms 超时时间，零表示关闭
 */
static void set_state_timeout(uint32_t ms)
{
    state_entry_ms = app_get_tick_ms(); state_timeout_ms = ms;
}
/** @brief 更新状态并重置子步骤。
 * @param state 新状态
 * @param ms 超时时间，单位 ms
 */
static void set_state(bl0942_app_state_t state, uint32_t ms)
{
    if (state == task_state) return;
    last_state = task_state; task_state = state; sub_step = 0U;
    set_state_timeout(ms); LOG_D("state %d -> %d", (int)last_state, (int)state);
}
/** @brief 进入错误状态。
 * @param error 要保存的错误码
 */
static void fail(drv_err_t error)
{
    last_error = error; valid = 0U; LOG_E("operation failed: %d", (int)error); set_state(BL0942_APP_ERROR, 0U);
}
/** @brief 读取状态寄存器验证通信。 */
static void process_state_init(void)
{
    uint32_t status; drv_err_t ret = bl0942_read_reg(BL0942_REG_STATUS, &status);
    if (ret != DRV_OK) { fail(ret); return; }
    set_state(BL0942_APP_RUN, BL0942_APP_RUN_TIMEOUT_MS);
}
/** @brief 获取一次参数包或依次读取寄存器。 */
static void process_state_run(void)
{
    drv_err_t ret;
#if BL0942_USE_UART
    ret = bl0942_read_packet(&pending);
#else
    static const uint8_t regs[7] = {BL0942_REG_I_RMS, BL0942_REG_V_RMS, BL0942_REG_I_FAST_RMS, BL0942_REG_WATT, BL0942_REG_CF_CNT, BL0942_REG_FREQ, BL0942_REG_STATUS};
    uint32_t value;
    if (sub_step >= 7U) { fail(DRV_ERROR); return; }
    ret = bl0942_read_reg(regs[sub_step], &value);
    if (ret == DRV_OK) {
        switch (sub_step) {
        case 0U: pending.current_rms = value; break;
        case 1U: pending.voltage_rms = value; break;
        case 2U: pending.current_fast_rms = value; break;
        case 3U: pending.power = bl0942_signed24(value); break;
        case 4U: pending.energy_count = value; break;
        case 5U: pending.frequency = (uint16_t)value; break;
        case 6U: pending.status = (uint8_t)value; break;
        default: break;
        }
        ++sub_step;
        if (sub_step < 7U) return;
    }
#endif
    if (ret != DRV_OK) { fail(ret); return; }
    latest = pending; valid = 1U; set_state(BL0942_APP_WAIT, BL0942_APP_PERIOD_MS);
}
/** @brief 初始化示例变量。 */
void bl0942_app_init(void)
{
    task_state = BL0942_APP_IDLE; last_state = BL0942_APP_IDLE; sub_step = 0U;
    valid = 0U; last_error = DRV_OK; set_state_timeout(0U); LOG_I("application initialized");
}
/** @brief 请求启动。 */
void bl0942_app_start(void)
{
    if (task_state == BL0942_APP_IDLE || task_state == BL0942_APP_ERROR) {
        valid = 0U; last_error = DRV_OK; set_state(BL0942_APP_INIT, 0U);
    }
}
/** @brief 检查超时并处理当前状态。 */
void bl0942_app_proc(void)
{
    if (state_timeout_ms && (uint32_t)(app_get_tick_ms() - state_entry_ms) >= state_timeout_ms) {
        if (task_state == BL0942_APP_WAIT) set_state(BL0942_APP_RUN, BL0942_APP_RUN_TIMEOUT_MS);
        else fail(DRV_ETIMEOUT);
        return;
    }
    switch (task_state) {
    case BL0942_APP_INIT: process_state_init(); break;
    case BL0942_APP_RUN: process_state_run(); break;
    case BL0942_APP_IDLE: case BL0942_APP_WAIT: case BL0942_APP_ERROR: break;
    default: fail(DRV_ERROR); break;
    }
}
/** @brief 获取状态。 */
bl0942_app_state_t bl0942_app_get_state(void) { return task_state; }
/** @brief 获取错误码。 */
drv_err_t bl0942_app_get_error(void) { return last_error; }
/** @brief 复制最近一次有效采样。 */
drv_err_t bl0942_app_get_data(bl0942_measurement_t *value)
{
    if (value == NULL) return DRV_EINVAL;
    if (!valid) return DRV_EBUSY;
    *value = latest; return DRV_OK;
}
