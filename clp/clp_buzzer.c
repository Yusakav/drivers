/* 蜂鸣器外设扩展协议实现（GRP = 4 USER，CMD = 8 ~ 17）
 *
 * 记录存储：
 *   - 内置默认：ID 1..APP_BUZZER_SOUND_COUNT 映射到 app_buzzer_sounds 表
 *   - 用户覆盖：DataFlash 槽区（CLP_BUZ_SLOT_*），每槽 128B，页 256B 含 2 槽
 * 播放：驱动单次播放，CLP 层负责循环计数、优先级抢占与结束事件
 */
#include <string.h>
#include "clp.h"
#include "clp_hal.h"
#include "clp_buzzer.h"
// #include "app_buzzer.h"

#if CLP_F_BUZZER

/* ==================== 全局参数 ==================== */
static uint8_t  g_vol_master = 60u;
static uint8_t  g_mute       = 0u;
static uint8_t  g_duty_max   = 50u;
static uint32_t g_enable     = 0xFFFFFFFFu;

static const clp_param_def_t g_buz_params[] = {
    { BUZ_PID_VOLUME,   0u, 0u, &g_vol_master, 60u,         0 },
    { BUZ_PID_MUTE,     0u, 0u, &g_mute,       0u,          0 },
    { BUZ_PID_DUTY_MAX, 0u, 0u, &g_duty_max,   50u,         0 },
    { BUZ_PID_ENABLE,   0u, 0u, &g_enable,     0xFFFFFFFFu, 0 },
};
#define N_BUZ_PARAMS (sizeof g_buz_params / sizeof g_buz_params[0])

/* ==================== 播放状态 ==================== */
static struct {
    uint8_t playing;
    uint8_t id;
    uint8_t prio;
    uint8_t loop_total;   /* 1..14；0xFF = 无限 */
    uint8_t loop_done;
    uint8_t ncnt;
} g_buz;

static app_buzzer_note_t g_notes[CLP_BUZ_MAX_NOTES];
static uint8_t           g_slot[CLP_BUZ_SLOT_SIZE];
static uint8_t           g_rec[CLP_BUZ_SLOT_SIZE];   /* 兼作同页另一槽的读改写缓冲 */

/* ==================== 工具 ==================== */
static void buz_apply_volume(uint8_t vol)
{
    uint32_t duty;
    if (vol > 100u) vol = 100u;
    duty = ((uint32_t)vol * g_duty_max) / 100u;
    if (duty > 100u) duty = 100u;
    app_buzzer_set_volume((uint8_t)duty);
}

static void buz_send_done(clp_ctx_t *c, uint8_t id, uint8_t reason)
{
    uint8_t p[3];
    p[0] = id; p[1] = reason; p[2] = 0u;
    clp_send_event(c, G_USER, EVT_USER_BUZ_DONE, p, 3u);
}

static void buz_stop_current(clp_ctx_t *c, uint8_t reason)
{
    uint8_t id = g_buz.id;
    if (!g_buz.playing) return;
    app_buzzer_off();
    g_buz.playing = 0u;
    buz_send_done(c, id, reason);
}

/* ==================== 记录：内置默认 ==================== */
static int rec_builtin(uint8_t id, uint8_t *out, uint8_t *out_len)
{
    const app_buzzer_sound_cfg_t *cfg;
    uint8_t n, i;

    if (id < 1u || id > APP_BUZZER_SOUND_COUNT) return 1;
    cfg = &g_app_buzzer_sound_table[id - 1u];
    n = (uint8_t)cfg->note_count;
    if (n > CLP_BUZ_MAX_NOTES) n = CLP_BUZ_MAX_NOTES;

    out[0] = id;
    out[1] = 0x01u;                       /* PRIO=0, LOOP=1 */
    out[2] = g_vol_master;
    out[3] = n;
    for (i = 0; i < n; i++) {
        uint16_t f = cfg->notes[i].freq_hz;
        uint32_t d = (uint32_t)cfg->notes[i].duration_ms / 10u;
        if (d > 255u) d = 255u;
        out[4u + 3u * i + 0u] = (uint8_t)f;
        out[4u + 3u * i + 1u] = (uint8_t)(f >> 8);
        out[4u + 3u * i + 2u] = (uint8_t)d;
    }
    *out_len = (uint8_t)(4u + 3u * n);
    return 0;
}

