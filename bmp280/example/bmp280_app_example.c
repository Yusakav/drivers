/** @file bmp280_app_example.c
 * @brief 非阻塞强制测量及状态轮询。
 */
#include "bmp280_app_example.h"
#include <stddef.h>
#include <stdint.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "bmp280_app_example.c"
#include "../../common/logger.h"
/** @brief 获取系统毫秒计数。
 * @return 32 位毫秒 tick
 */
extern uint32_t app_get_tick_ms(void);
#define BMP280_APP_TIMEOUT_MS 100U /**< 初始化或测量超时 */
#define BMP280_APP_MEASURE_WAIT_MS 10U /**< 1x 温压测量等待 */
#define BMP280_APP_PERIOD_MS 1000U /**< 两次采样间隔 */
static bmp280_app_state_t task_state, last_state, wait_next;
static uint8_t sub_step, resume_step, valid;
static uint32_t state_entry_ms, state_timeout_ms, operation_entry_ms;
static drv_err_t last_error;
static double temperature, pressure;
/** @brief 设置状态时间。
 * @param ms 状态等待时间，零表示关闭
 */
static void set_state_timeout(uint32_t ms)
{
    state_entry_ms = app_get_tick_ms(); state_timeout_ms = ms;
}
/** @brief 切换状态。
 * @param state 目标状态
 * @param ms 状态时间，单位 ms
 */
static void set_state(bmp280_app_state_t state, uint32_t ms)
{
    if (state == task_state) return;
    last_state = task_state; task_state = state; sub_step = 0U; set_state_timeout(ms);
    LOG_D("state %d -> %d", (int)last_state, (int)state);
}
/** @brief 保存错误并停止。
 * @param error 错误码
 */
static void fail(drv_err_t error)
{
    last_error = error; valid = 0U; LOG_E("operation failed: %d", (int)error); set_state(BMP280_APP_ERROR, 0U);
}
/** @brief 等待后恢复指定步骤。
 * @param ms 等待毫秒数
 * @param next 返回状态
 * @param step 返回子步骤
 */
static void wait_for(uint32_t ms, bmp280_app_state_t next, uint8_t step)
{
    wait_next = next; resume_step = step; set_state(BMP280_APP_WAIT, ms);
}
/** @brief 检测 ID、等待校准复制并配置。
 * @note SPI3 首次配置前 PHY 使用四线，随后切换三线。
 */
static void process_state_init(void)
{
    uint8_t value; drv_err_t ret;
    switch (sub_step) {
    case 0U:
        ret = bmp280_read_id(&value); if (ret != DRV_OK) { fail(ret); return; }
        if (value != 0x58U) { fail(DRV_ERROR); return; }
        operation_entry_ms = app_get_tick_ms(); sub_step = 1U; break;
    case 1U:
        ret = bmp280_read_status(&value); if (ret != DRV_OK) { fail(ret); return; }
        if ((value & BMP280_STATUS_IM_UPDATE) != 0U) { wait_for(2U, BMP280_APP_INIT, 1U); return; }
        sub_step = 2U; break;
    case 2U:
        ret = bmp280_load_calibration(); if (ret != DRV_OK) { fail(ret); return; }
        sub_step = 3U; break;
    case 3U:
        ret = bmp280_configure(0U, 0U); if (ret != DRV_OK) { fail(ret); return; }
        set_state(BMP280_APP_RUN, 0U); break;
    default: fail(DRV_ERROR); break;
    }
}
/** @brief 启动强制转换并在完成后获取数据。 */
static void process_state_run(void)
{
    uint8_t status; drv_err_t ret;
    if (sub_step == 0U) {
        ret = bmp280_set_measurement(1U, 1U, 1U); if (ret != DRV_OK) { fail(ret); return; }
        operation_entry_ms = app_get_tick_ms(); wait_for(BMP280_APP_MEASURE_WAIT_MS, BMP280_APP_RUN, 1U);
    } else if (sub_step == 1U) {
        ret = bmp280_read_status(&status); if (ret != DRV_OK) { fail(ret); return; }
        if ((status & (BMP280_STATUS_MEASURING | BMP280_STATUS_IM_UPDATE)) != 0U) { wait_for(2U, BMP280_APP_RUN, 1U); return; }
        ret = bmp280_read_measurement(&temperature, &pressure); if (ret != DRV_OK) { fail(ret); return; }
        valid = 1U; wait_for(BMP280_APP_PERIOD_MS, BMP280_APP_RUN, 0U);
    } else fail(DRV_ERROR);
}
/** @brief 重置示例状态。 */
void bmp280_app_init(void)
{
    task_state = BMP280_APP_IDLE; last_state = BMP280_APP_IDLE; wait_next = BMP280_APP_IDLE;
    sub_step = 0U; resume_step = 0U; valid = 0U; last_error = DRV_OK; operation_entry_ms = 0U; set_state_timeout(0U);
    LOG_I("application initialized");
}
/** @brief 启动采样流程。 */
void bmp280_app_start(void)
{
    if (task_state == BMP280_APP_IDLE || task_state == BMP280_APP_ERROR) { valid = 0U; last_error = DRV_OK; set_state(BMP280_APP_INIT, 0U); }
}
/** @brief 统一检查操作超时、等待计时及状态调度。 */
void bmp280_app_proc(void)
{
    uint32_t now = app_get_tick_ms();
    if (((task_state == BMP280_APP_INIT && sub_step == 1U) || (task_state == BMP280_APP_RUN && sub_step == 1U) || (task_state == BMP280_APP_WAIT && resume_step == 1U)) && (uint32_t)(now - operation_entry_ms) >= BMP280_APP_TIMEOUT_MS) { fail(DRV_ETIMEOUT); return; }
    if (state_timeout_ms != 0U && (uint32_t)(now - state_entry_ms) >= state_timeout_ms) {
        if (task_state == BMP280_APP_WAIT) { set_state(wait_next, 0U); sub_step = resume_step; }
        else fail(DRV_ETIMEOUT);
        return;
    }
    switch (task_state) {
    case BMP280_APP_INIT: process_state_init(); break;
    case BMP280_APP_RUN: process_state_run(); break;
    case BMP280_APP_IDLE: case BMP280_APP_WAIT: case BMP280_APP_ERROR: break;
    default: fail(DRV_ERROR); break;
    }
}
/** @brief 获取应用状态。 */
bmp280_app_state_t bmp280_app_get_state(void) { return task_state; }
/** @brief 获取最后错误。 */
drv_err_t bmp280_app_get_error(void) { return last_error; }
/** @brief 获取最近有效样本。 */
drv_err_t bmp280_app_get_data(double *temperature_c, double *pressure_pa)
{
    if (temperature_c == NULL || pressure_pa == NULL) return DRV_EINVAL;
    if (!valid) return DRV_EBUSY;
    *temperature_c = temperature; *pressure_pa = pressure; return DRV_OK;
}
