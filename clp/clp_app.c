#include "clp.h"
#include "clp_hal.h"
#include "clp_app.h"

/* usb_app.c 提供（与其声明一致） */
extern uint8_t usb_cdc_read(uint8_t *data, uint8_t max_len);
extern uint8_t usb_cdc_write(const uint8_t *data, uint8_t len);

static clp_ctx_t g_clp;                               /* 唯一的 RAM 实例 */

/* 当前应答/事件走哪条链路；两条链路共用同一个协议实例 */
static uint8_t g_tx_route = CLP_TR_USB;

/* BLE 发送由应用层注册，驱动层不直接依赖 BLE 组件 */
static void (*g_ble_tx)(const uint8_t *p, uint16_t n);

void clp_app_set_ble_tx(void (*fn)(const uint8_t *p, uint16_t n)) { g_ble_tx = fn; }

/* 发送：usb_cdc_write 单次最多一包（64B），剩余部分循环写完；持续写不进去则超时放弃，避免主机没开串口时卡死 */
void clp_usb_send(const uint8_t *p, uint16_t n)
{
    uint32_t t0 = clp_hal_ms();
    while (n) {
        uint8_t k = n > CLP_USB_PACKET ? (uint8_t)CLP_USB_PACKET : (uint8_t)n;
        uint8_t w = usb_cdc_write(p, k);
        if (w) { p += w; n = (uint16_t)(n - w); t0 = clp_hal_ms(); }
        else if ((uint32_t)(clp_hal_ms() - t0) > CLP_USB_TX_TIMEOUT_MS) return;
    }
}

void clp_hal_tx(const uint8_t *p, uint16_t n)
{
    if (g_tx_route == CLP_TR_BLE) {
        if (g_ble_tx) g_ble_tx(p, n);
        return;
    }
    clp_usb_send(p, n);
}

void clp_app_init(void)
{
    clp_init(&g_clp, CLP_TR_USB);
    clp_set_max_payload(&g_clp, CLP_USB_PAYLOAD);     /* USB 链路默认分片长度 */
    clp_evt_boot(&g_clp);                             /* 上报启动事件（复位原因 + 固件版本） */
}

clp_ctx_t       *clp_app_ctx(void) { return &g_clp; }
const clp_cfg_t *clp_app_cfg(void) { return &g_clp.cfg; }

void clp_app_on_usb_rx(const uint8_t *p, uint16_t n)
{
    g_tx_route = CLP_TR_USB;
    clp_set_max_payload(&g_clp, CLP_USB_PAYLOAD);
    clp_rx_buf(&g_clp, p, n);
}

void clp_app_on_ble_rx(const uint8_t *p, uint16_t n)
{
    g_tx_route = CLP_TR_BLE;
    clp_set_max_payload(&g_clp, CLP_BLE_PAYLOAD);
    clp_rx_buf(&g_clp, p, n);
}

void clp_app_poll(void)
{
#if CLP_USB_PUMP
    uint8_t buf[64];
    for (int i = 0; i < 4; i++) {                     /* 每次轮询最多取 256B，避免长时间占用主循环 */
        uint8_t n = usb_cdc_read(buf, sizeof buf);
        if (!n) break;
        clp_rx_buf(&g_clp, buf, n);                   /* 字节流：帧可跨多次读取 */
    }
#endif
    clp_poll(&g_clp);
}

/* 业务自定义命令入口（USER 组 CMD=31）：按 mesh_switch 的功能填充 */
#if CLP_F_USER_RAW
int clp_hal_user_raw(const uint8_t *in, uint16_t n, uint8_t *out, uint16_t *outn, uint16_t outmax)
{
    (void)in; (void)n; (void)out; (void)outmax;
    *outn = 0;
    return 0;                                         /* TODO: 例如 in[0]=子命令 → 控制开关/读取 mesh 状态 */
}
#endif
