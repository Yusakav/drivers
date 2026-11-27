/* SYS 组 */
#include <string.h>
#include "clp.h"
#include "clp_hal.h"

int clp_h_auth_req(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
int clp_h_auth_resp(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);

static uint16_t caps(const clp_ctx_t *c)
{
    uint16_t v = 0;
    if (CLP_HAS_flash_read && CLP_HAS_flash_erase && CLP_HAS_flash_write) v |= 1u << 0;   /* OTA */
    if (CLP_F_AUTH)                                      v |= 1u << 1;   /* AUTH */
    if (CLP_HAS_df_read && CLP_HAS_df_write && CLP_HAS_df_erase)          v |= 1u << 2;   /* CFG */
    if (CLP_F_DBG)                                       v |= 1u << 6;   /* DBG */
    if (CLP_F_BUZZER)                                    v |= 1u << 8;   /* BUZZER */
    if (CLP_HAS_gpio_cfg || CLP_HAS_gpio_read)                       v |= 1u << 3;
    if (CLP_HAS_adc_read)                                       v |= 1u << 4;
    if (CLP_HAS_pwm_set)                                        v |= 1u << 5;
    if (c->transport == CLP_TR_BLE)                        v |= 1u << 7;
    if (CLP_HAS_time_set)                                       v |= 1u << 10;
    return v;
}

static int h_ping(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(q);
    r->d[0] = CLP_VER; r->d[1] = (uint8_t)c->max_payload; wr16(r->d + 2, caps(c)); r->len = 4;
    return ST_OK;
}

static int h_reboot(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    if (q->len != 1) return ST_LEN_ERR;
    uint8_t mode = q->p[0] >> 5, dly = q->p[0] & 31;      /* DELAY: x100ms */
    if (mode > 4) return ST_BAD_PARAM;
    if (mode == 2) return ST_UNSUPPORTED;                    /* 无独立 Bootloader：OTA 在 App 内完成 */
    if (mode == 4 ? !CLP_HAS_sleep : !CLP_HAS_reset) return ST_UNSUPPORTED;
    clp_defer(c, PEND_REBOOT, (uint32_t)dly * 100u, mode, 0, 0);
    r->flags |= FL_DEFERRED;
    return ST_OK;
}

static int h_reset(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(r);
    if (q->len != 2) return ST_LEN_ERR;
    uint8_t mask = q->p[0];
    if (q->p[1] != 0x5A || (mask & 0xE0) || !(mask & 0x1F)) return ST_BAD_PARAM;   /* 魔数防误触发 */
    if ((mask & ~0x02u) && !CLP_HAS_factory_reset) return ST_UNSUPPORTED;
    if (mask & 0x02) clp_param_reset(c);                    /* CFG */
    if ((mask & ~0x02u) && clp_hal_factory_reset(mask) != 0) return ST_FLASH_ERR;
    return ST_OK;
}

static int h_sleep(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    if (q->len != 3) return ST_LEN_ERR;
    if (!CLP_HAS_sleep) return ST_UNSUPPORTED;
    clp_defer(c, PEND_SLEEP, 20, q->p[0], q->p[1], q->p[2]);   /* MODE[7:6] WAKE[5:0] RTC_S(u16) */
    r->flags |= FL_DEFERRED;
    return ST_OK;
}

static int h_time_sync(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(r);
    if (q->len != 4) return ST_LEN_ERR;
    if (CLP_HAS_time_set) clp_hal_time_set(rd32(q->p));
    c->time_valid = 1;
    return ST_OK;
}

/* LINK_CFG：Byte0 [7:4]=BAUD_CODE(0xF=不变) ；Byte1=MAX_PAYLOAD(0=不变) */
static int h_link_cfg(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    if (q->len != 2) return ST_LEN_ERR;
    uint8_t code = q->p[0] >> 4, pl = q->p[1];
    if (code != 0xF && code > 9) return ST_BAD_PARAM;
    if (pl && (pl < 16 || pl > CLP_MAX_PAYLOAD)) return ST_BAD_PARAM;
    if (c->transport == CLP_TR_BLE) code = 0xF;                     /* BLE 忽略波特率 */
    if (code != 0xF && !CLP_HAS_set_baud) return ST_UNSUPPORTED;
    uint8_t cur = 0xF;
    for (uint8_t i = 0; i < 10; i++) if (clp_baud_tbl[i] == c->baud) cur = i;
    r->d[0] = (uint8_t)(((code == 0xF ? cur : code) << 4));
    r->d[1] = pl ? pl : (uint8_t)c->max_payload;
    r->len = 2;
    clp_defer(c, PEND_LINK, 30, code, pl, 0);
    r->flags |= FL_DEFERRED;
    return ST_OK;
}

const clp_cmd_t clp_tbl_sys[32] = {
    [SYS_PING]      = { h_ping,        0 },
    [SYS_REBOOT]    = { h_reboot,      0 },
    [SYS_RESET]     = { h_reset,       CMDF_AUTH },
    [SYS_SLEEP]     = { h_sleep,       0 },
    [SYS_TIME_SYNC] = { h_time_sync,   0 },
    [SYS_LINK_CFG]  = { h_link_cfg,    0 },
    [SYS_AUTH_REQ]  = { clp_h_auth_req,  0 },
    [SYS_AUTH_RESP] = { clp_h_auth_resp, 0 },
};
