/* 主机侧自测：用内存模拟 Flash/DataFlash，驱动完整协议栈。
 * 构建：gcc -std=gnu11 -DCLP_F_RX_FRAG=1 -I.. test_host.c ../clp_*.c -o t && ./t */
#include <stdio.h>
#include <string.h>
#include "clp.h"
#include "clp_hal.h"
#include "buzzer.h"
#include "clp_buzzer.h"

static uint8_t g_flash[0x80000], g_df[0x8000], g_tx[8192];
static int g_txn, g_reset_mode = -1, g_fail;
static uint32_t g_ms;
static const uint8_t KEY[32] = "0123456789abcdef0123456789abcdef";

uint32_t clp_hal_ms(void) { return g_ms; }
void clp_hal_tx(const uint8_t *p, uint16_t n) { memcpy(g_tx + g_txn, p, n); g_txn += n; }
void clp_hal_reset(uint8_t m) { g_reset_mode = m; }
void clp_hal_get_uid(uint8_t u[8]) { memset(u, 0xAB, 8); }
uint16_t clp_hal_chip_id(void) { return 0x0582; }
uint8_t clp_hal_rst_reason(void) { return 0; }
int clp_hal_flash_read(uint32_t a, void *b, uint32_t n) { if (a + n > sizeof g_flash) return -1; memcpy(b, g_flash + a, n); return 0; }
int clp_hal_flash_erase(uint32_t a, uint32_t n) { if ((a & 4095) || (n & 4095) || a + n > sizeof g_flash) return -1; memset(g_flash + a, 0xFF, n); return 0; }
int clp_hal_flash_write(uint32_t a, const void *b, uint32_t n) {
    if ((a & 3) || (n & 3) || a + n > sizeof g_flash) return -1;
    for (uint32_t i = 0; i < n; i++) if (g_flash[a + i] != 0xFF) { printf("  !! flash double-write @%X\n", a + i); return -1; }
    memcpy(g_flash + a, b, n); return 0; }
int clp_hal_df_read(uint32_t o, void *b, uint32_t n) { memcpy(b, g_df + o, n); return 0; }
int clp_hal_df_erase(uint32_t o, uint32_t n) { memset(g_df + o, 0xFF, n); return 0; }
int clp_hal_df_write(uint32_t o, const void *b, uint32_t n) { memcpy(g_df + o, b, n); return 0; }
void clp_hal_rand(uint8_t *b, uint8_t n) { static uint8_t k = 1; while (n--) *b++ = (uint8_t)(k += 37); }
const uint8_t *clp_hal_auth_key(void) { return KEY; }
int clp_hal_user_raw(const uint8_t *in, uint16_t n, uint8_t *out, uint16_t *on, uint16_t mx) {
    if (n > mx) return -1; for (uint16_t i = 0; i < n; i++) out[i] = in[n - 1 - i]; *on = n; return 0; }
static int g_iap;
int clp_hal_iap_commit(void) { g_iap++; return 0; }
int clp_hal_fault_dump(uint32_t o[4]) { (void)o; return -1; }

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); g_fail++; } } while (0)

static clp_ctx_t C;
#define INIT() do { clp_init(&C, CLP_TR_USB); clp_buz_init(&C); } while (0)
static uint16_t g_hz, g_duty;
void buz_hw_init(void) {}
void buz_hw_tone(uint16_t hz, uint16_t d) { g_hz = hz; g_duty = d; }
typedef struct { uint8_t type, ack, frag, seq, grp, cmd, len, p[CLP_MAX_PAYLOAD]; } fr_t;
static fr_t R[8]; static int NR;

static int mk(uint8_t *o, uint8_t t, uint8_t a, uint8_t f, uint8_t seq, uint8_t g, uint8_t c, const uint8_t *p, uint8_t n) {
    o[0] = CLP_SOF; o[1] = H0_MAKE(t, a, f, seq); o[2] = H1_MAKE(g, c); o[3] = n;
    if (n) memcpy(o + 4, p, n);
    uint16_t crc = clp_crc16(o + 1, 3u + n, 0xFFFF); o[4 + n] = (uint8_t)crc; o[5 + n] = (uint8_t)(crc >> 8);
    return 6 + n; }
