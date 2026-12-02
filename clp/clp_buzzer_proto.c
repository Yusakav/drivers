/* 蜂鸣器的 CLP 命令绑定（USER 组 CMD 8~16）+ CFG 参数 + BUZ_DONE 事件。 */
#include "clp.h"
#include "clp_hal.h"
#include "buzzer.h"
#include "clp_buzzer_proto.h"

#if CLP_F_BUZZER

/* 记录最近一次 CLP 播放命令来自哪条链路，BUZ_DONE 事件回到原链路 */
static uint8_t g_buz_link;

static const clp_param_def_t k_buz_params[] = {
    /*  PARAM_ID            maxlen off  变量地址                    默认值        */
    { PID(0, 0x0110), 0, 0, &g_buz_cfg.volume,      60,         0 },   /* 0x0110 BUZ_VOLUME   U8  */
    { PID(0, 0x0111), 0, 0, &g_buz_cfg.mute,        0,          0 },   /* 0x0111 BUZ_MUTE     U8  */
    { PID(0, 0x0112), 0, 0, &g_buz_cfg.duty_max,    50,         0 },   /* 0x0112 BUZ_DUTY_MAX U8  */
    { PID(2, 0x0113), 0, 0, &g_buz_cfg.enable_mask, 0xFFFFFFFFu,0 },   /* 0x8113 BUZ_ENABLE   U32 */
    { PID(0, 0x0114), 0, 0, &g_buz_cfg.evt_en,      0,          0 },   /* 0x0114 BUZ_EVT_EN   U8  */
};

void clp_buz_init(clp_ctx_t *c)
{
    buz_init();
#if CLP_F_CFG
    clp_param_register_user(c, k_buz_params, (uint8_t)(sizeof k_buz_params / sizeof k_buz_params[0]));
#else
    (void)c;
#endif
}

void clp_buz_poll(clp_ctx_t *c)
{
    uint8_t id, why;
    buz_poll();
    if (buz_take_done(&id, &why) && g_buz_cfg.evt_en) {      /* 播放结束 / 被停止 / 被抢占 */
        uint8_t b[2] = { id, why };
        clp_send_event_link(c, g_buz_link, G_USER, EVT_USER_BUZ_DONE, b, 2);
    }
}

static int map_err(int rc)
{
    switch (rc) {
    case 0:           return ST_OK;
    case BUZ_E_LEN:   return ST_LEN_ERR;
    case BUZ_E_NOMEM: return ST_NO_MEM;
    case BUZ_E_FLASH: return ST_FLASH_ERR;
    default:          return ST_BAD_PARAM;
    }
}

/* PLAY: ID [VOL] [LOOP]（0xFF=用音效自带）→ RESULT(0=已开始 1=跳过 2=优先级低被忽略) */
int clp_buz_play(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    g_buz_link = c->cur_link;
    if (q->len < 1 || q->len > 3) return ST_LEN_ERR;
    uint8_t id = q->p[0];
    uint8_t vol  = q->len > 1 ? q->p[1] : BUZ_ARG_DEFAULT;
    uint8_t loop = q->len > 2 ? q->p[2] : BUZ_ARG_DEFAULT;
    if (id < 1 || id > BUZ_SND_MAX) return ST_BAD_PARAM;
    if ((vol != BUZ_ARG_DEFAULT && vol > 100) || (loop != BUZ_ARG_DEFAULT && loop > 15)) return ST_BAD_PARAM;
    int rc = buz_play_ex(id, vol, loop);
    if (rc == BUZ_PLAY_NOTFOUND) return ST_BAD_PARAM;
    r->d[0] = (uint8_t)rc; r->len = 1;
    return ST_OK;
}

/* STOP: [ID]，省略或 0 = 停当前 */
int clp_buz_stop(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c); CLP_UNUSED(r);
    if (q->len > 1) return ST_LEN_ERR;
    buz_stop_id(q->len ? q->p[0] : 0);
    return ST_OK;
}

/* TONE: FREQ(2) DUR_MS(2) VOL(1)，DUR ≤ 10000 */
int clp_buz_tone(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    g_buz_link = c->cur_link; CLP_UNUSED(r);
    if (q->len != 5) return ST_LEN_ERR;
    uint16_t dur = rd16(q->p + 2);
    if (dur > 10000) return ST_BAD_PARAM;
    return map_err(buz_tone(rd16(q->p), dur, q->p[4]));
}

/* STATUS → STATE(1) ID(1) LOOP_REMAIN(1) */
int clp_buz_status(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    if (q->len != 0) return ST_LEN_ERR;
    buz_status(&r->d[0], &r->d[1], &r->d[2]); r->len = 3;
    return ST_OK;
}

/* LIST → DEFINED(4) OVERRIDDEN(4) 位图，位 n = ID n */
int clp_buz_list(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    if (q->len != 0) return ST_LEN_ERR;
    wr32(r->d, buz_defined_mask()); wr32(r->d + 4, buz_override_mask()); r->len = 8;
    return ST_OK;
}

/* GET: ID → SRC(1: 0=内置 1=用户) + 完整记录 */
int clp_buz_get(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    if (q->len != 1) return ST_LEN_ERR;
    uint8_t src;
    int n = buz_get(q->p[0], r->d + 1, &src);
    if (n < 0) return ST_BAD_PARAM;
    r->d[0] = src; r->len = (uint16_t)(1 + n);
    return ST_OK;
}

/* SET: 完整记录，保存为用户覆盖（持久） */
int clp_buz_set(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(r);
    /* 借用发送缓冲做 128B 槽镜像：此时应答还没发，tx_buf 空闲 */
    _Static_assert(sizeof(((clp_ctx_t *)0)->tx_buf) >= 128, "tx_buf too small for slot scratch");
    int rc = buz_set(q->p, q->len, c->tx_buf);
    if (rc == BUZ_E_FLASH) c->flash_err = 1;
    return map_err(rc);
}

/* DEL: ID（0xFF=全部恢复默认） */
int clp_buz_del(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(r);
    if (q->len != 1) return ST_LEN_ERR;
    int rc = buz_del(q->p[0]);
    if (rc == BUZ_E_FLASH) c->flash_err = 1;
    return map_err(rc);
}

/* PREVIEW: 完整记录，临时播放，不保存 */
int clp_buz_preview(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    g_buz_link = c->cur_link; CLP_UNUSED(r);
    return map_err(buz_preview(q->p, q->len));
}

#endif
