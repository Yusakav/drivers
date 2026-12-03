#include "clp.h"
#include "clp_hal.h"
#include "clp_app.h"
#if CLP_F_BUZZER
#include "clp_buzzer_proto.h"
#endif

#include <string.h>

/* usb_app.c 提供（与其声明一致） */
extern uint8_t usb_cdc_read(uint8_t *data, uint8_t max_len);
extern uint8_t usb_cdc_write(const uint8_t *data, uint8_t len);

static clp_ctx_t g_clp;                               /* 唯一 RAM 实例，内部按链路保存状态 */

/* 各链路发送由应用层注册，驱动层不直接依赖 BLE / Mesh 组件 */
static void (*g_ble_tx)(const uint8_t *p, uint16_t n);
static void (*g_mesh_tx)(const uint8_t *p, uint16_t n);

static uint8_t g_boot_sent;                           /* 每链路只上报一次 BOOT 事件 */

void clp_app_set_ble_tx(void (*fn)(const uint8_t *p, uint16_t n)) { g_ble_tx = fn; }
void clp_app_set_mesh_tx(void (*fn)(const uint8_t *p, uint16_t n)) { g_mesh_tx = fn; }

/* USB 发送：先写入待发缓冲，由 clp_app_poll 持续搬运，避免阻塞主循环 */
static uint8_t  g_usb_tx[6u + CLP_MAX_PAYLOAD];
static uint16_t g_usb_tx_len;
static uint16_t g_usb_tx_off;

static void clp_usb_flush(void)
{
    while (g_usb_tx_off < g_usb_tx_len) {
        uint16_t remain = (uint16_t)(g_usb_tx_len - g_usb_tx_off);
        uint8_t k = remain > CLP_USB_PACKET ? (uint8_t)CLP_USB_PACKET : (uint8_t)remain;
        uint8_t w = usb_cdc_write(g_usb_tx + g_usb_tx_off, k);
        if (w == 0u) break;
        g_usb_tx_off = (uint16_t)(g_usb_tx_off + w);
    }
    if (g_usb_tx_off >= g_usb_tx_len) {
        g_usb_tx_len = 0u;
        g_usb_tx_off = 0u;
    }
}

void clp_usb_send(const uint8_t *p, uint16_t n)
{
    if (n == 0u || n > sizeof g_usb_tx) return;
    if (g_usb_tx_len != 0u) return;              /* 上一帧未发完：丢弃新帧，由主机重试 */
    memcpy(g_usb_tx, p, n);
    g_usb_tx_len = n;
    g_usb_tx_off = 0u;
    clp_usb_flush();
}

/* 核心未注册按链路回调时的兜底：默认走 USB */
void clp_hal_tx(const uint8_t *p, uint16_t n)
{
    clp_usb_send(p, n);
}

/* 按链路分发发送：由 clp_core 在组帧时传入当前链路号 */
static void clp_app_tx(uint8_t link, const uint8_t *p, uint16_t n, void *user)
{
    (void)user;
    switch (link) {
    case CLP_APP_LINK_USB:  clp_usb_send(p, n); break;
    case CLP_APP_LINK_BLE:  if (g_ble_tx)  g_ble_tx(p, n);  break;
    case CLP_APP_LINK_MESH: if (g_mesh_tx) g_mesh_tx(p, n); break;
    default: break;
    }
}

/* 某条链路首次收到数据时上报一次 BOOT，避免在 USB 未枚举时阻塞初始化 */
static void clp_app_boot(uint8_t link)
{
    uint8_t mask;

    if (link >= CLP_LINK_MAX) return;
    mask = (uint8_t)(1u << link);
    if (g_boot_sent & mask) return;
    g_boot_sent |= mask;
    clp_select_link(&g_clp, link);
    clp_evt_boot(&g_clp);
}

uint8_t clp_app_link_busy(uint8_t link)
{
    if (link >= CLP_LINK_MAX) return 0;
    if (link == g_clp.cur_link) return (uint8_t)(g_clp.rx_st != 0u);
    return (uint8_t)(g_clp.lnk[link].rx_st != 0u);
}

void clp_app_init(void)
{
    clp_init(&g_clp, CLP_TR_USB);
    clp_set_tx(&g_clp, clp_app_tx, 0);
    (void)clp_link_config(&g_clp, CLP_APP_LINK_USB,  CLP_TR_USB,  CLP_USB_PAYLOAD);
    (void)clp_link_config(&g_clp, CLP_APP_LINK_BLE,  CLP_TR_BLE,  CLP_BLE_PAYLOAD);
    (void)clp_link_config(&g_clp, CLP_APP_LINK_MESH, CLP_TR_MESH, CLP_MESH_PAYLOAD);
    clp_select_link(&g_clp, CLP_APP_LINK_USB);
    g_boot_sent = 0;                                  /* BOOT 由各链路首帧触发 */
#if CLP_F_BUZZER
    clp_buz_init(&g_clp);
#endif
}

clp_ctx_t       *clp_app_ctx(void) { return &g_clp; }
const clp_cfg_t *clp_app_cfg(void) { return &g_clp.cfg; }

void clp_app_on_usb_rx(const uint8_t *p, uint16_t n)
{
    clp_app_boot(CLP_APP_LINK_USB);
    clp_rx_buf_link(&g_clp, CLP_APP_LINK_USB, p, n);
}

void clp_app_on_ble_rx(const uint8_t *p, uint16_t n)
{
    clp_app_boot(CLP_APP_LINK_BLE);
    clp_rx_buf_link(&g_clp, CLP_APP_LINK_BLE, p, n);
}

void clp_app_on_mesh_rx(const uint8_t *p, uint16_t n)
{
    clp_app_boot(CLP_APP_LINK_MESH);
    clp_rx_buf_link(&g_clp, CLP_APP_LINK_MESH, p, n);
}

void clp_app_set_max_payload(uint8_t link, uint16_t n)
{
    if (link >= CLP_LINK_MAX) return;
    clp_select_link(&g_clp, link);
    clp_set_max_payload(&g_clp, n);
}

void clp_app_send_event(uint8_t link, uint8_t grp, uint8_t cmd, const uint8_t *p, uint16_t n)
{
    clp_send_event_link(&g_clp, link, grp, cmd, p, n);
}

void clp_app_poll(void)
{
#if CLP_USB_PUMP
    uint8_t buf[128u];
    uint8_t n = usb_cdc_read(buf, sizeof buf);
    if (n != 0) {
        clp_app_boot(CLP_APP_LINK_USB);
        clp_rx_buf_link(&g_clp, CLP_APP_LINK_USB, buf, n);
    }
#endif
    clp_usb_flush();
#if CLP_F_BUZZER
    clp_buz_poll(&g_clp);
#endif
    clp_poll(&g_clp);
}

/* 业务自定义命令入口（USER 组 CMD=31）：按 mesh_switch 的功能填充 */
#if CLP_F_USER_RAW
__attribute__((weak)) int clp_hal_user_raw(const uint8_t *in, uint16_t n, uint8_t *out, uint16_t *outn, uint16_t outmax)
{
    (void)in; (void)n; (void)out; (void)outmax;
    *outn = 0;
    return 0;                                         /* TODO: 例如 in[0]=子命令 → 控制开关/读取 mesh 状态 */
}
#endif
