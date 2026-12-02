/* CLP 核心：CRC、接收状态机(含重同步)、发送(含分片)、去重、重组、分发、延迟动作 */
#include <string.h>
#include "clp.h"
#include "clp_hal.h"

extern const clp_cmd_t clp_tbl_sys[32], clp_tbl_info[32], clp_tbl_ota[32], clp_tbl_user[32];
#if CLP_F_CFG
extern const clp_cmd_t clp_tbl_cfg[32];
#endif
#if CLP_F_DBG
extern const clp_cmd_t clp_tbl_dbg[32];
#endif

static const clp_cmd_t *const g_tbl[8] = {
    clp_tbl_sys, clp_tbl_info, clp_tbl_ota,
#if CLP_F_CFG
    clp_tbl_cfg,
#else
    0,
#endif
    clp_tbl_user,
#if CLP_F_DBG
    clp_tbl_dbg,
#else
    0,
#endif
    0, 0
};

const uint32_t clp_baud_tbl[10] = { 9600, 19200, 38400, 57600, 115200,
                                    230400, 460800, 921600, 1000000, 2000000 };

static uint32_t now_ms(const clp_ctx_t *c) { (void)c; return clp_hal_ms(); }

/* ------------------------------------------------------------------- TX */
static void tx_frame(clp_ctx_t *c, uint8_t h0, uint8_t h1, const uint8_t *p, uint16_t n)
{
    uint8_t *b = c->tx_buf;
    b[0] = CLP_SOF; b[1] = h0; b[2] = h1; b[3] = (uint8_t)n;
    if (n) memcpy(b + 4, p, n);
    uint16_t crc = clp_crc16(b + 1, 3u + n, 0xFFFF);
    b[4 + n] = (uint8_t)crc; b[5 + n] = (uint8_t)(crc >> 8);
    if (c->tx_fn) c->tx_fn(c->cur_link, b, (uint16_t)(6u + n), c->tx_user);
    else          clp_hal_tx(b, (uint16_t)(6u + n));
    c->st_tx++;
}

/* seq<0：使用本机递增序号（事件）；否则作为首片序号（应答回填请求序号）。
 * 超过 max_payload 自动分片：FRAG=1 表示后续还有，每片 SEQ+1。 */
static void send_stream(clp_ctx_t *c, uint8_t type, uint8_t ack, int seq,
                        uint8_t grp, uint8_t cmd, const uint8_t *p, uint16_t len)
{
    uint16_t mp = c->max_payload;
    uint8_t  s  = (seq >= 0) ? (uint8_t)seq : c->tx_seq;
    do {
        uint16_t n = len > mp ? mp : len;
        uint8_t more = (len > n);
        tx_frame(c, H0_MAKE(type, ack, more, s), H1_MAKE(grp, cmd), p, n);
        p += n; len = (uint16_t)(len - n); s = (uint8_t)((s + 1) & 15);
    } while (len);
    if (seq < 0) c->tx_seq = s;
}

void clp_send_event(clp_ctx_t *c, uint8_t grp, uint8_t cmd, const uint8_t *p, uint16_t n)
{
    send_stream(c, T_EVT, 0, -1, grp, cmd, p, n);
}

void clp_send_event_link(clp_ctx_t *c, uint8_t link, uint8_t grp, uint8_t cmd, const uint8_t *p, uint16_t n)
{
    if (link >= CLP_LINK_MAX || !c->lnk[link].used) return;
    clp_select_link(c, link);
    clp_send_event(c, grp, cmd, p, n);
}

static void send_rsp(clp_ctx_t *c, const clp_req_t *q, const clp_rsp_t *r)
{
    send_stream(c, T_RSP, 0, q->seq, q->grp, q->cmd, &r->st, (uint16_t)(1u + r->len));
}

void clp_set_max_payload(clp_ctx_t *c, uint16_t n)
{
    if (n > CLP_MAX_PAYLOAD) n = CLP_MAX_PAYLOAD;
    if (n >= 8) c->max_payload = n;
}

/* ------------------------------------------------------------- 延迟动作 */
void clp_defer(clp_ctx_t *c, uint8_t kind, uint32_t delay_ms, uint8_t a0, uint8_t a1, uint8_t a2)
{
    c->pend = kind; c->pend_arg[0] = a0; c->pend_arg[1] = a1; c->pend_arg[2] = a2;
    c->pend_link = c->cur_link;                  /* 到点后要在原链路上执行/上报 */
    c->pend_due = now_ms(c) + delay_ms;
}

