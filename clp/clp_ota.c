/* OTA 组：固件收进 ImageB（暂存区），惰性按页擦除 + 窗口确认 + 整包 CRC32；无断点续传。
 * ACTIVATE 时置 IAP 标志并复位，由现有 JumpIAP/IAP 完成 B→A 拷贝。 */
#include <string.h>
#include "clp.h"
#include "clp_hal.h"

static const uint8_t k_blk[4] = { 32, 64, 128, 224 };

void clp_ota_init(clp_ctx_t *c)
{
    memset(&c->ota, 0, sizeof c->ota);
    c->ota.erased_pg = -1;
    c->ota_owner = 0xFF;                   /* OTA 状态共享，同一时刻只允许一条链路操作 */
}

/* START: FLAGS(1) FW_VER(2) SIZE(4) CRC32(4) WINDOW(1) RSV(1)
 * FLAGS: [7:6]BLK_CODE [5:4]TARGET(仅0=App) [3]ENCRYPT [2]COMPRESS [1]FORCE [0]保留
 * 应答: STATUS BLK_CODE_GRANTED WINDOW_GRANTED */
static int h_start(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    clp_ota_t *o = &c->ota;
    if (!CLP_F_OTA) return ST_UNSUPPORTED;
    if (q->len != 13) return ST_LEN_ERR;

    uint8_t  fl = q->p[0], req_code = fl >> 6, target = (fl >> 4) & 3, force = (fl >> 1) & 1;
    uint16_t ver = rd16(q->p + 1);
    uint32_t size = rd32(q->p + 3), crc = rd32(q->p + 7);
    uint8_t  win = q->p[11];

    if ((o->st == OTA_RECEIVING || o->st == OTA_RECEIVED) &&
        c->ota_owner != c->cur_link) return ST_BUSY;
    if (o->st == OTA_ACTIVATING) return ST_STATE_ERR;
    if (target == 3) return ST_BAD_PARAM;
    if (target != 0 || (fl & 0x0C)) return ST_UNSUPPORTED;      /* 仅 App；暂不支持加密/压缩 */
    if (size == 0 || size > CLP_STAGE_SIZE) return ST_SIZE_ERR;
    if (!force && ver < CLP_FW_VER) return ST_VER_ERR;

    int code = req_code;                                        /* 在链路 max_payload 内取不超过请求的最大块 */
    while (code >= 0 && (uint16_t)(k_blk[code] + 2) > c->max_payload) code--;
    if (code < 0) return ST_BAD_PARAM;

    o->st = OTA_RECEIVING; o->blk_code = (uint8_t)code;
    o->window = win ? (win > 32 ? 32 : win) : 1;
    o->next = 0; o->ver = ver; o->size = size; o->crc = crc; o->erased_pg = -1;
    o->total = (uint16_t)((size + k_blk[code] - 1) / k_blk[code]);
    c->ota_owner = c->cur_link;                   /* 后续 DATA/END/ACTIVATE 只接受本链路 */

    r->d[0] = (uint8_t)code; r->d[1] = o->window; r->len = 2;
    return ST_OK;
}

/* DATA: BLK_IDX(2) DATA(n)。偏移 = idx*块大小，无需传地址。应答: STATUS NEXT_IDX(2) */
static int h_data(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    clp_ota_t *o = &c->ota;
    if (o->st != OTA_RECEIVING) return ST_STATE_ERR;
    if (c->ota_owner != c->cur_link) return ST_BUSY;
    if (q->len < 3) return ST_LEN_ERR;

    uint16_t idx = rd16(q->p), n = (uint16_t)(q->len - 2);
    const uint8_t *d = q->p + 2;
    uint32_t blk = k_blk[o->blk_code];

    if (idx == o->next) {
        uint32_t off = (uint32_t)idx * blk;
        uint32_t want = o->size - off; if (want > blk) want = blk;
        if (n != ((want + 3) & ~3u)) return ST_LEN_ERR;       /* 最后一块补齐到 4 字节倍数 */
        if (off + n > CLP_STAGE_SIZE) return ST_SIZE_ERR;

        int32_t pg_end = (int32_t)((off + n - 1) / CLP_FLASH_PAGE);   /* 惰性擦除：写入前擦新页 */
        while (o->erased_pg < pg_end) {
            o->erased_pg++;
            if (clp_hal_flash_erase(CLP_STAGE_BASE + (uint32_t)o->erased_pg * CLP_FLASH_PAGE, CLP_FLASH_PAGE))
                { c->flash_err = 1; return ST_FLASH_ERR; }
        }
        if (clp_hal_flash_write(CLP_STAGE_BASE + off, d, n)) { c->flash_err = 1; return ST_FLASH_ERR; }
        o->next++;
        if (o->next == o->total) o->st = OTA_RECEIVED;
    } else if (idx > o->next) {
        r->force = 1;                                         /* 缺块：立即回 NEXT_IDX，主机据此回退 */
    }                                                         /* idx < next：重复块，忽略 */
    wr16(r->d, o->next); r->len = 2;
    return ST_OK;
}

