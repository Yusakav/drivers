/**
 * @file device_app.c
 * @author Yusakav (YusakaVivy@gmail.com)
 * @brief 通用应用状态机实现模板
 * @version 0.1
 * @date 2026-11-14
 *
 * @copyright Copyright (c) 2026
 *
 * @note 状态切换和子步骤由本文件处理；超时只在 proc 中检查。
 */

#include "device_app.h"
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "device_app.c"
#include "../common/logger.h"
/* APP/BSP 提供系统毫秒时间；此处不是 PHY/Driver 接口。 */
extern uint32_t app_get_tick_ms(void);
#define DEVICE_PERIOD_MS 1000U
/* ==================== 状态机内部变量 ==================== */
/* 主状态/子步骤均由本文件维护，不依赖 ctx 或回调。 */
static device_app_state_t task_state;
static device_app_state_t last_state;
static uint8_t sub_step;
static uint32_t state_entry_ms;
static uint32_t state_timeout_ms;
static drv_err_t last_error;
/** @brief 记录状态进入时间和该状态超时阈值；0 表示禁用。 */
static void set_state_timeout(uint32_t timeout_ms) {
  state_timeout_ms = timeout_ms;
  state_entry_ms = app_get_tick_ms();
}
/** @brief 切换主状态，保存上个状态并清零子步骤。 */
static void set_state(device_app_state_t state, uint32_t timeout_ms) {
  if (state == task_state)
    return;
  last_state = task_state;
  task_state = state;
  sub_step = 0U;
  LOG_D("state %d -> %d", (int)last_state, (int)task_state);
  set_state_timeout(timeout_ms);
}
/** @brief 示例初始化状态；实际业务由设备 APP 替换。 */
static void process_state_init(void) {
  /* 由实际设备 APP 替换：必要的初始化步骤。 */
  set_state(DEVICE_APP_RUN, 0U);
}
/** @brief 示例运行状态，演示按子步骤推进。 */
static void process_state_run(void) {
  switch (sub_step) {
  case 0U:
    /* 由实际 APP 替换：准备数据。 */
    sub_step = 1U;
    break;
  case 1U:
    /* 由实际 APP 替换：执行协议操作并检查返回值。 */
    set_state(DEVICE_APP_WAIT, DEVICE_PERIOD_MS);
    break;
  default:
    last_error = DRV_ERROR;
    set_state(DEVICE_APP_ERROR, 0U);
    break;
  }
}
/**
 * @brief 初始化应用状态机
 * @see device_app.h 中的 API 注释。
 */
void device_app_init(void) {
  task_state = DEVICE_APP_IDLE;
  last_state = DEVICE_APP_IDLE;
  sub_step = 0U;
  last_error = DRV_OK;
  set_state_timeout(0U);
  LOG_I("state machine initialized");
}
/**
 * @brief 请求启动应用流程
 * @see device_app.h 中的 API 注释。
 */
void device_app_start(void) {
  if (task_state == DEVICE_APP_IDLE || task_state == DEVICE_APP_ERROR) {
    last_error = DRV_OK;
    set_state(DEVICE_APP_INIT, 0U);
  }
}
/**
 * @brief 周期执行一次应用状态机
 * @see device_app.h 中的 API 注释。
 */
/* 状态超时统一在此处检查；不会在 Driver 中等待。 */
void device_app_proc(void) {
  /* 在 proc 中统一检测状态时间；0 表示不启用超时。 */
  if (state_timeout_ms != 0U &&
      (uint32_t)(app_get_tick_ms() - state_entry_ms) >= state_timeout_ms) {
    if (task_state == DEVICE_APP_WAIT) {
      set_state(DEVICE_APP_RUN, 0U); /* WAIT 表示正常定时等待 */
    } else {
      LOG_W("state timeout: %d", (int)task_state);
      last_error = DRV_ETIMEOUT;
      set_state(DEVICE_APP_ERROR, 0U);
    }
    return;
  }
  switch (task_state) {
  case DEVICE_APP_INIT:
    process_state_init();
    break;
  case DEVICE_APP_RUN:
    process_state_run();
    break;
  case DEVICE_APP_IDLE:
  case DEVICE_APP_WAIT:
  case DEVICE_APP_ERROR:
    break;
  default:
    last_error = DRV_ERROR;
    set_state(DEVICE_APP_ERROR, 0U);
    break;
  }
}
/**
 * @brief 读取当前应用状态
 * @see device_app.h 中的 API 注释。
 */
device_app_state_t device_app_get_state(void) { return task_state; }
/**
 * @brief 获取最后一次错误码
 * @see device_app.h 中的 API 注释。
 */
drv_err_t device_app_get_error(void) { return last_error; }