/* ==================== 记录：用户覆盖 ==================== */
static int rec_override(uint8_t id, uint8_t *out, uint8_t *out_len)
{
    uint8_t i;

    for (i = 0; i < CLP_BUZ_SLOT_NUM; i++) {
        uint32_t off = (uint32_t)CLP_BUZ_SLOT_BASE + (uint32_t)i * CLP_BUZ_SLOT_SIZE;
        uint8_t n, len;
        if (clp_hal_df_read(off, g_slot, CLP_BUZ_SLOT_SIZE)) return -1;
        if (g_slot[0] != id) continue;
        n = g_slot[1u + 3u];                             /* RECORD[3] = NOTE_CNT */
        if (n > CLP_BUZ_MAX_NOTES) return -1;
        len = (uint8_t)(4u + 3u * n);
        memcpy(out, g_slot + 1u, len);
        *out_len = len;
        return 0;
    }
    return 1;
}

static int rec_load(uint8_t id, uint8_t *out, uint8_t *out_len, uint8_t *src)
{
    int r = rec_override(id, out, out_len);
    if (r == 0) { *src = 1u; return 0; }
    if (r < 0) return -1;
    r = rec_builtin(id, out, out_len);
    if (r == 0) { *src = 0u; return 0; }
    return 1;
}

static int rec_valid(const uint8_t *p, uint16_t len)
{
    uint8_t n;
    if (len < 4u) return 0;
    if (p[0] < 1u || p[0] > 31u) return 0;
    if (p[2] > 100u) return 0;
    n = p[3];
    if (n > CLP_BUZ_MAX_NOTES) return 0;
    if (len != (uint16_t)(4u + 3u * n)) return 0;
    return 1;
}

/* 页级读-改-写：槽 128B，页 256B 含 2 槽；g_rec 临时保存同页另一槽 */
static int slot_store(uint8_t idx, const uint8_t *rec, uint8_t len)
{
    uint32_t page_off = (uint32_t)CLP_BUZ_SLOT_BASE + ((uint32_t)idx / 2u) * 256u;
    uint8_t  other = (uint8_t)(idx ^ 1u);
    const uint8_t *first, *second;

    if (clp_hal_df_read(page_off + (uint32_t)(other % 2u) * CLP_BUZ_SLOT_SIZE,
                        g_rec, CLP_BUZ_SLOT_SIZE)) return -1;

    memset(g_slot, 0xFF, CLP_BUZ_SLOT_SIZE);
    g_slot[0] = rec[0];
    memcpy(g_slot + 1u, rec, len);

    first  = (idx % 2u == 0u) ? g_slot : g_rec;
    second = (idx % 2u == 0u) ? g_rec : g_slot;

    if (clp_hal_df_erase(page_off, 256u)) return -1;
    if (clp_hal_df_write(page_off, first, CLP_BUZ_SLOT_SIZE)) return -1;
    if (clp_hal_df_write(page_off + CLP_BUZ_SLOT_SIZE, second, CLP_BUZ_SLOT_SIZE)) return -1;
    return 0;
}

static int slot_erase(uint8_t idx)
{
    uint32_t page_off = (uint32_t)CLP_BUZ_SLOT_BASE + ((uint32_t)idx / 2u) * 256u;
    uint8_t  other = (uint8_t)(idx ^ 1u);
    const uint8_t *first, *second;
    static const uint8_t blank[CLP_BUZ_SLOT_SIZE] = { [0 ... (CLP_BUZ_SLOT_SIZE - 1u)] = 0xFF };

    if (clp_hal_df_read(page_off + (uint32_t)(other % 2u) * CLP_BUZ_SLOT_SIZE,
                        g_rec, CLP_BUZ_SLOT_SIZE)) return -1;

    first  = (idx % 2u == 0u) ? blank : g_rec;
    second = (idx % 2u == 0u) ? g_rec : blank;

    if (clp_hal_df_erase(page_off, 256u)) return -1;
    if (clp_hal_df_write(page_off, first, CLP_BUZ_SLOT_SIZE)) return -1;
    if (clp_hal_df_write(page_off + CLP_BUZ_SLOT_SIZE, second, CLP_BUZ_SLOT_SIZE)) return -1;
    return 0;
}

static int rec_save(const uint8_t *rec, uint8_t len)
{
    uint8_t i, id = rec[0];
    int slot = -1, free_slot = -1;

    for (i = 0; i < CLP_BUZ_SLOT_NUM; i++) {
        uint32_t off = (uint32_t)CLP_BUZ_SLOT_BASE + (uint32_t)i * CLP_BUZ_SLOT_SIZE;
        uint8_t hdr;
        if (clp_hal_df_read(off, &hdr, 1u)) return -1;
        if (hdr == id) { slot = (int)i; break; }
        if (hdr == 0xFFu && free_slot < 0) free_slot = (int)i;
    }
    if (slot < 0) {
        slot = free_slot;
        if (slot < 0) return 1;                          /* 槽满 */
    }
    return slot_store((uint8_t)slot, rec, len) ? -1 : 0;
}

