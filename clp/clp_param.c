/* CFG 组：参数表 + DataFlash 持久化
 * PARAM_ID(16bit) = TYPE[15:14] | ID[13:0]，TYPE: 0=U8 1=U16 2=U32 3=BLOB(值前带1B长度)
 * 值长度由 TYPE 隐含，无需额外长度字段。SET 只改 RAM，SAVE 才写 Flash。 */
#include <string.h>
#include <stddef.h>
#include "clp.h"
#include "clp_hal.h"

#if CLP_F_CFG

static uint8_t buf[CLP_CFG_STORE_MAX];
_Static_assert(CLP_CFG_STORE_MAX <= CLP_DF_PAGE, "CFG must fit one DataFlash page");      /* 全模块共用，仅 1 份 */

#define CFG_M0 0xC1
#define CFG_M1 0x5A

static const clp_param_def_t k_builtin[] = {
    { PID(0,0x0001), 0,  offsetof(clp_cfg_t, log_level), 0, 3,   0     },   /* LOG_LEVEL */
    { PID(0,0x0002), 0,  offsetof(clp_cfg_t, baud_code), 0, 4,   0     },   /* UART_BAUD_CODE */
    { PID(0,0x0003), 0,  offsetof(clp_cfg_t, ble_tx),    0, 4,   0     },   /* BLE_TX_POWER 档位 */
    { PID(1,0x0004), 0,  offsetof(clp_cfg_t, adv_int),   0, 800, 0     },   /* ADV_INTERVAL x0.625ms */
    { PID(1,0x0005), 0,  offsetof(clp_cfg_t, auto_sleep),0, 0,   0     },   /* AUTO_SLEEP_S */
    { PID(1,0x0006), 0,  offsetof(clp_cfg_t, wdt_ms),    0, 2000,0     },   /* WDT_TIMEOUT_MS */
    { PID(3,0x0007), 16, offsetof(clp_cfg_t, dev_name),  0, 0,   "CLP" },   /* DEVICE_NAME */
};
#define N_BUILTIN (sizeof k_builtin / sizeof k_builtin[0])

static unsigned n_total(const clp_ctx_t *c) { return (unsigned)N_BUILTIN + c->n_user_params; }
static const clp_param_def_t *def_at(const clp_ctx_t *c, unsigned i)
{ return i < N_BUILTIN ? &k_builtin[i] : &c->user_params[i - N_BUILTIN]; }
static uint8_t *res_ptr(clp_ctx_t *c, const clp_param_def_t *d)
{ return d->ptr ? (uint8_t *)d->ptr : (uint8_t *)&c->cfg + d->off; }
static unsigned vlen(clp_ctx_t *c, const clp_param_def_t *d)
{ unsigned t = d->pid >> 14; return t == 3 ? 1u + res_ptr(c, d)[0] : (1u << t); }

static const clp_param_def_t *find(const clp_ctx_t *c, uint16_t pid)
{
    for (unsigned i = 0; i < n_total(c); i++) if (def_at(c, i)->pid == pid) return def_at(c, i);
    return 0;
}

static void def_one(clp_ctx_t *c, const clp_param_def_t *d)
{
    uint8_t *p = res_ptr(c, d);
    switch (d->pid >> 14) {
    case 0: p[0] = (uint8_t)d->def; break;
    case 1: wr16(p, (uint16_t)d->def); break;
    case 2: wr32(p, d->def); break;
    default: {
        const char *s = d->defstr ? d->defstr : "";
        size_t l = strlen(s); if (l > d->maxlen) l = d->maxlen;
        p[0] = (uint8_t)l; memcpy(p + 1, s, l); }
    }
}

static void defaults(clp_ctx_t *c) { for (unsigned i = 0; i < n_total(c); i++) def_one(c, def_at(c, i)); }

static int pack(clp_ctx_t *c, uint8_t *b, unsigned max)
{
    unsigned n = 0, cnt_pos;
    b[n++] = CFG_M0; b[n++] = CFG_M1; b[n++] = 1; cnt_pos = n++;
    uint8_t cnt = 0;
    for (unsigned i = 0; i < n_total(c); i++) {
        const clp_param_def_t *d = def_at(c, i);
        unsigned l = vlen(c, d);
        if (n + 3 + l + 2 + 3 > max) return -1;
        wr16(b + n, d->pid); n += 2; b[n++] = (uint8_t)l;
        memcpy(b + n, res_ptr(c, d), l); n += l; cnt++;
    }
    b[cnt_pos] = cnt;
    wr16(b + n, clp_crc16(b, n, 0xFFFF)); n += 2;
    return (int)n;
}