static void do_reboot(clp_ctx_t *c, uint8_t mode)
{
    (void)c;
    if (mode == 4) { clp_hal_sleep(3, 0x01, 0); return; }          /* 关机，GPIO 唤醒 */
    clp_hal_reset(mode == 1 ? 1 : 0);
}

static void run_pending(clp_ctx_t *c)
{
    uint8_t k = c->pend, a0 = c->pend_arg[0], a1 = c->pend_arg[1], a2 = c->pend_arg[2];
    uint32_t now;

#if !CLP_F_SLEEP
    CLP_UNUSED(a2);                               /* 未启用睡眠时 a2 不参与参数拼接 */
#endif
    clp_select_link(c, c->pend_link);             /* 延迟动作按发起链路执行 */
    now = now_ms(c);
    c->pend = PEND_NONE;
    if (CLP_HAS_tx_flush) clp_hal_tx_flush();

    switch (k) {
    case PEND_REBOOT:
        do_reboot(c, a0);
        break;
    case PEND_SLEEP: {
        uint8_t w = CLP_HAS_sleep ? clp_hal_sleep((uint8_t)(a0 >> 6), (uint8_t)(a0 & 0x3F),
                                                    (uint16_t)(a1 | (a2 << 8))) : 0;
        if (w) clp_send_event(c, G_SYS, EVT_SYS_WAKE, &w, 1);
        break; }
    case PEND_LINK: {
        int changed = 0;
        c->baud_prev = c->baud; c->payload_prev = c->max_payload;
        if (a0 < 10 && c->transport != CLP_TR_BLE && c->transport != CLP_TR_MESH &&
            CLP_HAS_set_baud && clp_baud_tbl[a0] != c->baud) {
            if (clp_hal_set_baud(clp_baud_tbl[a0]) == 0) { c->baud = clp_baud_tbl[a0]; changed = 1; }
        }
        if (a1 && a1 != c->max_payload) {
            c->max_payload = a1; changed = 1;
        }
        if (changed) {              /* 试用期：3s 内无合法帧则回退，避免失联 */
            c->baud_probation = 1; c->baud_deadline = now + CLP_BAUD_REVERT_MS;
        }
        break; }
    default: break;
    }
}

void clp_poll(clp_ctx_t *c)
{
    uint8_t prev = c->cur_link;
    uint32_t now;

    /* 每条链路独立的认证空闲与 LINK_CFG 试用期 */
    for (uint8_t i = 0; i < CLP_LINK_MAX; i++) {
        if (!c->lnk[i].used) continue;
        clp_select_link(c, i);
        now = now_ms(c);
        if (c->authed && (uint32_t)(now - c->auth_last) > CLP_AUTH_IDLE_MS) c->authed = 0;
        if (c->baud_probation && (int32_t)(now - c->baud_deadline) >= 0) {
            c->baud_probation = 0;
            if (CLP_HAS_set_baud && c->baud_prev && c->baud_prev != c->baud) {
                clp_hal_set_baud(c->baud_prev); c->baud = c->baud_prev;
            }
            if (c->payload_prev) c->max_payload = c->payload_prev;
        }
    }
    clp_select_link(c, prev);

    now = now_ms(c);
    if (c->pend && (int32_t)(now - c->pend_due) >= 0) run_pending(c);
    if (c->ota_done_evt) {
        uint8_t ok = 0;
        c->ota_done_evt = 0;
        clp_send_event_link(c, c->ota_evt_link, G_OTA, EVT_OTA_DONE, &ok, 1);
    }
    clp_select_link(c, prev);
}

/* ------------------------------------------------------------- 请求处理 */
static void finalize(clp_ctx_t *c, clp_rsp_t *r, int st)
{
    uint8_t fl = r->flags;
    if (c->authed) fl |= FL_AUTHED;
    if (c->ota.st == OTA_RECEIVING || c->ota.st == OTA_RECEIVED) fl |= FL_OTA_BUSY;
    r->st = ST_BYTE(st, fl);
}

static void reply_err(clp_ctx_t *c, const clp_req_t *q, int st)
{
    clp_rsp_t *r = &c->rsp;
    r->len = 0; r->flags = 0; r->force = 0;
    finalize(c, r, st);
    send_rsp(c, q, r);
}

