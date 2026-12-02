/* SHA-256 / HMAC-SHA256 与 SYS.AUTH_REQ / AUTH_RESP */
#include <string.h>
#include "clp.h"
#include "clp_hal.h"

typedef struct { uint32_t h[8]; uint8_t b[64]; uint32_t nb; uint64_t total; } sha_t;

static const uint32_t K[64] = {
 0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
 0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
 0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
 0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
 0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
 0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
 0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
 0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };

#define ROR(x,n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(uint32_t h[8], const uint8_t *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, hh;
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4*i] << 24) | ((uint32_t)p[4*i+1] << 16) | ((uint32_t)p[4*i+2] << 8) | p[4*i+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i-15], 7) ^ ROR(w[i-15], 18) ^ (w[i-15] >> 3);
        uint32_t s1 = ROR(w[i-2], 17) ^ ROR(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a=h[0]; b=h[1]; c=h[2]; d=h[3]; e=h[4]; f=h[5]; g=h[6]; hh=h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ROR(e,6) ^ ROR(e,11) ^ ROR(e,25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = hh + S1 + ch + K[i] + w[i];
        uint32_t S0 = ROR(a,2) ^ ROR(a,13) ^ ROR(a,22);
        uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + mj;
        hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
}

static void sha_init(sha_t *s)
{
    static const uint32_t iv[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                   0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    memcpy(s->h, iv, sizeof iv); s->nb = 0; s->total = 0;
}

static void sha_upd(sha_t *s, const uint8_t *p, uint32_t n)
{
    s->total += n;
    while (n--) { s->b[s->nb++] = *p++; if (s->nb == 64) { sha_block(s->h, s->b); s->nb = 0; } }
}

static void sha_fin(sha_t *s, uint8_t out[32])
{
    uint64_t bits = s->total * 8;
    uint8_t pad = 0x80;
    sha_upd(s, &pad, 1);
    pad = 0;
    while (s->nb != 56) sha_upd(s, &pad, 1);
    for (int i = 7; i >= 0; i--) { uint8_t t = (uint8_t)(bits >> (8*i)); sha_upd(s, &t, 1); }
    for (int i = 0; i < 8; i++) {
        out[4*i] = (uint8_t)(s->h[i] >> 24); out[4*i+1] = (uint8_t)(s->h[i] >> 16);
        out[4*i+2] = (uint8_t)(s->h[i] >> 8); out[4*i+3] = (uint8_t)s->h[i];
    }
}

void clp_sha256(const uint8_t *m, uint32_t n, uint8_t out[32])
{
    sha_t s; sha_init(&s); sha_upd(&s, m, n); sha_fin(&s, out);
}

void clp_hmac_sha256(const uint8_t *key, uint32_t kl, const uint8_t *m, uint32_t n, uint8_t out[32])
{
    uint8_t k[64] = {0}, ipad[64], opad[64], inner[32];
    sha_t s;
    if (kl > 64) clp_sha256(key, kl, k); else memcpy(k, key, kl);
    for (int i = 0; i < 64; i++) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5C; }
    sha_init(&s); sha_upd(&s, ipad, 64); sha_upd(&s, m, n); sha_fin(&s, inner);
    sha_init(&s); sha_upd(&s, opad, 64); sha_upd(&s, inner, 32); sha_fin(&s, out);
}

/* ------------------------------------------------------------- 命令处理 */

/* 生成一次性 nonce：SHA-256( UID | CHIP_ID | 毫秒时钟 | 递增计数器 | HAL 熵16B ) 取前 8 字节。
 * 没有硬件 TRNG 时，不能只靠 rand()：重启后 nonce 序列若可预测，攻击者可录下一次合法响应再重放。
 * 所以把「每次上电都不同」的量（HAL 熵源、请求到达时刻）与芯片 UID、计数器混合后再做 SHA-256 扰动。 */
static void make_nonce(clp_ctx_t *c, uint8_t out[8])
{
    uint8_t in[8 + 2 + 4 + 4 + 16], h[32];
    clp_hal_get_uid(in);
    wr16(in + 8, clp_hal_chip_id());
    wr32(in + 10, clp_hal_ms());
    wr32(in + 14, ++c->auth_ctr);
    clp_hal_rand(in + 18, 16);                              /* 有 TRNG 就在 HAL 里接 TRNG */
    clp_sha256(in, sizeof in, h);
    memcpy(out, h, 8);
    memset(in, 0, sizeof in); memset(h, 0, sizeof h);
}

/* 锁定检查：连续失败 >=5 次后 5s 内 AUTH_REQ / AUTH_RESP 一律 BUSY */
static int locked(clp_ctx_t *c, uint32_t now)
{
    if (c->auth_fail < CLP_AUTH_MAX_FAIL) return 0;
    if ((int32_t)(now - c->auth_lock_until) < 0) return 1;
    c->auth_fail = 0;                                       /* 锁定期满，重新计数 */
    return 0;
}

int clp_h_auth_req(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(q);
    if (!CLP_F_AUTH) return ST_UNSUPPORTED;
    if (locked(c, clp_hal_ms())) return ST_BUSY;
    make_nonce(c, c->nonce);
    c->nonce_ok = 1;
    memcpy(r->d, c->nonce, 8); r->len = 8;
    return ST_OK;
}

int clp_h_auth_resp(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(r);
    uint8_t mac[32], diff = 0;
    if (!CLP_F_AUTH) return ST_UNSUPPORTED;
    uint32_t now = clp_hal_ms();
    if (locked(c, now)) return ST_BUSY;                     /* 先判锁定，再判其它 */
    if (q->len != 8) return ST_LEN_ERR;
    if (!c->nonce_ok) return ST_STATE_ERR;

    c->nonce_ok = 0;                                        /* 一次有效：无论成败立即作废 */
    clp_hmac_sha256(clp_hal_auth_key(), CLP_AUTH_KEY_LEN, c->nonce, 8, mac);
    memset(c->nonce, 0, sizeof c->nonce);                   /* 并擦除 */
    for (int i = 0; i < 8; i++) diff |= (uint8_t)(mac[i] ^ q->p[i]);   /* 恒定时间比较 */
    memset(mac, 0, sizeof mac);

    if (diff) {                                             /* 失败只计数，不撤销已有会话（防止被一个坏包打断 OTA） */
        if (++c->auth_fail >= CLP_AUTH_MAX_FAIL) c->auth_lock_until = now + CLP_AUTH_LOCK_MS;
        return ST_AUTH_ERR;
    }
    c->auth_fail = 0; c->authed = 1; c->auth_last = now;
    return ST_OK;
}
