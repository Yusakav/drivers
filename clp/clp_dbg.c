/* DBG 组：回显、内存读写(白名单)、日志、故障转储、自检 */
#include <string.h>
#include <stdint.h>
#include "clp.h"
#include "clp_hal.h"

#if CLP_F_DBG

/* 内存白名单：读 = RAM + Flash；写 = 仅 RAM */
static int mem_ok(uint32_t a, uint32_t n, int w)
{
    if (a + n < a) return 0;
    if (a >= CLP_RAM_BASE && a + n <= CLP_RAM_BASE + CLP_RAM_SIZE) return 1;
    return !w && a + n <= CLP_FLASH_END;
}

static int h_echo(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    if (q->len > CLP_RSP_MAX) return ST_NO_MEM;
    memcpy(r->d, q->p, q->len); r->len = q->len;
    return ST_OK;
}

static int h_read_mem(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    if (q->len != 5) return ST_LEN_ERR;
    uint32_t addr = rd32(q->p); uint8_t n = q->p[4];
    if (n == 0 || n > 128 || !mem_ok(addr, n, 0)) return ST_BAD_PARAM;
    /* CodeFlash 里有固件和认证密钥：读 Flash 必须已认证；RAM 可免认证读 */
    int in_ram = addr >= CLP_RAM_BASE && addr + n <= CLP_RAM_BASE + CLP_RAM_SIZE;
    if (!in_ram && !c->authed) return ST_AUTH_ERR;
    memcpy(r->d, (const void *)(uintptr_t)addr, n); r->len = n;
    return ST_OK;
}

static int h_write_mem(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    CLP_UNUSED(r);
        if (q->len < 5) return ST_LEN_ERR;
    uint32_t addr = rd32(q->p); uint16_t n = (uint16_t)(q->len - 4);
    if (!mem_ok(addr, n, 1)) return ST_BAD_PARAM;   /* 仅 RAM 白名单 */
    memcpy((void *)(uintptr_t)addr, q->p + 4, n);
    return ST_OK;
}

static int h_log_ctrl(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(r);
    if (q->len != 2) return ST_LEN_ERR;
    if (q->p[0] > 7) return ST_BAD_PARAM;
    c->log_level = q->p[0]; c->log_en = q->p[1] ? 1 : 0;
    return ST_OK;
}

static int h_fault_dump(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    CLP_UNUSED(q);
    uint32_t v[4];
    if (clp_hal_fault_dump(v) != 0) return ST_STATE_ERR;   /* 无记录 */
    for (int i = 0; i < 4; i++) wr32(r->d + 4 * i, v[i]);   /* mcause mepc mtval sp */
    r->len = 16;
    return ST_OK;
}

/* LOG 事件：[7:5]LEVEL [4:0]MODULE + 文本；level 数字越小越严重，<= 当前阈值才上报 */
void clp_log(clp_ctx_t *c, uint8_t level, uint8_t module, const char *s)
{
    uint8_t b[1 + 96];
    if (!c->log_en || level > c->log_level) return;
    size_t n = strlen(s);
    if (n > 96) n = 96;
    if (n + 1 > c->max_payload) n = c->max_payload - 1u;
    b[0] = (uint8_t)(((level & 7) << 5) | (module & 0x1F));
    memcpy(b + 1, s, n);
    clp_send_event(c, G_DBG, EVT_DBG_LOG, b, (uint16_t)(1 + n));
}

const clp_cmd_t clp_tbl_dbg[32] = {
    [DBG_ECHO]       = { h_echo,       0 },
    [DBG_READ_MEM]   = { h_read_mem,   0 },
    [DBG_WRITE_MEM]  = { h_write_mem,  CMDF_AUTH },
    [DBG_LOG_CTRL]   = { h_log_ctrl,   0 },
    [DBG_FAULT_DUMP] = { h_fault_dump, 0 },
};

#endif /* CLP_F_DBG */