#if CLP_F_RX_FRAG
#define RA_IDLE (!c->ra_on)
#else
#define RA_IDLE 1
#endif

static void on_frame(clp_ctx_t *c)
{
    uint32_t now = now_ms(c);
    uint8_t h0 = c->f[0], h1 = c->f[1];
    clp_req_t q;
    q.type = H0_TYPE(h0); q.ack = H0_ACK(h0); q.seq = H0_SEQ(h0);
    q.grp = H1_GRP(h1);   q.cmd = H1_CMD(h1); q.len = c->f[2]; q.p = c->f + 3;
    uint8_t frag = H0_FRAG(h0);

    c->st_rx++;
    c->baud_probation = 0;                                   /* 链路已确认可用 */
    if (c->authed && (uint32_t)(now - c->auth_last) > CLP_AUTH_IDLE_MS) c->authed = 0;
    if (c->authed) c->auth_last = now;
    if (q.type == T_RSP || q.type == T_EVT) return;          /* 从机不处理应答/事件 */

    if (q.type == T_CMD) {
        if (q.grp == G_SYS && q.cmd == SYS_PING) {           /* PING 总是重新同步，清除去重/重组状态 */
            c->dd_valid = 0;
#if CLP_F_RX_FRAG
            c->ra_on = 0;
#endif
           
        } else if (!frag && RA_IDLE && c->dd_valid && c->dd_link == c->cur_link &&
                   c->dd_seq == q.seq && c->dd_h1 == h1) {
            send_rsp(c, &q, &c->dd_rsp);                     /* 同一链路重复请求：回放缓存 */
            return;
        }
#if CLP_F_RX_FRAG
        if (frag || c->ra_on) {                              /* 请求分片重组 */
            if (!c->ra_on) { c->ra_on = 1; c->ra_h1 = h1; c->ra_len = 0; c->ra_next = q.seq; }
            else if (frag && h1 == c->ra_h1 && q.seq == (uint8_t)((c->ra_next - 1) & 15)) return; /* 重复分片 */
            if (h1 != c->ra_h1 || q.seq != c->ra_next) { c->ra_on = 0; reply_err(c, &q, ST_STATE_ERR); return; }
            if ((uint32_t)c->ra_len + q.len > CLP_REASM_MAX) { c->ra_on = 0; reply_err(c, &q, ST_NO_MEM); return; }
            memcpy(c->ra_buf + c->ra_len, q.p, q.len);
            c->ra_len = (uint16_t)(c->ra_len + q.len);
            c->ra_next = (uint8_t)((q.seq + 1) & 15);
            if (frag) return;                                /* 只对最后一片应答 */
            c->ra_on = 0; q.p = c->ra_buf; q.len = c->ra_len;
        }
#else
        if (frag) { reply_err(c, &q, ST_UNSUPPORTED); return; }
#endif
    }

    clp_rsp_t *r = &c->rsp;
    r->len = 0; r->flags = 0; r->force = 0;

    const clp_cmd_t *t = g_tbl[q.grp];
    const clp_cmd_t *e = t ? &t[q.cmd] : 0;
    int st;
    if (!e || !e->fn)                                   st = ST_UNSUPPORTED;
    else if ((e->flags & CMDF_AUTH) && !c->authed)      st = ST_AUTH_ERR;
    else                                                st = e->fn(c, &q, r);

    if (q.ack || st != ST_OK || r->force) {                  /* 失败总是回应 */
        finalize(c, r, st);
        send_rsp(c, &q, r);
        if (q.type == T_CMD) {
            c->dd_rsp = *r; c->dd_valid = 1; c->dd_seq = q.seq; c->dd_h1 = h1;
            c->dd_link = c->cur_link;
        }
    }
}

/* ------------------------------------------------------------- 接收状态机 */
enum { S_SOF, S_H0, S_H1, S_LEN, S_PAY, S_C0, S_C1 };