static void parse(void) {
    NR = 0; int i = 0;
    while (i + 6 <= g_txn && NR < 8) {
        uint8_t n = g_tx[i + 3]; fr_t *f = &R[NR++];
        CHECK(clp_crc16(g_tx + i + 1, 3u + n, 0xFFFF) == rd16(g_tx + i + 4 + n));
        f->type = H0_TYPE(g_tx[i+1]); f->ack = H0_ACK(g_tx[i+1]); f->frag = H0_FRAG(g_tx[i+1]); f->seq = H0_SEQ(g_tx[i+1]);
        f->grp = H1_GRP(g_tx[i+2]); f->cmd = H1_CMD(g_tx[i+2]); f->len = n; memcpy(f->p, g_tx + i + 4, n);
        i += 6 + n; } }
static void feed(const uint8_t *b, int n) { for (int i = 0; i < n; i++) clp_rx_byte(&C, b[i]); }
static uint8_t SEQ;
static void X(uint8_t t, uint8_t a, uint8_t g, uint8_t c, const uint8_t *p, uint8_t n) {
    uint8_t b[CLP_MAX_PAYLOAD + 6]; int l = mk(b, t, a, 0, SEQ++ & 15, g, c, p, n);
    g_txn = 0; feed(b, l); parse(); }
#define ST() (R[0].p[0] & 0x0F)

static void authenticate(void) {
    X(T_CMD, 1, G_SYS, SYS_AUTH_REQ, 0, 0); CHECK(ST() == ST_OK && R[0].len == 9);
    uint8_t mac[32]; clp_hmac_sha256(KEY, 32, R[0].p + 1, 8, mac);
    X(T_CMD, 1, G_SYS, SYS_AUTH_RESP, mac, 8); CHECK(ST() == ST_OK && (R[0].p[0] & FL_AUTHED)); }

static uint8_t IMG[10000];
static void ota_start(int resume, uint16_t *recv) {
    uint8_t p[13] = { (uint8_t)((2 << 6) | resume), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0 };
    wr16(p + 1, FW_VER(1, 0, 1) + 100); wr32(p + 3, sizeof IMG); wr32(p + 7, clp_crc32(IMG, sizeof IMG, 0));
    X(T_CMD, 1, G_OTA, OTA_START, p, 13);
    CHECK(ST() == ST_OK && R[0].len == 3); CHECK(R[0].p[1] == 2); (void)recv; }
static void send_blk(uint16_t idx, int ack) {
    uint8_t p[130]; uint32_t off = (uint32_t)idx * 128, n = sizeof IMG - off; if (n > 128) n = 128;
    uint32_t pad = (n + 3) & ~3u; memset(p, 0xFF, sizeof p); wr16(p, idx); memcpy(p + 2, IMG + off, n);
    X(T_DATA, ack, G_OTA, OTA_DATA, p, (uint8_t)(2 + pad)); }