static int rec_del(uint8_t id)
{
    uint8_t i;
    int rc = 0;

    for (i = 0; i < CLP_BUZ_SLOT_NUM; i++) {
        uint32_t off = (uint32_t)CLP_BUZ_SLOT_BASE + (uint32_t)i * CLP_BUZ_SLOT_SIZE;
        uint8_t hdr;
        if (clp_hal_df_read(off, &hdr, 1u)) return -1;
        if (hdr == 0xFFu) continue;
        if (id != 0xFFu && hdr != id) continue;
        if (slot_erase(i)) rc = -1;
    }
    return rc;
}

static uint32_t defined_mask(uint8_t overridden_only)
{
    uint32_t m = 0u;
    uint8_t i, id;

    if (!overridden_only) {
        for (id = 1u; id <= APP_BUZZER_SOUND_COUNT && id <= 31u; id++) m |= BUZ_ID_BIT(id);
    }
    for (i = 0; i < CLP_BUZ_SLOT_NUM; i++) {
        uint32_t off = (uint32_t)CLP_BUZ_SLOT_BASE + (uint32_t)i * CLP_BUZ_SLOT_SIZE;
        uint8_t hdr;
        if (clp_hal_df_read(off, &hdr, 1u) == 0 && hdr >= 1u && hdr <= 31u) m |= BUZ_ID_BIT(hdr);
    }
    return m;
}

/* ==================== 播放 ==================== */
static uint8_t rec_to_notes(const uint8_t *rec)
{
    uint8_t n = rec[3], i;
    if (n > CLP_BUZ_MAX_NOTES) n = CLP_BUZ_MAX_NOTES;
    for (i = 0; i < n; i++) {
        const uint8_t *q = rec + 4u + 3u * i;
        g_notes[i].freq_hz = (uint16_t)(q[0] | ((uint16_t)q[1] << 8));
        g_notes[i].duration_ms = (uint16_t)((uint16_t)q[2] * 10u);
    }
    return n;
}

/* 返回 BUZ_RESULT_* */
static uint8_t buz_play_record(clp_ctx_t *c, const uint8_t *rec, uint8_t vol_ovr, uint8_t loop_ovr)
{
    uint8_t id = rec[0];
    uint8_t prio = (uint8_t)((rec[1] >> 6) & 3u);
    uint8_t loop = (uint8_t)(rec[1] & 0x0Fu);
    uint8_t vol = rec[2];
    uint8_t n;

    if (vol_ovr != 0xFFu) vol = vol_ovr;
    if (loop_ovr != 0xFFu && loop_ovr != 0u) loop = loop_ovr;
    if (vol > 100u) vol = 100u;
    if (loop == 0u) loop = 1u;

    if ((g_mute != 0u) || ((g_enable & BUZ_ID_BIT(id)) == 0u)) return BUZ_RESULT_SKIPPED;
    if (g_buz.playing && prio < g_buz.prio) return BUZ_RESULT_LOW_PRIO;
    if (g_buz.playing) buz_stop_current(c, BUZ_REASON_PREEMPT);

    n = rec_to_notes(rec);
    buz_apply_volume(vol);

    g_buz.playing = 1u;
    g_buz.id = id;
    g_buz.prio = prio;
    g_buz.loop_total = (loop >= 15u) ? 0xFFu : loop;
    g_buz.loop_done = 0u;
    g_buz.ncnt = n;

    (void)app_buzzer_play_notes(g_notes, n, 0u);
    return BUZ_RESULT_STARTED;
}

static void buz_play_tone(clp_ctx_t *c, uint16_t freq, uint16_t dur_ms, uint8_t vol)
{
    if (g_buz.playing) buz_stop_current(c, BUZ_REASON_PREEMPT);

    buz_apply_volume(vol);
    g_buz.playing = 1u;
    g_buz.id = 0u;
    g_buz.prio = 3u;
    g_buz.loop_total = 1u;
    g_buz.loop_done = 0u;
    g_buz.ncnt = 0u;

    if (freq == 0u) {
        app_buzzer_off();
        g_buz.playing = 0u;
    } else {
        (void)app_buzzer_beep(freq, dur_ms);
    }
}

/* ==================== 对外 ==================== */
void clp_buzzer_init(clp_ctx_t *c)
{
    memset(&g_buz, 0, sizeof g_buz);
#if CLP_F_CFG
    clp_param_register_user(c, g_buz_params, (uint8_t)N_BUZ_PARAMS);
#else
    (void)c;
#endif
}