static int unpack(clp_ctx_t *c, const uint8_t *b, unsigned max)
{
    if (max < 6 || b[0] != CFG_M0 || b[1] != CFG_M1 || b[2] != 1) return -1;
    unsigned n = 4, cnt = b[3];
    for (unsigned i = 0; i < cnt; i++) {                    /* 先走一遍找末尾并校验 CRC */
        if (n + 3 > max) return -1;
        n += 3u + b[n + 2];
    }
    if (n + 2 > max || clp_crc16(b, n, 0xFFFF) != rd16(b + n)) return -1;
    n = 4;
    for (unsigned i = 0; i < cnt; i++) {
        uint16_t pid = rd16(b + n); unsigned l = b[n + 2];
        const clp_param_def_t *d = find(c, pid);
        if (d) {
            unsigned t = pid >> 14;
            int ok = (t == 3) ? (l >= 1 && l - 1 <= d->maxlen && b[n + 3] == l - 1) : (l == (1u << t));
            if (ok) memcpy(res_ptr(c, d), b + n + 3, l);
        }
        n += 3 + l;
    }
    return 0;
}

void clp_param_init(clp_ctx_t *c)
{
    defaults(c);
    if (CLP_HAS_df_read && clp_hal_df_read(CLP_DF_CFG_OFF, buf, sizeof buf) == 0) unpack(c, buf, sizeof buf);
    c->cfg_dirty = 0;
}

void clp_param_register_user(clp_ctx_t *c, const clp_param_def_t *tbl, uint8_t n)
{
    c->user_params = tbl; c->n_user_params = n;
    defaults(c);                                            /* 重新取默认再叠加已保存值 */
    if (CLP_HAS_df_read && clp_hal_df_read(CLP_DF_CFG_OFF, buf, sizeof buf) == 0) unpack(c, buf, sizeof buf);
}

void clp_param_reset(clp_ctx_t *c)
{
    defaults(c);
    if (CLP_HAS_df_erase) clp_hal_df_erase(CLP_DF_CFG_OFF, CLP_DF_PAGE);
    c->cfg_dirty = 0;
}

/* ---- 命令 ---- */
static int h_get(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    if (q->len == 0 || (q->len & 1)) return ST_LEN_ERR;
    for (unsigned i = 0; i < q->len; i += 2) {
        uint16_t pid = rd16(q->p + i);
        const clp_param_def_t *d = find(c, pid);
        if (!d) { wr16(r->d, pid); r->len = 2; return ST_BAD_PARAM; }   /* 附上首个出错 ID */
        unsigned l = vlen(c, d);
        if (r->len + 2u + l > CLP_RSP_MAX) return ST_NO_MEM;
        wr16(r->d + r->len, pid); memcpy(r->d + r->len + 2, res_ptr(c, d), l);
        r->len = (uint16_t)(r->len + 2 + l);
    }
    return ST_OK;
}

static int walk_set(clp_ctx_t *c, const clp_req_t *q, int apply, uint16_t *bad)
{
    unsigned i = 0;
    while (i < q->len) {
        if (i + 2 > q->len) return ST_LEN_ERR;
        uint16_t pid = rd16(q->p + i); i += 2;
        const clp_param_def_t *d = find(c, pid);
        if (!d) { *bad = pid; return ST_BAD_PARAM; }
        unsigned t = pid >> 14, l;
        if (t == 3) {
            if (i + 1 > q->len) return ST_LEN_ERR;
            if (q->p[i] > d->maxlen) { *bad = pid; return ST_BAD_PARAM; }
            l = 1u + q->p[i];
        } else l = 1u << t;
        if (i + l > q->len) return ST_LEN_ERR;
        if (apply) memcpy(res_ptr(c, d), q->p + i, l);
        i += l;
    }
    return ST_OK;
}

static int h_set(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    uint16_t bad = 0;
    if (q->len == 0) return ST_LEN_ERR;
    int st = walk_set(c, q, 0, &bad);                       /* 两遍：先校验，整条命令要么全成功要么全失败 */
    if (st != ST_OK) { if (st == ST_BAD_PARAM) { wr16(r->d, bad); r->len = 2; } return st; }
    walk_set(c, q, 1, &bad);
    c->cfg_dirty = 1;
    return ST_OK;
}

static int h_save(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(q); CLP_UNUSED(r);
    if (!CLP_HAS_df_erase || !CLP_HAS_df_write) return ST_UNSUPPORTED;
    int n = pack(c, buf, sizeof buf - 4);
    if (n < 0) return ST_NO_MEM;
    unsigned padded = ((unsigned)n + 3u) & ~3u;
    for (unsigned i = (unsigned)n; i < padded; i++) buf[i] = 0xFF;
    if (clp_hal_df_erase(CLP_DF_CFG_OFF, CLP_DF_PAGE) || clp_hal_df_write(CLP_DF_CFG_OFF, buf, padded))
        { c->flash_err = 1; return ST_FLASH_ERR; }
    c->cfg_dirty = 0;
    return ST_OK;
}

static int h_default(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(q); CLP_UNUSED(r);
    defaults(c); c->cfg_dirty = 1;
    return ST_OK;
}

const clp_cmd_t clp_tbl_cfg[32] = {
    [CFG_GET]     = { h_get,     0 },
    [CFG_SET]     = { h_set,     0 },
    [CFG_SAVE]    = { h_save,    0 },
    [CFG_DEFAULT] = { h_default, 0 },
};

#endif /* CLP_F_CFG */
