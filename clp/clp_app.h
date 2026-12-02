/* CLP 应用层胶水（USB / BLE / Mesh 多链路）。
 *   clp_app_init();                 初始化一次
 *   clp_app_poll();                 主循环/TMOS 周期调用：驱动所有链路的超时、延迟动作与事件
 *   clp_app_on_xxx_rx(p,n);         各链路收到字节时喂入；同一链路可跨多次调用
 *   clp_app_set_xxx_tx(fn);         注册各链路发送回调
 * 每条链路独立保存接收、去重、认证和分片长度；CFG/OTA 等设备资源共用同一实例。 */
#ifndef CLP_APP_H
#define CLP_APP_H
#include <stdint.h>

enum { CLP_APP_LINK_USB = 0, CLP_APP_LINK_BLE = 1, CLP_APP_LINK_MESH = 2 };

void clp_app_init(void);
void clp_app_poll(void);                              /* 协议处理 → 延迟动作 → 事件 */
void clp_app_on_usb_rx(const uint8_t *p, uint16_t n); /* USB CDC 链路 */
void clp_app_on_ble_rx(const uint8_t *p, uint16_t n); /* BLE 服务链路 */
void clp_app_on_mesh_rx(const uint8_t *p, uint16_t n);/* Mesh 厂商模型链路 */
void clp_app_set_ble_tx(void (*fn)(const uint8_t *p, uint16_t n));
void clp_app_set_mesh_tx(void (*fn)(const uint8_t *p, uint16_t n));
uint8_t clp_app_link_busy(uint8_t link);               /* 1=该链路收到半帧，后续字节仍属于 CLP */
void clp_app_set_max_payload(uint8_t link, uint16_t n); /* 链路协商 MTU 后更新分片长度 */
void clp_app_send_event(uint8_t link, uint8_t grp, uint8_t cmd, const uint8_t *p, uint16_t n);
void clp_usb_send(const uint8_t *p, uint16_t n);      /* 发送（内部使用，clp_hal_tx 调用） */

/* 业务代码访问协议实例：发事件 clp_send_event(clp_app_ctx(),...)、注册自定义参数、置 ext_flags 等 */
#include "clp.h"
clp_ctx_t       *clp_app_ctx(void);
const clp_cfg_t *clp_app_cfg(void);                   /* 内置参数的当前值（LOG_LEVEL/ADV_INTERVAL/...） */

#endif
