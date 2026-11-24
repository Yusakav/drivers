/* INFO 组 */
#include <string.h>
#include "clp.h"
#include "clp_hal.h"

static int h_get_info(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    uint16_t req = 0xFFFF, ack = 0;
    if (q->len >= 2) req = rd16(q->p); else if (q->len == 1) req = q->p[0];

    int stage_ok = (c->ota.st == OTA_VERIFIED || c->ota.st == OTA_ACTIVATING);

    uint8_t *o = r->d + 2;
    uint32_t now = CLP_HAS_ms ? clp_hal_ms() : 0;

    if ((req & IB_UID) && CLP_HAS_get_uid)   { clp_hal_get_uid(o); o += 8; ack |= IB_UID; }
    if (req & IB_HW_VER)  { wr16(o, CLP_HW_VER); o += 2; ack |= IB_HW_VER; }
    if (req & IB_FW_VER)  { wr16(o, CLP_FW_VER); o += 2; ack |= IB_FW_VER; }
    if (req & IB_BUILD)   { wr32(o, CLP_BUILD_TIME); o += 4; ack |= IB_BUILD; }
    if (req & IB_UPTIME)  { wr32(o, (now - c->boot_ms) / 1000u); o += 4; ack |= IB_UPTIME; }
    if ((req & IB_RST) && CLP_HAS_rst_reason) { *o++ = clp_hal_rst_reason(); ack |= IB_RST; }
    if (req & IB_FLAGS) {
        uint16_t f = (uint16_t)(c->ext_flags & ~(SF_IN_BL | SF_OTA_BUSY | SF_FLASH_ERR | SF_CFG_DIRTY |
                                                 SF_TIME_VALID | SF_STAGE_VALID | SF_AUTHED | SF_SLEEP_PEND));
        if (c->ota.st == OTA_RECEIVING || c->ota.st == OTA_RECEIVED) f |= SF_OTA_BUSY;
        if (c->flash_err)                                       f |= SF_FLASH_ERR;
        if (c->cfg_dirty)                                       f |= SF_CFG_DIRTY;
        if (c->time_valid)                                      f |= SF_TIME_VALID;
        if (stage_ok)                                           f |= SF_STAGE_VALID;
        if (c->authed)                                          f |= SF_AUTHED;
        if (c->pend == PEND_SLEEP)                              f |= SF_SLEEP_PEND;
        wr16(o, f); o += 2; ack |= IB_FLAGS;
    }
    if (req & IB_OTA) {   /* APP_VER STAGE_VER BL_VER；STAGE_VER=0 表示暂存区无效 */
        wr16(o, CLP_FW_VER);
        wr16(o + 2, stage_ok ? c->ota.ver : 0);
        wr16(o + 4, CLP_BL_VER);
        o += 6; ack |= IB_OTA;
    }
    if (req & IB_MEM) {
        wr16(o, CLP_CODE_KB); wr16(o + 2, CLP_DATA_KB);
        wr16(o + 4, 0);
        o += 6; ack |= IB_MEM;
    }
    if ((req & IB_VBAT) && CLP_HAS_vbat_temp) {
        uint16_t mv = 0; int16_t t = 0;
        if (clp_hal_vbat_temp(&mv, &t) == 0) { wr16(o, mv); wr16(o + 2, (uint16_t)t); o += 4; ack |= IB_VBAT; }
    }
    if (req & IB_LINK) {
        o[0] = c->transport; o[1] = (uint8_t)c->max_payload; o[2] = 0;
        o += 3; ack |= IB_LINK;
    }
    if ((req & IB_CHIP) && CLP_HAS_chip_id) { wr16(o, clp_hal_chip_id()); o += 2; ack |= IB_CHIP; }

    wr16(r->d, ack);                       /* MASK_ACK：实际提供的字段，主机据此解析 */
    r->len = (uint16_t)(o - r->d);
    return ST_OK;
}

static int h_stats(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(q);
    wr32(r->d, c->st_rx); wr32(r->d + 4, c->st_tx);
    wr16(r->d + 8, c->st_crc); wr16(r->d + 10, c->st_to); wr16(r->d + 12, c->st_ovr);
    r->len = 14;
    return ST_OK;
}

static int h_clr_stats(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(q); CLP_UNUSED(r);
    c->st_rx = c->st_tx = 0; c->st_crc = c->st_to = c->st_ovr = 0;
    return ST_OK;
}

const clp_cmd_t clp_tbl_info[32] = {
    [INFO_GET]       = { h_get_info,  0 },
    [INFO_STATS]     = { h_stats,     0 },
    [INFO_CLR_STATS] = { h_clr_stats, 0 },
};