/* 返回 1=收到 CRC 正确的帧(在 c->f)，-1=CRC 错误，0=继续 */
static int rx_step(clp_ctx_t *c, uint8_t b)
{
    switch (c->rx_st) {
    case S_SOF: if (b == CLP_SOF) c->rx_st = S_H0; break;
    case S_H0:  c->f[0] = b; c->rx_st = S_H1; break;
    case S_H1:  c->f[1] = b; c->rx_st = S_LEN; break;
    case S_LEN:
        if (b > CLP_MAX_PAYLOAD) { c->rx_st = S_SOF; c->st_ovr++; break; }
        c->f[2] = b; c->rx_idx = 0; c->rx_st = b ? S_PAY : S_C0; break;
    case S_PAY:
        c->f[3 + c->rx_idx++] = b;
        if (c->rx_idx >= c->f[2]) c->rx_st = S_C0;
        break;
    case S_C0: c->rx_crc = b; c->rx_st = S_C1; break;
    default:
        c->rx_crc |= (uint16_t)(b << 8); c->rx_st = S_SOF;
        return clp_crc16(c->f, 3u + c->f[2], 0xFFFF) == c->rx_crc ? 1 : -1;
    }
    return 0;
}

/* CRC 失败后从该帧 SOF 的下一字节开始重新扫描（重放已收字节），而不是整帧丢弃 */
static void resync(clp_ctx_t *c)
{
    uint8_t raw[3 + CLP_MAX_PAYLOAD + 2];
    uint16_t n = (uint16_t)(3u + c->f[2] + 2u);
    memcpy(raw, c->f, 3u + c->f[2]);
    raw[3u + c->f[2]] = (uint8_t)c->rx_crc;
    raw[4u + c->f[2]] = (uint8_t)(c->rx_crc >> 8);

    for (;;) {
        int sof = -1, bad = 0;
        for (uint16_t i = 0; i < n; i++) {
            if (c->rx_st == S_SOF && raw[i] == CLP_SOF) sof = i;
            int r = rx_step(c, raw[i]);
            if (r > 0) on_frame(c);
            else if (r < 0) { c->st_crc++; bad = 1; n = (uint16_t)(n - (uint16_t)(sof + 1));
                              memmove(raw, raw + sof + 1, n); break; }
        }
        if (!bad) break;
    }
}

int clp_rx_byte(clp_ctx_t *c, uint8_t b)
{
    uint32_t now = now_ms(c);
    if (c->rx_st != S_SOF && c->transport == CLP_TR_UART &&
        (uint32_t)(now - c->rx_last) > CLP_BYTE_TIMEOUT_MS) { c->rx_st = S_SOF; c->st_to++; }
    c->rx_last = now;

    int r = rx_step(c, b);
    if (r > 0) { on_frame(c); return 1; }
    if (r < 0) { c->st_crc++; resync(c); }
    return 0;
}

void clp_rx_buf(clp_ctx_t *c, const uint8_t *p, uint16_t n)
{
    /* 所有传输统一按字节流处理：帧可跨多次读取，重同步由 SOF + CRC 完成 */
    while (n--) clp_rx_byte(c, *p++);
}

void clp_rx_buf_link(clp_ctx_t *c, uint8_t link, const uint8_t *p, uint16_t n)
{
    if (link >= CLP_LINK_MAX || !c->lnk[link].used) return;
    clp_select_link(c, link);
    clp_rx_buf(c, p, n);
}

/* ------------------------------------------------------------- 初始化/事件 */
/* 保存/恢复当前链路的镜像状态；f/ra_buf 指向链路自己的缓冲，不做拷贝 */
static void link_save(clp_ctx_t *c)
{
    clp_link_t *l;

    if (c->cur_link >= CLP_LINK_MAX) c->cur_link = 0;
    l = &c->lnk[c->cur_link];
    l->transport = c->transport;
    l->max_payload = c->max_payload;
    l->rx_st = c->rx_st; l->rx_idx = c->rx_idx;
    l->rx_crc = c->rx_crc; l->rx_last = c->rx_last;
    l->tx_seq = c->tx_seq;
    l->authed = c->authed; l->nonce_ok = c->nonce_ok; l->auth_fail = c->auth_fail;
    memcpy(l->nonce, c->nonce, sizeof c->nonce);
    l->auth_ctr = c->auth_ctr; l->auth_last = c->auth_last; l->auth_lock_until = c->auth_lock_until;
    l->baud_probation = c->baud_probation;
    l->baud_prev = c->baud_prev; l->baud_deadline = c->baud_deadline;
    l->payload_prev = c->payload_prev;
#if CLP_F_RX_FRAG
    l->ra_on = c->ra_on; l->ra_next = c->ra_next; l->ra_h1 = c->ra_h1; l->ra_len = c->ra_len;
#endif
}

