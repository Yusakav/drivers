/**
 * @file ina226_app_example.c
 * @brief INA226 初始化及非阻塞周期采集示例
 */
#include "ina226_app_example.h"
#include <stddef.h>
#include <stdint.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "ina226_app_example.c"
#include "../../common/logger.h"
/**
 * @brief 获取 APP/BSP 提供的单调毫秒 tick
 * @return 32 位毫秒计数
 */
extern uint32_t app_get_tick_ms(void); /* APP/BSP 提供单调毫秒 tick。 */
#define INA226_APP_PERIOD_MS   1000U /**< 示例采样间隔 */
#define INA226_APP_INIT_MS     5000U /**< 初始化状态超时 */
#define INA226_APP_SHUNT_OHM   0.01f /**< 示例值：必须按实际电阻修改 */
#define INA226_APP_CURRENT_LSB 0.001f /**< 示例值：A/bit，按量程修改 */
static ina226_app_state_t task_state, last_state;
static uint8_t sub_step, data_valid;
static uint32_t state_entry_ms, state_timeout_ms;
static drv_err_t last_error;
static ina226_measurement_t latest;
/**
 * @brief 记录状态开始时间及超时时间。
 * @param timeout_ms 状态超时毫秒数，零表示禁用
 */
static void set_state_timeout(uint32_t timeout_ms)
{
    state_entry_ms = app_get_tick_ms();
    state_timeout_ms = timeout_ms;
}
/**
 * @brief 状态变化时记录上个状态并重置子步骤和计时。
 * @param state 目标状态；与当前状态相同时不做任何操作
 * @param timeout_ms 新状态的超时毫秒数，零表示禁用
 */
static void set_state(ina226_app_state_t state, uint32_t timeout_ms)
{
    if (state == task_state) return;
    last_state = task_state;
    task_state = state;
    sub_step = 0U;
    set_state_timeout(timeout_ms);
    LOG_D("state %d -> %d", (int)last_state, (int)task_state);
}
/**
 * @brief 错误处理：停止采样并保存错误。
 * @param error 要保存的错误码
 */
static void fail(drv_err_t error)
{
    last_error = error;
    data_valid = 0U;
    LOG_E("operation failed: %d", (int)error);
    set_state(INA226_APP_ERROR, 0U);
}
/** @brief 分步检测、配置连续双通道转换并校准。 */
static void process_state_init(void)
{
    drv_err_t ret;
    switch (sub_step) {
    case 0U: ret = ina226_check_id(); break;
    case 1U: ret = ina226_configure(0U, 4U, 4U, 7U); break;
    case 2U: ret = ina226_calibrate(INA226_APP_SHUNT_OHM, INA226_APP_CURRENT_LSB); break;
    default: fail(DRV_ERROR); return;
    }
    if (ret != DRV_OK) { fail(ret); return; }
    ++sub_step;
    if (sub_step == 3U) {
        /* 配置为每通道 1.1 ms，首次采样前等待转换完成。 */
        set_state(INA226_APP_WAIT, INA226_APP_PERIOD_MS);
    }
}
/** @brief 读取一次完整数据并安排下一次采集。 */
static void process_state_run(void)
{
    drv_err_t ret = ina226_read_measurement(&latest);
    if (ret != DRV_OK) { fail(ret); return; }
    data_valid = 1U;
    set_state(INA226_APP_WAIT, INA226_APP_PERIOD_MS);
}
/** @brief 初始化应用状态，接口说明见 ina226_app_example.h。 */
void ina226_app_init(void)
{
    task_state = INA226_APP_IDLE; last_state = INA226_APP_IDLE;
    sub_step = 0U; data_valid = 0U; last_error = DRV_OK;
    set_state_timeout(0U);
    LOG_I("application initialized");
}
/** @brief 启动应用流程，接口说明见 ina226_app_example.h。 */
void ina226_app_start(void)
{
    if (task_state == INA226_APP_IDLE || task_state == INA226_APP_ERROR) {
        data_valid = 0U; last_error = DRV_OK;
        set_state(INA226_APP_INIT, INA226_APP_INIT_MS);
    }
}
/** @brief 处理当前状态并检查超时，接口说明见 ina226_app_example.h。 */
void ina226_app_proc(void)
{
    if (state_timeout_ms != 0U && (uint32_t)(app_get_tick_ms() - state_entry_ms) >= state_timeout_ms) {
        if (task_state == INA226_APP_WAIT) set_state(INA226_APP_RUN, 0U);
        else fail(DRV_ETIMEOUT);
        return;
    }
    switch (task_state) {
    case INA226_APP_INIT: process_state_init(); break;
    case INA226_APP_RUN: process_state_run(); break;
    case INA226_APP_IDLE: case INA226_APP_WAIT: case INA226_APP_ERROR: break;
    default: fail(DRV_ERROR); break;
    }
}
/** @brief 获取当前状态，接口说明见 ina226_app_example.h。 */
ina226_app_state_t ina226_app_get_state(void) { return task_state; }
/** @brief 获取最后一次错误，接口说明见 ina226_app_example.h。 */
drv_err_t ina226_app_get_error(void) { return last_error; }
/** @brief 获取最近一次有效测量，接口说明见 ina226_app_example.h。 */
drv_err_t ina226_app_get_measurement(ina226_measurement_t *value)
{
    if (value == NULL) return DRV_EINVAL;
    if (!data_valid) return DRV_EBUSY;
    *value = latest;
    return DRV_OK;
}