void clp_buzzer_poll(clp_ctx_t *c)
{
    if (!g_buz.playing) return;
    if (app_buzzer_is_playing()) return;

    if (g_buz.loop_total == 0xFFu ||
        (uint16_t)((uint16_t)g_buz.loop_done + 1u) < (uint16_t)g_buz.loop_total) {
        g_buz.loop_done++;
        (void)app_buzzer_play_notes(g_notes, g_buz.ncnt, 0u);
        return;
    }

    g_buz.playing = 0u;
    buz_send_done(c, g_buz.id, BUZ_REASON_DONE);
}

int clp_h_buz(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    switch (q->cmd) {
    case USER_BUZ_PLAY: {
        uint8_t id, vol = 0xFFu, loop = 0xFFu, src = 0u, len = 0u;
        if (q->len < 1u || q->len > 3u) return ST_LEN_ERR;
        id = q->p[0];
        if (id < 1u || id > 31u) return ST_BAD_PARAM;
        if (q->len >= 2u) vol = q->p[1];
        if (q->len >= 3u) loop = q->p[2];
        if (vol != 0xFFu && vol > 100u) return ST_BAD_PARAM;
        if (loop != 0xFFu && loop > 15u) return ST_BAD_PARAM;
        if (rec_load(id, g_rec, &len, &src) != 0) return ST_BAD_PARAM;
        r->d[0] = buz_play_record(c, g_rec, vol, loop);
        r->len = 1u;
        return ST_OK;
    }
    case USER_BUZ_STOP: {
        uint8_t id = 0u;
        if (q->len > 1u) return ST_LEN_ERR;
        if (q->len == 1u) id = q->p[0];
        if (id > 31u) return ST_BAD_PARAM;
        if (g_buz.playing && (id == 0u || id == g_buz.id)) buz_stop_current(c, BUZ_REASON_STOP);
        r->len = 0u;
        return ST_OK;
    }
    case USER_BUZ_TONE: {
        uint16_t freq, dur;
        if (q->len != 5u) return ST_LEN_ERR;
        freq = rd16(q->p);
        dur = rd16(q->p + 2);
        if (q->p[4] > 100u) return ST_BAD_PARAM;
        buz_play_tone(c, freq, dur, q->p[4]);
        r->len = 0u;
        return ST_OK;
    }
    case USER_BUZ_STATUS:
        if (q->len != 0u) return ST_LEN_ERR;
        r->d[0] = g_buz.playing ? 1u : 0u;
        r->d[1] = g_buz.id;
        r->d[2] = g_buz.playing
                      ? (uint8_t)((g_buz.loop_total == 0xFFu) ? 15u
                                                             : (uint8_t)(g_buz.loop_total - g_buz.loop_done))
                      : 0u;
        r->len = 3u;
        return ST_OK;
    case USER_BUZ_LIST: {
        if (q->len != 0u) return ST_LEN_ERR;
        wr32(r->d + 0u, defined_mask(0u));
        wr32(r->d + 4u, defined_mask(1u));
        r->len = 8u;
        return ST_OK;
    }
    case USER_BUZ_GET: {
        uint8_t id, len = 0u, src = 0u;
        int rc;
        if (q->len != 1u) return ST_LEN_ERR;
        id = q->p[0];
        if (id < 1u || id > 31u) return ST_BAD_PARAM;
        rc = rec_load(id, g_rec, &len, &src);
        if (rc != 0) return (rc < 0) ? ST_FLASH_ERR : ST_BAD_PARAM;
        r->d[0] = src;
        memcpy(r->d + 1u, g_rec, len);
        r->len = (uint16_t)(1u + len);
        return ST_OK;
    }
    case USER_BUZ_SET: {
        int rc;
        if (!rec_valid(q->p, q->len)) return ST_LEN_ERR;
        if (g_buz.playing && g_buz.id == q->p[0]) buz_stop_current(c, BUZ_REASON_STOP);
        rc = rec_save(q->p, (uint8_t)q->len);
        if (rc == 1) return ST_NO_MEM;
        if (rc < 0) return ST_FLASH_ERR;
        r->len = 0u;
        return ST_OK;
    }
    case USER_BUZ_DEL: {
        uint8_t id;
        if (q->len != 1u) return ST_LEN_ERR;
        id = q->p[0];
        if (id != 0xFFu && (id < 1u || id > 31u)) return ST_BAD_PARAM;
        if (g_buz.playing && (id == 0xFFu || id == g_buz.id)) buz_stop_current(c, BUZ_REASON_STOP);
        if (rec_del(id)) return ST_FLASH_ERR;
        r->len = 0u;
        return ST_OK;
    }
    case USER_BUZ_PREVIEW:
        if (!rec_valid(q->p, q->len)) return ST_LEN_ERR;
        r->d[0] = buz_play_record(c, q->p, 0xFFu, 0xFFu);
        r->len = 1u;
        return ST_OK;
    default:
        return ST_UNSUPPORTED;
    }
}

#endif /* CLP_F_BUZZER */
