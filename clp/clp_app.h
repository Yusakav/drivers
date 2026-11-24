/* CLP 应用层胶水（USB CDC）。usb_app.c 里只需要：
 *   初始化处调用  clp_app_init();
 *   主循环/TMOS 任务里周期调用  clp_app_poll();      // 内部用 usb_cdc_read 取数据并驱动协议
 * 发送由本模块直接调用 usb_cdc_write，无需额外代码。 */
#ifndef CLP_APP_H
#define CLP_APP_H
#include <stdint.h>

void clp_app_init(void);
void clp_app_poll(void);                              /* 取 CDC 数据 → 协议处理 → 延迟动作 */
void clp_app_on_usb_rx(const uint8_t *p, uint16_t n); /* CLP_USB_PUMP=0 时，由 usb_app.c 把读到的字节喂进来 */
void clp_app_on_ble_rx(const uint8_t *p, uint16_t n); /* BLE 链路收到的字节（按包喂入，走同一协议实例） */
void clp_app_set_ble_tx(void (*fn)(const uint8_t *p, uint16_t n)); /* 注册 BLE 发送回调（如 ble_svc_usb_notify 包装） */
void clp_usb_send(const uint8_t *p, uint16_t n);      /* 发送（内部使用，clp_hal_tx 调用） */

/* 业务代码访问协议实例：发事件 clp_send_event(clp_app_ctx(),...)、注册自定义参数、置 ext_flags 等 */
#include "clp.h"
clp_ctx_t       *clp_app_ctx(void);
const clp_cfg_t *clp_app_cfg(void);                   /* 内置参数的当前值（LOG_LEVEL/ADV_INTERVAL/...） */

#endif