int main(void) {
    /* ---- 算法向量 ---- */
    CHECK(clp_crc16((const uint8_t *)"123456789", 9, 0xFFFF) == 0x29B1);
    CHECK(clp_crc32((const uint8_t *)"123456789", 9, 0) == 0xCBF43926u);
    uint8_t h[32]; clp_sha256((const uint8_t *)"abc", 3, h); CHECK(h[0] == 0xba && h[1] == 0x78 && h[31] == 0xad);
    clp_hmac_sha256((const uint8_t *)"Jefe", 4, (const uint8_t *)"what do ya want for nothing?", 28, h);
    CHECK(h[0] == 0x5b && h[1] == 0xdc && h[31] == 0x43);

    memset(g_flash, 0xFF, sizeof g_flash); memset(g_df, 0xFF, sizeof g_df);
    for (unsigned i = 0; i < sizeof IMG; i++) IMG[i] = (uint8_t)(i * 7 + 3);
    INIT();

    /* ---- PING / INFO ---- */
    X(T_CMD, 1, G_SYS, SYS_PING, 0, 0); CHECK(NR == 1 && ST() == ST_OK && R[0].p[1] == CLP_VER && R[0].p[2] == CLP_MAX_PAYLOAD);
    uint8_t m[2] = { 0xFF, 0x0F }; X(T_CMD, 1, G_INFO, INFO_GET, m, 2);
    CHECK(ST() == ST_OK); CHECK(rd16(R[0].p + 1) == (IB_UID|IB_HW_VER|IB_FW_VER|IB_BUILD|IB_UPTIME|IB_RST|IB_FLAGS|IB_OTA|IB_MEM|IB_LINK|IB_CHIP));

    /* ---- 重同步：假 SOF 前缀吞掉了真帧的前几字节 ---- */
    { uint8_t b[6 + 4]; uint8_t fake[4] = { 0xA5, 0x01, 0x02, 0x03 }; memcpy(b, fake, 4);
      mk(b + 4, T_CMD, 1, 0, 9, G_SYS, SYS_PING, 0, 0); g_txn = 0; feed(b, 10); parse(); CHECK(NR == 1 && R[0].seq == 9); }

    /* ---- 去重：同 SEQ 重发不重复执行 ---- */
    { uint8_t b[16]; uint8_t t[4] = { 1, 2, 3, 4 }; int l = mk(b, T_CMD, 1, 0, 5, G_SYS, SYS_TIME_SYNC, t, 4);
      g_txn = 0; feed(b, l); parse(); CHECK(NR == 1); int first = g_txn; g_txn = 0; feed(b, l); CHECK(g_txn == first); CHECK(C.time_valid); }

    /* ---- 认证保护 / 延迟重启 ---- */
    { uint8_t p[13] = {0}; X(T_CMD, 1, G_OTA, OTA_START, p, 13); CHECK(ST() == ST_AUTH_ERR); }
    { uint8_t rb = (0 << 5) | 5; X(T_CMD, 1, G_SYS, SYS_REBOOT, &rb, 1); CHECK(ST() == ST_OK && (R[0].p[0] & FL_DEFERRED));
      CHECK(g_reset_mode < 0); clp_poll(&C); CHECK(g_reset_mode < 0); g_ms += 600; clp_poll(&C); CHECK(g_reset_mode == 0); g_reset_mode = -1; }

    /* ---- 认证规则 ---- */
    { /* 与上位机约定一致的密钥与摘要：HMAC-SHA256("CLP_SECRET_KEY_1234567890ABCDEF!", nonce)[0..7] */
      /* 跨端测试向量：key="CLP_SECRET_KEY_1234567890ABCDEF!" nonce=00..07 → MAC8=21f76cb881a92c5b */
      { static const uint8_t k2[32] = "CLP_SECRET_KEY_1234567890ABCDEF!"; const uint8_t nn[8] = {0,1,2,3,4,5,6,7}; uint8_t mac[32];
        clp_hmac_sha256(k2, 32, nn, 8, mac);
        static const uint8_t exp[8] = {0x21,0xf7,0x6c,0xb8,0x81,0xa9,0x2c,0x5b};
        CHECK(memcmp(mac, exp, 8) == 0); }
      uint8_t n1[8]; X(T_CMD, 1, G_SYS, SYS_AUTH_REQ, 0, 0); memcpy(n1, R[0].p + 1, 8);
      X(T_CMD, 1, G_SYS, SYS_AUTH_REQ, 0, 0); CHECK(memcmp(n1, R[0].p + 1, 8) != 0);     /* 每次 nonce 不同 */
      /* 失败：计数，nonce 被擦除、不可重放 */
      uint8_t bad[8] = {0}; X(T_CMD, 1, G_SYS, SYS_AUTH_RESP, bad, 8); CHECK(ST() == ST_AUTH_ERR);
      int zero = 1; for (int i = 0; i < 8; i++) zero &= (C.nonce[i] == 0); CHECK(zero && !C.nonce_ok);
      X(T_CMD, 1, G_SYS, SYS_AUTH_RESP, bad, 8); CHECK(ST() == ST_STATE_ERR);            /* 没有 nonce */
      /* 正确响应后再来一个坏响应：不撤销已有会话 */
      authenticate();
      X(T_CMD, 1, G_SYS, SYS_AUTH_REQ, 0, 0); X(T_CMD, 1, G_SYS, SYS_AUTH_RESP, bad, 8);
      CHECK(ST() == ST_AUTH_ERR && (R[0].p[0] & FL_AUTHED) && C.authed);
      /* 重放：用旧 nonce 的合法响应再发一次 → 失败 */
      { uint8_t mac[32]; X(T_CMD, 1, G_SYS, SYS_AUTH_REQ, 0, 0); uint8_t nn[8]; memcpy(nn, R[0].p + 1, 8);
        clp_hmac_sha256(KEY, 32, nn, 8, mac); X(T_CMD, 1, G_SYS, SYS_AUTH_RESP, mac, 8); CHECK(ST() == ST_OK);
        X(T_CMD, 1, G_SYS, SYS_AUTH_RESP, mac, 8); CHECK(ST() == ST_STATE_ERR); }
      /* 空闲超时 60s 与保活：每次合法帧刷新，累计 >60s 但每次间隔 <60s 仍有效 */
      for (int i = 0; i < 3; i++) { g_ms += 50000; X(T_CMD, 1, G_OTA, OTA_QUERY, 0, 0); CHECK(R[0].p[0] & FL_AUTHED); }
      { uint8_t p[13] = {0}; g_ms += 61000; clp_poll(&C); CHECK(!C.authed);
        X(T_CMD, 1, G_OTA, OTA_START, p, 13); CHECK(ST() == ST_AUTH_ERR); }
      /* DBG.READ_MEM 读 Flash 需认证 */
      { uint8_t rm[5]; wr32(rm, CLP_APP_BASE); rm[4] = 16; X(T_CMD, 1, G_DBG, DBG_READ_MEM, rm, 5); CHECK(ST() == ST_AUTH_ERR); }
      /* 暴力破解：连续 5 次失败 → 锁定 5s，期间 REQ / RESP 都是 BUSY */
      for (int i = 0; i < 5; i++) { X(T_CMD, 1, G_SYS, SYS_AUTH_REQ, 0, 0); X(T_CMD, 1, G_SYS, SYS_AUTH_RESP, bad, 8); CHECK(ST() == ST_AUTH_ERR); }
      X(T_CMD, 1, G_SYS, SYS_AUTH_REQ, 0, 0);  CHECK(ST() == ST_BUSY);
      X(T_CMD, 1, G_SYS, SYS_AUTH_RESP, bad, 8); CHECK(ST() == ST_BUSY);                 /* 无 nonce 也是 BUSY */
      g_ms += 5001; authenticate(); CHECK(C.authed); }

    /* ---- 分片：请求 2 片重组 + 应答分片发送 ---- */
    { uint8_t e[90], b[CLP_MAX_PAYLOAD + 6]; for (int i = 0; i < 90; i++) e[i] = (uint8_t)i; C.max_payload = 40; g_txn = 0;
      int l = mk(b, T_CMD, 0, 1, 10, G_DBG, DBG_ECHO, e, 60); feed(b, l); CHECK(g_txn == 0);
      l = mk(b, T_CMD, 1, 0, 11, G_DBG, DBG_ECHO, e + 60, 30); feed(b, l); parse();
      CHECK(NR == 3 && R[0].frag && R[1].frag && !R[2].frag); int ok = (R[0].len + R[1].len + R[2].len == 91);
      uint8_t all[100]; int k = 0; for (int i = 0; i < NR; i++) { memcpy(all + k, R[i].p, R[i].len); k += R[i].len; }
      for (int i = 0; ok && i < 90; i++) ok = all[1 + i] == e[i]; CHECK(ok); C.max_payload = CLP_MAX_PAYLOAD; }

    /* ---- USER.RAW 透传 ---- */
    { uint8_t d[3] = { 1, 2, 3 }; X(T_CMD, 1, G_USER, USER_RAW, d, 3); CHECK(ST() == ST_OK && R[0].p[1] == 3 && R[0].p[3] == 1); }

    /* ---- OTA（含缺块、重复、断点续传、拷贝） ---- */
    authenticate();
    uint16_t recv = 0; memset(g_flash + CLP_STAGE_BASE, 0xAA, CLP_STAGE_SIZE);   /* 模拟 ImageB 里的旧固件 */
    ota_start(0, &recv);
    send_blk(0, 0); CHECK(g_txn == 0);
    send_blk(2, 0); CHECK(NR == 1 && rd16(R[0].p + 1) == 1);                /* 缺块立即回 NEXT=1 */
    send_blk(0, 0); CHECK(g_txn == 0);                                       /* 重复块静默忽略 */
    for (int i = 1; i <= 39; i++) send_blk((uint16_t)i, i == 39);
    CHECK(NR == 1 && rd16(R[0].p + 1) == 40);

    INIT(); SEQ = 0; authenticate();                       /* 中断后重启：无续传，整包重来 */
    X(T_CMD, 1, G_OTA, OTA_QUERY, 0, 0); CHECK(R[0].p[1] == OTA_IDLE);
    ota_start(0, &recv);
    for (int i = 0; i < 79; i++) send_blk((uint16_t)i, i == 78);
    CHECK(NR == 1 && rd16(R[0].p + 1) == 79);
    X(T_CMD, 1, G_OTA, OTA_END, 0, 0); CHECK(ST() == ST_OK);
    g_txn = 0; clp_poll(&C); parse(); CHECK(NR == 1 && R[0].type == T_EVT && R[0].grp == G_OTA);
    X(T_CMD, 1, G_OTA, OTA_QUERY, 0, 0); CHECK(R[0].p[1] == OTA_VERIFIED);
    CHECK(g_iap == 0);
    uint8_t act = 1; X(T_CMD, 1, G_OTA, OTA_ACTIVATE, &act, 1); CHECK(ST() == ST_OK && (R[0].p[0] & FL_DEFERRED));
    g_ms += 100; clp_poll(&C); CHECK(g_reset_mode == 0);

    CHECK(g_iap == 1);                                                       /* 已置 IAP 标志 */
    CHECK(memcmp(g_flash + CLP_STAGE_BASE, IMG, sizeof IMG) == 0);           /* 固件完整落在 ImageB */
    { int tail_ok = 1; for (uint32_t i = sizeof IMG; i < CLP_STAGE_SIZE; i++) if (g_flash[CLP_STAGE_BASE + i] != 0xFF && i >= 12288) { tail_ok = 0; break; }
      CHECK(tail_ok); CHECK(g_flash[CLP_STAGE_BASE + CLP_STAGE_SIZE - 1] == 0xFF); }   /* 尾部页已擦成 0xFF */
    { uint8_t rb = 2 << 5; X(T_CMD, 1, G_SYS, SYS_REBOOT, &rb, 1); CHECK(ST() == ST_UNSUPPORTED); }
    X(T_CMD, 1, G_SYS, SYS_ENTER_BL, 0, 0); CHECK(ST() == ST_UNSUPPORTED);

    /* ---- CFG：设置 / 读取 / 保存 / 重启后保持 ---- */
    INIT(); SEQ = 0;
    { uint8_t s[3]; wr16(s, PID(0, 1)); s[2] = 6; X(T_CMD, 1, G_CFG, CFG_SET, s, 3); CHECK(ST() == ST_OK);
      uint8_t g[2]; wr16(g, PID(0, 1)); X(T_CMD, 1, G_CFG, CFG_GET, g, 2); CHECK(ST() == ST_OK && R[0].p[3] == 6);
      uint8_t bad[3]; wr16(bad, PID(0, 0x77)); bad[2] = 1; X(T_CMD, 1, G_CFG, CFG_SET, bad, 3); CHECK(ST() == ST_BAD_PARAM);
      X(T_CMD, 1, G_CFG, CFG_SAVE, 0, 0); CHECK(ST() == ST_OK);
      INIT(); SEQ = 0; X(T_CMD, 1, G_CFG, CFG_GET, g, 2); CHECK(R[0].p[3] == 6); }


    /* ================= BUZZER ================= */
    INIT(); SEQ = 0;
#define U(cmd, p, n) X(T_CMD, 1, G_USER, (cmd), (p), (n))
#define PSET8(id, v) do { uint8_t s_[3]; wr16(s_, PID(0, (id))); s_[2] = (v); X(T_CMD, 1, G_CFG, CFG_SET, s_, 3); CHECK(ST() == ST_OK); } while (0)
    { uint8_t buf[BUZ_REC_MAX + 8], src;
      /* 内置音效自检：每条都是合法记录，ID 与下标一致 */
      for (uint8_t id = 1; id <= 15; id++) { int n = buz_get(id, buf, &src); CHECK(n >= 4 && buf[0] == id && src == BUZ_SRC_BUILTIN && buz_check_record(buf, (uint16_t)n) == 0); }

      X(T_CMD, 1, G_SYS, SYS_PING, 0, 0); CHECK(R[0].p[1] == 0x11 && (rd16(R[0].p + 3) & 0x100));   /* 版本 1.1 + CAPS bit8 */
      U(USER_BUZ_LIST, 0, 0); CHECK(ST() == ST_OK && rd32(R[0].p + 1) == 0xFFFEu && rd32(R[0].p + 5) == 0);
      { uint8_t id = BUZ_SND_KEY; U(USER_BUZ_GET, &id, 1);
        static const uint8_t exp[] = { 2, 0x01, 60, 1, 0x8C, 0x0A, 3 };
        CHECK(ST() == ST_OK && R[0].p[1] == 0 && R[0].len == 1 + 1 + sizeof exp && memcmp(R[0].p + 2, exp, sizeof exp) == 0); }

      /* 播放：占空比 = 上限50% × 音效音量60% × 主音量60% = 18.0% */
      { uint8_t a[1] = { BUZ_SND_KEY }; U(USER_BUZ_PLAY, a, 1); CHECK(ST() == ST_OK && R[0].p[1] == BUZ_PLAY_STARTED);
        CHECK(g_hz == 2700 && g_duty == 180);
        U(USER_BUZ_STATUS, 0, 0); CHECK(R[0].p[1] == BUZ_ST_PLAYING && R[0].p[2] == BUZ_SND_KEY && R[0].p[3] == 1);
        g_ms += 31; g_txn = 0; clp_buz_poll(&C); CHECK(g_hz == 0 && g_txn == 0);                    /* 播完静音；事件默认关 */
        U(USER_BUZ_STATUS, 0, 0); CHECK(R[0].p[1] == BUZ_ST_IDLE); }

      /* 结束事件 */
      PSET8(0x0114, 1);
      { uint8_t a[1] = { BUZ_SND_KEY }; U(USER_BUZ_PLAY, a, 1); g_ms += 31; g_txn = 0; clp_buz_poll(&C); parse();
        CHECK(NR == 1 && R[0].type == T_EVT && R[0].grp == G_USER && R[0].cmd == EVT_USER_BUZ_DONE && R[0].p[0] == BUZ_SND_KEY && R[0].p[1] == BUZ_DONE_FINISHED); }

      /* 优先级：ALARM(3) 无限循环；KEY(0)/WARN(2) 被忽略；同级 ALARM 可抢占；STOP */
      { uint8_t al[1] = { BUZ_SND_ALARM }, ky[1] = { BUZ_SND_KEY }, wn[1] = { BUZ_SND_WARN };
        U(USER_BUZ_PLAY, al, 1); CHECK(R[0].p[1] == BUZ_PLAY_STARTED && g_hz == 2700 && g_duty == 300);  /* 50*10*100*60/10000 */
        U(USER_BUZ_PLAY, ky, 1); CHECK(R[0].p[1] == BUZ_PLAY_IGNORED);
        U(USER_BUZ_PLAY, wn, 1); CHECK(R[0].p[1] == BUZ_PLAY_IGNORED);
        g_ms += 1400; clp_buz_poll(&C); U(USER_BUZ_STATUS, 0, 0); CHECK(R[0].p[1] == BUZ_ST_PLAYING && R[0].p[3] == 15);   /* 绕回继续 */
        U(USER_BUZ_PLAY, al, 1); CHECK(R[0].p[1] == BUZ_PLAY_STARTED);
        { uint8_t other = BUZ_SND_KEY; U(USER_BUZ_STOP, &other, 1); U(USER_BUZ_STATUS, 0, 0); CHECK(R[0].p[1] == BUZ_ST_PLAYING); }   /* ID 不符不停 */
        g_txn = 0; U(USER_BUZ_STOP, 0, 0); CHECK(ST() == ST_OK); U(USER_BUZ_STATUS, 0, 0); CHECK(R[0].p[1] == BUZ_ST_IDLE && g_hz == 0); }

      /* 静音 / 使能掩码：PLAY 跳过，TONE 不受影响 */
      PSET8(0x0111, 1);
      { uint8_t ky[1] = { BUZ_SND_KEY }; U(USER_BUZ_PLAY, ky, 1); CHECK(R[0].p[1] == BUZ_PLAY_SKIPPED);
        uint8_t tn[5]; wr16(tn, 2000); wr16(tn + 2, 100); tn[4] = 50; U(USER_BUZ_TONE, tn, 5); CHECK(ST() == ST_OK && g_hz == 2000 && g_duty == 250);
        U(USER_BUZ_STATUS, 0, 0); CHECK(R[0].p[1] == BUZ_ST_PREVIEW && R[0].p[2] == 0);
        g_ms += 101; clp_buz_poll(&C); CHECK(g_hz == 0); }
      PSET8(0x0111, 0);
      { uint8_t m[6]; wr16(m, PID(2, 0x0113)); wr32(m + 2, 0xFFFFFFFBu); X(T_CMD, 1, G_CFG, CFG_SET, m, 6); CHECK(ST() == ST_OK);
        uint8_t ky[1] = { BUZ_SND_KEY }; U(USER_BUZ_PLAY, ky, 1); CHECK(R[0].p[1] == BUZ_PLAY_SKIPPED);
        wr32(m + 2, 0xFFFFFFFFu); X(T_CMD, 1, G_CFG, CFG_SET, m, 6); }

      /* 参数校验 */
      { uint8_t z[1] = { 0 }, hi[1] = { 32 }, undef[1] = { 20 }; U(USER_BUZ_PLAY, z, 1); CHECK(ST() == ST_BAD_PARAM);
        U(USER_BUZ_PLAY, hi, 1); CHECK(ST() == ST_BAD_PARAM); U(USER_BUZ_PLAY, undef, 1); CHECK(ST() == ST_BAD_PARAM);
        U(USER_BUZ_PLAY, 0, 0); CHECK(ST() == ST_LEN_ERR);
        uint8_t tn[5]; wr16(tn, 10); wr16(tn + 2, 100); tn[4] = 50; U(USER_BUZ_TONE, tn, 5); CHECK(ST() == ST_BAD_PARAM); }

      /* SET / GET / LIST / PLAY(循环2次) / 掉电重启后仍在 */
      { uint8_t rc[4 + 9] = { 16, 0x42, 100, 3, 0xE8, 0x03, 10, 0xDC, 0x05, 10, 0x00, 0x00, 5 };   /* 1000Hz/100ms 1500Hz/100ms 休止/50ms */
        U(USER_BUZ_SET, rc, sizeof rc); CHECK(ST() == ST_OK);
        U(USER_BUZ_LIST, 0, 0); CHECK(rd32(R[0].p + 1) == 0x0001FFFEu && rd32(R[0].p + 5) == 0x00010000u);
        uint8_t id = 16; U(USER_BUZ_GET, &id, 1); CHECK(ST() == ST_OK && R[0].p[1] == 1 && R[0].len == 2 + sizeof rc && memcmp(R[0].p + 2, rc, sizeof rc) == 0);
        INIT(); SEQ = 0; PSET8(0x0114, 0);                                                      /* 重启：DataFlash 里的覆盖还在 */
        U(USER_BUZ_LIST, 0, 0); CHECK(rd32(R[0].p + 5) == 0x00010000u);
        U(USER_BUZ_PLAY, &id, 1); CHECK(R[0].p[1] == BUZ_PLAY_STARTED && g_hz == 1000 && g_duty == 300);
        g_ms += 100; clp_buz_poll(&C); CHECK(g_hz == 1500);
        g_ms += 100; clp_buz_poll(&C); CHECK(g_hz == 0);
        g_ms += 50;  clp_buz_poll(&C); CHECK(g_hz == 1000); U(USER_BUZ_STATUS, 0, 0); CHECK(R[0].p[3] == 1);   /* 第二轮 */
        g_ms += 250; clp_buz_poll(&C); CHECK(g_hz == 0); U(USER_BUZ_STATUS, 0, 0); CHECK(R[0].p[1] == BUZ_ST_IDLE);
        /* 覆盖内置音效，再删除恢复默认 */
        uint8_t k2[4 + 3] = { 2, 0x01, 60, 1, 0xD0, 0x07, 9 }; uint8_t two = 2;
        U(USER_BUZ_SET, k2, sizeof k2); CHECK(ST() == ST_OK);
        U(USER_BUZ_GET, &two, 1); CHECK(R[0].p[1] == 1 && R[0].p[6] == 0xD0);
        U(USER_BUZ_PLAY, &two, 1); CHECK(g_hz == 2000); U(USER_BUZ_STOP, 0, 0);
        U(USER_BUZ_DEL, &two, 1); CHECK(ST() == ST_OK);
        U(USER_BUZ_GET, &two, 1); CHECK(R[0].p[1] == 0 && R[0].p[6] == 0x8C); }

      /* SET 校验 */
      { uint8_t badf[7] = { 17, 1, 50, 1, 10, 0, 5 };            U(USER_BUZ_SET, badf, 7);  CHECK(ST() == ST_BAD_PARAM);   /* 10Hz 越界 */
        uint8_t shortr[10] = { 17, 1, 50, 3, 0xE8, 3, 5, 0xE8, 3, 5 }; U(USER_BUZ_SET, shortr, 10); CHECK(ST() == ST_LEN_ERR);
        uint8_t big[4 + 3 * 41]; memset(big, 0, sizeof big); big[0] = 17; big[1] = 1; big[2] = 50; big[3] = 41;
        U(USER_BUZ_SET, big, sizeof big); CHECK(ST() == ST_BAD_PARAM);                                                  /* 41 个音符 */
        uint8_t zid[7] = { 0, 1, 50, 1, 0xE8, 3, 5 };               U(USER_BUZ_SET, zid, 7);   CHECK(ST() == ST_BAD_PARAM);
        uint8_t zdur[7] = { 17, 1, 50, 1, 0xE8, 3, 0 };             U(USER_BUZ_SET, zdur, 7);  CHECK(ST() == ST_BAD_PARAM); }

      /* 覆盖槽：8 个满 → NO_MEM；覆盖已有 ID 不占新槽；删一个后又能写；DEL 0xFF 全清 */
      { uint8_t all = 0xFF; U(USER_BUZ_DEL, &all, 1); CHECK(ST() == ST_OK);
        U(USER_BUZ_LIST, 0, 0); CHECK(rd32(R[0].p + 5) == 0);
        for (uint8_t id = 16; id < 24; id++) { uint8_t r_[7] = { id, 1, 50, 1, 0xE8, 3, 5 }; U(USER_BUZ_SET, r_, 7); CHECK(ST() == ST_OK); }
        { uint8_t r_[7] = { 24, 1, 50, 1, 0xE8, 3, 5 }; U(USER_BUZ_SET, r_, 7); CHECK(ST() == ST_NO_MEM); }
        { uint8_t r_[7] = { 16, 1, 50, 1, 0xB8, 11, 5 }; U(USER_BUZ_SET, r_, 7); CHECK(ST() == ST_OK); }
        { uint8_t d = 20; U(USER_BUZ_DEL, &d, 1); CHECK(ST() == ST_OK); }
        { uint8_t r_[7] = { 24, 1, 50, 1, 0xE8, 3, 5 }; U(USER_BUZ_SET, r_, 7); CHECK(ST() == ST_OK); }
        U(USER_BUZ_LIST, 0, 0); CHECK(rd32(R[0].p + 5) == ((0xFFu << 16) & ~(1u << 20)) + (1u << 24));
        U(USER_BUZ_DEL, &all, 1); U(USER_BUZ_LIST, 0, 0); CHECK(rd32(R[0].p + 5) == 0); }

      /* PREVIEW：临时播放，不落盘 */
      { uint8_t pv[4 + 6] = { 17, 0x01, 100, 2, 0xE8, 3, 5, 0xDC, 5, 5 };
        U(USER_BUZ_PREVIEW, pv, sizeof pv); CHECK(ST() == ST_OK && g_hz == 1000);
        U(USER_BUZ_STATUS, 0, 0); CHECK(R[0].p[1] == BUZ_ST_PREVIEW && R[0].p[2] == 17);
        U(USER_BUZ_LIST, 0, 0); CHECK(rd32(R[0].p + 5) == 0);
        U(USER_BUZ_STOP, 0, 0); }

      /* 参数持久化：音量 → SAVE → 重启 */
      PSET8(0x0110, 80); X(T_CMD, 1, G_CFG, CFG_SAVE, 0, 0); CHECK(ST() == ST_OK);
      INIT(); SEQ = 0; { uint8_t g[2]; wr16(g, PID(0, 0x0110)); X(T_CMD, 1, G_CFG, CFG_GET, g, 2); CHECK(R[0].p[3] == 80); }
    }

    printf(g_fail ? "FAILED: %d\n" : "ALL TESTS PASSED\n", g_fail);
    return g_fail != 0;
}
