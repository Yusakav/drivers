/* 蜂鸣器播放器：非阻塞状态机，一次只管一个音符；音效数据直接从 ROM / DataFlash 逐音符读取，不占 RAM 缓冲。 */
#include <string.h>
#include "clp.h"
#include "clp_hal.h"
#include "buzzer.h"

#if CLP_F_BUZZER

buz_cfg_t g_buz_cfg = { 60, 0, 50, 0, 0xFFFFFFFFu };

/* ------------------------------------------------------------------ 内置音效（ROM） */
#define N(f, d)  (uint8_t)((f) & 0xFF), (uint8_t)((f) >> 8), (uint8_t)(d)
#define SND(name, id, pri, loop, vol, cnt, ...)                                              \
    static const uint8_t name[] = { id, (uint8_t)(((pri) << 6) | (loop)), vol, cnt, __VA_ARGS__ }; \
    _Static_assert(sizeof(name) == 4u + 3u * (cnt), #name ": NOTE_CNT mismatch");

/*  名称         ID                      优先级 循环 音量 音符数  音符(Hz, ×10ms)                          */
SND(s_boot,      BUZ_SND_BOOT,           1, 1,  80, 4, N(523,8),  N(659,8),  N(784,8),  N(1047,16))
SND(s_key,       BUZ_SND_KEY,            0, 1,  60, 1, N(2700,3))
SND(s_sw_on,     BUZ_SND_SWITCH_ON,      0, 1,  70, 2, N(1800,4), N(2400,6))
SND(s_sw_off,    BUZ_SND_SWITCH_OFF,     0, 1,  70, 2, N(2400,4), N(1800,6))
SND(s_ok,        BUZ_SND_OK,             1, 1,  70, 2, N(2000,6), N(2600,10))
SND(s_error,     BUZ_SND_ERROR,          1, 1,  80, 3, N(800,15), N(0,5),    N(800,25))
SND(s_warn,      BUZ_SND_WARN,           2, 2,  90, 3, N(2000,10),N(0,10),   N(2000,10))
SND(s_alarm,     BUZ_SND_ALARM,          3, 15, 100,6, N(2700,20),N(0,10),   N(2700,20),N(0,10), N(2700,20),N(0,50))
SND(s_connect,   BUZ_SND_CONNECT,        1, 1,  70, 3, N(1500,5), N(2000,5), N(2500,8))
SND(s_disc,      BUZ_SND_DISCONNECT,     1, 1,  70, 3, N(2500,5), N(2000,5), N(1500,8))
SND(s_prov,      BUZ_SND_PROVISION,      1, 2,  70, 2, N(2200,8), N(0,12))
SND(s_prov_ok,   BUZ_SND_PROVISION_OK,   1, 1,  80, 4, N(1500,6), N(1900,6), N(2300,6), N(2700,12))
SND(s_ota_start, BUZ_SND_OTA_START,      1, 1,  70, 2, N(1200,8), N(1600,8))
SND(s_ota_done,  BUZ_SND_OTA_DONE,       1, 1,  80, 3, N(1600,8), N(1200,8), N(2000,16))
SND(s_low_bat,   BUZ_SND_LOW_BAT,        2, 2,  90, 3, N(1000,15),N(0,8),    N(700,25))

static const uint8_t *const k_rom[BUZ_SND_MAX + 1] = {
    [BUZ_SND_BOOT] = s_boot, [BUZ_SND_KEY] = s_key, [BUZ_SND_SWITCH_ON] = s_sw_on,
    [BUZ_SND_SWITCH_OFF] = s_sw_off, [BUZ_SND_OK] = s_ok, [BUZ_SND_ERROR] = s_error,
    [BUZ_SND_WARN] = s_warn, [BUZ_SND_ALARM] = s_alarm, [BUZ_SND_CONNECT] = s_connect,
    [BUZ_SND_DISCONNECT] = s_disc, [BUZ_SND_PROVISION] = s_prov, [BUZ_SND_PROVISION_OK] = s_prov_ok,
    [BUZ_SND_OTA_START] = s_ota_start, [BUZ_SND_OTA_DONE] = s_ota_done, [BUZ_SND_LOW_BAT] = s_low_bat,
};

/* ------------------------------------------------------------------ DataFlash 覆盖槽
 * 每槽独占一页(256B)： [0xA5][记录 4+3N 字节][CRC16(记录)] 其余 0xFF。擦除态/CRC 错 = 空槽。 */
#define SLOT_MAGIC 0xA5u
#define SLOT_OFF(i) (CLP_DF_BUZ_OFF + (uint32_t)(i) * CLP_DF_PAGE)
_Static_assert(1u + BUZ_REC_MAX + 2u <= 128u, "slot image must fit the 128B scratch");
_Static_assert(CLP_BUZ_SLOTS * CLP_DF_PAGE <= 0x800u, "buzzer slots exceed the reserved DataFlash window");

static int slot_valid(uint8_t i, uint8_t *id, uint8_t *cnt)
{
    uint8_t h[5], b[16], t[2];
    if (clp_hal_df_read(SLOT_OFF(i), h, 5)) return 0;
    if (h[0] != SLOT_MAGIC || h[1] < 1 || h[1] > BUZ_SND_MAX || h[4] > CLP_BUZ_MAX_NOTES) return 0;
    uint16_t n = (uint16_t)(4u + 3u * h[4]), done = 0, crc = 0xFFFF;
    while (done < n) {
        uint16_t k = (uint16_t)(n - done); if (k > sizeof b) k = sizeof b;
        if (clp_hal_df_read(SLOT_OFF(i) + 1u + done, b, k)) return 0;
        crc = clp_crc16(b, k, crc); done = (uint16_t)(done + k);
    }
    if (clp_hal_df_read(SLOT_OFF(i) + 1u + n, t, 2) || rd16(t) != crc) return 0;
    *id = h[1]; *cnt = h[4];
    return 1;
}

static int slot_find(uint8_t id)
{
    uint8_t sid, cnt;
    for (uint8_t i = 0; i < CLP_BUZ_SLOTS; i++) if (slot_valid(i, &sid, &cnt) && sid == id) return i;
    return -1;
}

/* ------------------------------------------------------------------ 播放器 */
enum { SRC_ROM, SRC_DF, SRC_RAM, SRC_TONE };

typedef struct {
    uint8_t  src, id, flags, vol, cnt;
    const uint8_t *notes;           /* ROM / RAM */
    uint32_t df_notes;              /* DataFlash 偏移 */
} snd_t;

static struct {
    snd_t    s;
    uint8_t  state, prio, loop, idx;
    uint16_t duty_pm, tone_hz, tone_ms;
    uint32_t note_end;
    uint8_t  done_valid, done_id, done_reason;
    uint8_t  inited;
} p;

static uint8_t pv_notes[3 * CLP_BUZ_MAX_NOTES];     /* 预览用的 RAM 副本 */
static volatile uint8_t s_req;                      /* ISR 安全邮箱 */

static int load_src(uint8_t id, snd_t *s)
{
    int i = slot_find(id);
    if (i >= 0) {
        uint8_t h[4];
        if (clp_hal_df_read(SLOT_OFF(i) + 1u, h, 4)) return 0;
        s->src = SRC_DF; s->id = h[0]; s->flags = h[1]; s->vol = h[2]; s->cnt = h[3];
        s->df_notes = SLOT_OFF(i) + 5u; s->notes = 0;
        return 1;
    }
    if (id <= BUZ_SND_MAX && k_rom[id]) {
        const uint8_t *r = k_rom[id];
        s->src = SRC_ROM; s->id = r[0]; s->flags = r[1]; s->vol = r[2]; s->cnt = r[3];
        s->notes = r + 4; s->df_notes = 0;
        return 1;
    }
    return 0;
}

static int read_note(const snd_t *s, uint8_t i, uint16_t *f, uint8_t *d)
{
    uint8_t b[3];
    if (s->src == SRC_DF) { if (clp_hal_df_read(s->df_notes + 3u * i, b, 3)) return -1; }
    else memcpy(b, s->notes + 3u * i, 3);
    *f = rd16(b); *d = b[2];
    return *d ? 0 : -1;                              /* 时长 0 视为数据损坏，终止播放 */
}

static void finish(uint8_t reason)
{
    buz_hw_tone(0, 0);
    if (p.state) { p.done_valid = 1; p.done_id = p.s.id; p.done_reason = reason; }
    p.state = BUZ_ST_IDLE;
}

static void start_note(void)
{
    if (p.s.src == SRC_TONE) {
        buz_hw_tone(p.tone_hz, p.duty_pm);
        p.note_end += p.tone_ms;
        return;
    }
    uint16_t f; uint8_t d;
    if (read_note(&p.s, p.idx, &f, &d)) { finish(BUZ_DONE_FINISHED); return; }
    buz_hw_tone(f, f ? p.duty_pm : 0);
    p.note_end += (uint32_t)d * 10u;
}

static uint16_t calc_duty(uint8_t vol, int apply_master)
{
    uint32_t dm = g_buz_cfg.duty_max > 100 ? 100u : g_buz_cfg.duty_max;
    uint32_t v  = vol > 100 ? 100u : vol;
    uint32_t m  = apply_master ? (g_buz_cfg.volume > 100 ? 100u : g_buz_cfg.volume) : 100u;
    return (uint16_t)(dm * 10u * v * m / 10000u);    /* ‰ */
}

static void begin(const snd_t *s, uint8_t vol_ov, uint8_t loop_ov, uint8_t kind, uint8_t prio)
{
    p.s = *s;
    p.state = kind ? BUZ_ST_PREVIEW : BUZ_ST_PLAYING;
    p.prio = prio;
    uint8_t lp = (loop_ov != BUZ_ARG_DEFAULT) ? loop_ov : (uint8_t)(s->flags & 0x0F);
    p.loop = lp ? (lp > 15 ? 15 : lp) : 1;
    p.idx = 0;
    p.duty_pm = calc_duty(vol_ov != BUZ_ARG_DEFAULT ? vol_ov : s->vol, !kind);
    p.note_end = clp_hal_ms();
    if (s->cnt == 0) { finish(BUZ_DONE_FINISHED); return; }
    start_note();
}

void buz_init(void)
{
    if (p.inited) return;
    p.inited = 1;
    buz_hw_init();
    buz_hw_tone(0, 0);
}

int buz_play_ex(uint8_t id, uint8_t vol, uint8_t loop)
{
    snd_t s;
    if (id < 1 || id > BUZ_SND_MAX || !load_src(id, &s)) return BUZ_PLAY_NOTFOUND;
    if (g_buz_cfg.mute || !((g_buz_cfg.enable_mask >> id) & 1u)) return BUZ_PLAY_SKIPPED;
    uint8_t prio = (uint8_t)(s.flags >> 6);
    if (p.state && prio < p.prio) return BUZ_PLAY_IGNORED;
    if (calc_duty(vol != BUZ_ARG_DEFAULT ? vol : s.vol, 1) == 0) return BUZ_PLAY_SKIPPED;
    if (p.state) finish(BUZ_DONE_PREEMPTED);
    begin(&s, vol, loop, 0, prio);
    return BUZ_PLAY_STARTED;
}

int  buz_play(uint8_t id)    { return buz_play_ex(id, BUZ_ARG_DEFAULT, BUZ_ARG_DEFAULT); }
void buz_request(uint8_t id) { s_req = id; }
void buz_stop(void)          { if (p.state) finish(BUZ_DONE_STOPPED); }
void buz_stop_id(uint8_t id) { if (p.state && (id == 0 || id == p.s.id)) finish(BUZ_DONE_STOPPED); }

int buz_tone(uint16_t hz, uint16_t dur_ms, uint8_t vol)
{
    if (hz < 50 || hz > 20000 || dur_ms == 0 || vol > 100) return BUZ_E_PARAM;
    if (p.state) finish(BUZ_DONE_PREEMPTED);
    memset(&p.s, 0, sizeof p.s);
    p.s.src = SRC_TONE; p.s.id = 0; p.s.cnt = 1;
    p.state = BUZ_ST_PREVIEW; p.prio = 4; p.loop = 1; p.idx = 0;
    p.tone_hz = hz; p.tone_ms = dur_ms;
    p.duty_pm = calc_duty(vol, 0);
    p.note_end = clp_hal_ms();
    start_note();
    return 0;
}

int buz_check_record(const uint8_t *rec, uint16_t len)
{
    if (len < 4) return BUZ_E_LEN;
    uint8_t cnt = rec[3];
    if (cnt > CLP_BUZ_MAX_NOTES) return BUZ_E_PARAM;
    if (len != 4u + 3u * cnt) return BUZ_E_LEN;
    if (rec[0] < 1 || rec[0] > BUZ_SND_MAX || rec[2] > 100 || (rec[1] & 0x30)) return BUZ_E_PARAM;
    for (uint8_t i = 0; i < cnt; i++) {
        uint16_t f = rd16(rec + 4 + 3 * i); uint8_t d = rec[6 + 3 * i];
        if (d == 0 || (f != 0 && (f < 50 || f > 20000))) return BUZ_E_PARAM;
    }
    return 0;
}

int buz_preview(const uint8_t *rec, uint16_t len)
{
    int rc = buz_check_record(rec, len);
    if (rc) return rc;
    if (p.state) finish(BUZ_DONE_PREEMPTED);
    memcpy(pv_notes, rec + 4, 3u * rec[3]);
    snd_t s = { SRC_RAM, rec[0], rec[1], rec[2], rec[3], pv_notes, 0 };
    begin(&s, BUZ_ARG_DEFAULT, BUZ_ARG_DEFAULT, 1, 4);
    return 0;
}

void buz_poll(void)
{
    uint8_t rq = s_req;
    if (rq) { s_req = 0; buz_play(rq); }
    if (!p.state) return;

    uint32_t now = clp_hal_ms();
    for (int guard = 0; guard < 16 && p.state && (int32_t)(now - p.note_end) >= 0; guard++) {
        if (p.s.src == SRC_TONE) { finish(BUZ_DONE_FINISHED); break; }
        if (++p.idx >= p.s.cnt) {
            if (p.loop != 15 && --p.loop == 0) { finish(BUZ_DONE_FINISHED); break; }
            p.idx = 0;
        }
        start_note();
    }
    if (p.state && (int32_t)(now - p.note_end) > 500) p.note_end = now;   /* 长时间没轮询：不要补播 */
}

void buz_status(uint8_t *state, uint8_t *id, uint8_t *loop_remain)
{
    *state = p.state; *id = p.state ? p.s.id : 0; *loop_remain = p.state ? p.loop : 0;
}

int buz_take_done(uint8_t *id, uint8_t *reason)
{
    if (!p.done_valid) return 0;
    *id = p.done_id; *reason = p.done_reason; p.done_valid = 0;
    return 1;
}

/* ------------------------------------------------------------------ 音效库 */
uint32_t buz_override_mask(void)
{
    uint32_t m = 0; uint8_t id, cnt;
    for (uint8_t i = 0; i < CLP_BUZ_SLOTS; i++) if (slot_valid(i, &id, &cnt)) m |= 1u << id;
    return m;
}

uint32_t buz_defined_mask(void)
{
    uint32_t m = buz_override_mask();
    for (uint8_t id = 1; id <= BUZ_SND_MAX; id++) if (k_rom[id]) m |= 1u << id;
    return m;
}

int buz_get(uint8_t id, uint8_t *out, uint8_t *src)
{
    if (id < 1 || id > BUZ_SND_MAX) return -1;
    int i = slot_find(id);
    if (i >= 0) {
        uint8_t h[4];
        if (clp_hal_df_read(SLOT_OFF(i) + 1u, h, 4)) return -1;
        uint16_t n = (uint16_t)(4u + 3u * h[3]);
        if (clp_hal_df_read(SLOT_OFF(i) + 1u, out, n)) return -1;
        *src = BUZ_SRC_USER; return n;
    }
    if (k_rom[id]) {
        uint16_t n = (uint16_t)(4u + 3u * k_rom[id][3]);
        memcpy(out, k_rom[id], n); *src = BUZ_SRC_BUILTIN; return n;
    }
    return -1;
}

int buz_set(const uint8_t *rec, uint16_t len, uint8_t *scratch)
{
    int rc = buz_check_record(rec, len);
    if (rc) return rc;
    buz_stop();                                      /* 擦写 DataFlash 前先停播（播放中可能正在读该槽） */

    int slot = slot_find(rec[0]);
    if (slot < 0) {
        uint8_t id, cnt;
        for (uint8_t i = 0; i < CLP_BUZ_SLOTS; i++) if (!slot_valid(i, &id, &cnt)) { slot = i; break; }
    }
    if (slot < 0) return BUZ_E_NOMEM;

    memset(scratch, 0xFF, 128);
    scratch[0] = SLOT_MAGIC;
    memcpy(scratch + 1, rec, len);
    wr16(scratch + 1 + len, clp_crc16(rec, len, 0xFFFF));
    if (clp_hal_df_erase(SLOT_OFF(slot), CLP_DF_PAGE)) return BUZ_E_FLASH;
    if (clp_hal_df_write(SLOT_OFF(slot), scratch, 128)) return BUZ_E_FLASH;
    return 0;
}

int buz_del(uint8_t id)
{
    uint8_t sid, cnt;
    if (id != 0xFF && (id < 1 || id > BUZ_SND_MAX)) return BUZ_E_PARAM;
    buz_stop();
    for (uint8_t i = 0; i < CLP_BUZ_SLOTS; i++) {
        if (id == 0xFF) {                            /* 全部恢复默认：连损坏的槽一起清掉 */
            if (clp_hal_df_erase(SLOT_OFF(i), CLP_DF_PAGE)) return BUZ_E_FLASH;
        } else if (slot_valid(i, &sid, &cnt) && sid == id) {
            if (clp_hal_df_erase(SLOT_OFF(i), CLP_DF_PAGE)) return BUZ_E_FLASH;
        }
    }
    return 0;
}

#endif /* CLP_F_BUZZER */