static void link_load(clp_ctx_t *c)
{
    clp_link_t *l;

    if (c->cur_link >= CLP_LINK_MAX) c->cur_link = 0;
    l = &c->lnk[c->cur_link];
    c->transport = l->transport;
    c->max_payload = l->max_payload;
    c->rx_st = l->rx_st; c->rx_idx = l->rx_idx;
    c->rx_crc = l->rx_crc; c->rx_last = l->rx_last;
    c->tx_seq = l->tx_seq;
    c->f = l->f;
    c->authed = l->authed; c->nonce_ok = l->nonce_ok; c->auth_fail = l->auth_fail;
    memcpy(c->nonce, l->nonce, sizeof c->nonce);
    c->auth_ctr = l->auth_ctr; c->auth_last = l->auth_last; c->auth_lock_until = l->auth_lock_until;
    c->baud_probation = l->baud_probation;
    c->baud_prev = l->baud_prev; c->baud_deadline = l->baud_deadline;
    c->payload_prev = l->payload_prev;
#if CLP_F_RX_FRAG
    c->ra_on = l->ra_on; c->ra_next = l->ra_next; c->ra_h1 = l->ra_h1; c->ra_len = l->ra_len;
    c->ra_buf = l->ra_buf;
#endif
}

void clp_select_link(clp_ctx_t *c, uint8_t link)
{
    if (link >= CLP_LINK_MAX || link == c->cur_link) return;
    link_save(c);
    c->cur_link = link;
    link_load(c);
}

int clp_link_config(clp_ctx_t *c, uint8_t link, uint8_t transport, uint16_t max_payload)
{
    clp_link_t *l;

    if (link >= CLP_LINK_MAX) return -1;
    if (max_payload > CLP_MAX_PAYLOAD) max_payload = CLP_MAX_PAYLOAD;
    if (max_payload < 8u) max_payload = 8u;

    l = &c->lnk[link];
    memset(l, 0, sizeof *l);
    l->used = 1;
    l->transport = transport;
    l->max_payload = max_payload;
    l->rx_st = 0;                                  /* S_SOF */
    c->dd_valid = 0;                               /* 链路重配后旧的去重应答不再有效 */

    if (link == c->cur_link) {                     /* 当前链路同步镜像 */
        c->transport = transport;
        c->max_payload = max_payload;
        c->rx_st = 0; c->rx_idx = 0; c->rx_crc = 0; c->rx_last = 0;
        c->tx_seq = 0;
        c->authed = 0; c->nonce_ok = 0; c->auth_fail = 0;
        memset(c->nonce, 0, sizeof c->nonce);
        c->auth_ctr = 0; c->auth_last = 0; c->auth_lock_until = 0;
        c->baud_probation = 0; c->baud_prev = 0; c->baud_deadline = 0; c->payload_prev = 0;
        c->f = l->f;
#if CLP_F_RX_FRAG
        c->ra_on = 0; c->ra_next = 0; c->ra_h1 = 0; c->ra_len = 0; c->ra_buf = l->ra_buf;
#endif
    }
    return 0;
}

void clp_set_tx(clp_ctx_t *c, clp_tx_fn_t fn, void *user)
{
    c->tx_fn = fn; c->tx_user = user;
}

void clp_init(clp_ctx_t *c, uint8_t transport)
{
    memset(c, 0, sizeof *c);
    c->cur_link = 0;
    c->dd_link = 0xFF;
    c->pend_link = 0;
    c->ota_owner = 0xFF;
    c->ota_evt_link = 0;
    c->baud = 115200;
    c->boot_ms = now_ms(c);
    c->log_level = 3;

    clp_link_config(c, 0, transport,
                    (transport == CLP_TR_BLE) ? CLP_DEF_PAYLOAD_BLE : CLP_DEF_PAYLOAD);
    c->f = c->lnk[0].f;
#if CLP_F_RX_FRAG
    c->ra_buf = c->lnk[0].ra_buf;
#endif
    clp_param_init(c);
    clp_ota_init(c);
}

void clp_evt_boot(clp_ctx_t *c)
{
    uint8_t b[3];
    b[0] = clp_hal_rst_reason();
    wr16(b + 1, CLP_FW_VER);
    clp_send_event(c, G_SYS, EVT_SYS_BOOT, b, 3);
}

void clp_evt_alert(clp_ctx_t *c, uint8_t bits, uint16_t value)
{
    uint8_t b[3]; b[0] = bits; wr16(b + 1, value);
    clp_send_event(c, G_SYS, EVT_SYS_ALERT, b, 3);
}