static int stage_crc(uint32_t size, uint32_t *out)
{
    uint8_t buf[128];
    uint32_t crc = 0, off = 0;
    while (off < size) {
        uint32_t n = size - off; if (n > sizeof buf) n = sizeof buf;
        if (clp_hal_flash_read(CLP_STAGE_BASE + off, buf, n)) return -1;
        crc = clp_crc32(buf, n, crc); off += n;
        clp_hal_wdt_feed();
    }
    *out = crc;
    return 0;
}

/* END: 校验整包 CRC32；通过后把 ImageB 尾部擦成 0xFF（与原 ota_begin 整区擦除的结果一致）。应答 STATUS CRC32_CALC(4) */
static int h_end(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(q);
    clp_ota_t *o = &c->ota;
    if (!CLP_F_OTA) return ST_UNSUPPORTED;
    if (o->st != OTA_RECEIVED) return ST_STATE_ERR;
    if (c->ota_owner != c->cur_link) return ST_BUSY;

    uint32_t calc;
    if (stage_crc(o->size, &calc)) { c->flash_err = 1; return ST_FLASH_ERR; }
    wr32(r->d, calc); r->len = 4;
    if (calc != o->crc) { o->st = OTA_ERROR; return ST_CRC_ERR; }

    for (int32_t pg = o->erased_pg + 1; pg < (int32_t)(CLP_STAGE_SIZE / CLP_FLASH_PAGE); pg++) {
        if (clp_hal_flash_erase(CLP_STAGE_BASE + (uint32_t)pg * CLP_FLASH_PAGE, CLP_FLASH_PAGE))
            { c->flash_err = 1; return ST_FLASH_ERR; }
        clp_hal_wdt_feed();
    }
    o->erased_pg = (int32_t)(CLP_STAGE_SIZE / CLP_FLASH_PAGE) - 1;
    o->st = OTA_VERIFIED;
    c->ota_evt_link = c->cur_link;
    c->ota_done_evt = 1;                                      /* EVT_OTA_DONE 由 clp_poll 在应答之后发出 */
    return ST_OK;
}

static int h_query(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(q);
    r->d[0] = c->ota.st; wr16(r->d + 1, c->ota.next); wr16(r->d + 3, c->ota.total); r->len = 5;
    return ST_OK;
}

static int h_abort(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(q); CLP_UNUSED(r);
    if (c->ota.st == OTA_ACTIVATING) return ST_STATE_ERR;
    if (c->ota.st != OTA_IDLE && c->ota_owner != c->cur_link) return ST_BUSY;
    clp_ota_init(c);
    return ST_OK;
}

/* ACTIVATE: bit0=REBOOT_NOW。置 IAP 标志；REBOOT_NOW=0 时下次复位生效 */
static int h_activate(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    if (q->len != 1) return ST_LEN_ERR;
    if (c->ota.st != OTA_VERIFIED) return ST_STATE_ERR;
    if (c->ota_owner != c->cur_link) return ST_BUSY;
    if (clp_hal_iap_commit()) { c->flash_err = 1; return ST_FLASH_ERR; }
    c->ota.st = OTA_ACTIVATING;
    if (q->p[0] & 1) { clp_defer(c, PEND_REBOOT, 50, 0, 0, 0); r->flags |= FL_DEFERRED; }
    return ST_OK;
}

const clp_cmd_t clp_tbl_ota[32] = {
    [OTA_START]    = { h_start,    CMDF_AUTH },
    [OTA_DATA]     = { h_data,     0 },
    [OTA_END]      = { h_end,      0 },
    [OTA_QUERY]    = { h_query,    0 },
    [OTA_ABORT]    = { h_abort,    0 },
    [OTA_ACTIVATE] = { h_activate, CMDF_AUTH },
};
