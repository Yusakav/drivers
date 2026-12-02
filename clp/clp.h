/* CLP v1.0 —— Compact Link Protocol 公共头文件 */
#ifndef CLP_H
#define CLP_H

#include <stdint.h>
#include <stddef.h>
#include "clp_conf.h"

enum { CLP_TR_UART = 0, CLP_TR_USB = 1, CLP_TR_BLE = 2, CLP_TR_MESH = 3 };

#define CLP_SOF  0xA5
#define CLP_VER  0x10                 /* MAJOR[7:4] MINOR[3:0] */
#define CLP_UNUSED(x) ((void)(x))

#if CLP_MAX_PAYLOAD > 255
#error "CLP_MAX_PAYLOAD must fit in 1 byte"
#endif

/* ---- HDR0 / HDR1：用移位掩码而不是 C 位域，避免编译器布局差异 ---- */
#define H0_TYPE(h)   (((h) >> 6) & 3)
#define H0_ACK(h)    (((h) >> 5) & 1)
#define H0_FRAG(h)   (((h) >> 4) & 1)
#define H0_SEQ(h)    ((h) & 0x0F)
#define H0_MAKE(t,a,f,s) ((uint8_t)((((t)&3)<<6)|(((a)&1)<<5)|(((f)&1)<<4)|((s)&0xF)))
#define H1_GRP(h)    (((h) >> 5) & 7)
#define H1_CMD(h)    ((h) & 0x1F)
#define H1_MAKE(g,c) ((uint8_t)((((g)&7)<<5)|((c)&0x1F)))

#define FW_VER(ma,mi,pa)  ((uint16_t)((((ma)&15)<<12)|(((mi)&63)<<6)|((pa)&63)))
#define HW_VER(ma,mi,rv)  ((uint16_t)((((ma)&15)<<12)|(((mi)&15)<<8)|((rv)&255)))
#define PID(type,id)      ((uint16_t)(((type)<<14)|((id)&0x3FFF)))   /* 参数ID：TYPE[15:14] ID[13:0] */

enum { T_CMD, T_RSP, T_EVT, T_DATA };
enum { G_SYS, G_INFO, G_OTA, G_CFG, G_USER, G_DBG, G_RSV, G_VND };

enum { ST_OK, ST_UNSUPPORTED, ST_BAD_PARAM, ST_BUSY, ST_CRC_ERR, ST_STATE_ERR,
       ST_FLASH_ERR, ST_AUTH_ERR, ST_TIMEOUT, ST_LEN_ERR, ST_NO_MEM,
       ST_VER_ERR, ST_SIZE_ERR };

#define FL_DEFERRED  0x10u
#define FL_AUTHED    0x20u
#define FL_OTA_BUSY  0x40u
#define ST_BYTE(st, fl)  ((uint8_t)(((fl) & 0xF0) | ((st) & 0x0F)))

/* ---- 命令号 ---- */
enum { SYS_PING, SYS_REBOOT, SYS_RESET, SYS_ENTER_BL, SYS_SLEEP,
       SYS_TIME_SYNC, SYS_LINK_CFG, SYS_AUTH_REQ, SYS_AUTH_RESP };
enum { INFO_GET, INFO_STATS, INFO_CLR_STATS };
enum { OTA_START, OTA_DATA, OTA_END, OTA_QUERY, OTA_ABORT, OTA_ACTIVATE };
enum { CFG_GET, CFG_SET, CFG_SAVE, CFG_DEFAULT };
enum { USER_GPIO_SET, USER_GPIO_GET, USER_ADC_READ, USER_PWM_SET,
       USER_BUZ_PLAY = 8, USER_BUZ_STOP, USER_BUZ_TONE, USER_BUZ_STATUS,
       USER_BUZ_LIST, USER_BUZ_GET, USER_BUZ_SET, USER_BUZ_DEL,
       USER_BUZ_PREVIEW, USER_RAW = 31 };
enum { DBG_ECHO, DBG_READ_MEM, DBG_WRITE_MEM, DBG_LOG_CTRL, DBG_FAULT_DUMP, DBG_SELFTEST };

/* ---- 事件号（GRP/CMD 即事件 ID）---- */
enum { EVT_SYS_BOOT = 0, EVT_SYS_ALERT = 1, EVT_SYS_WAKE = 2 };
enum { EVT_OTA_PROGRESS = 0, EVT_OTA_DONE = 1 };
enum { EVT_USER_GPIO = 0, EVT_USER_RAW = 1, EVT_USER_BUZ_DONE = 17 };
enum { EVT_DBG_LOG = 0, EVT_DBG_FAULT = 1 };

/* GET_INFO 字段掩码 */
enum { IB_UID = 1<<0, IB_HW_VER = 1<<1, IB_FW_VER = 1<<2, IB_BUILD = 1<<3, IB_UPTIME = 1<<4,
       IB_RST = 1<<5, IB_FLAGS = 1<<6, IB_OTA = 1<<7, IB_MEM = 1<<8, IB_VBAT = 1<<9,
       IB_LINK = 1<<10, IB_CHIP = 1<<11 };
/* STATE_FLAGS */
enum { SF_IN_BL = 1<<0, SF_OTA_BUSY = 1<<1, SF_LOW_BAT = 1<<2, SF_FLASH_ERR = 1<<3,
       SF_CFG_DIRTY = 1<<4, SF_TIME_VALID = 1<<5, SF_STAGE_VALID = 1<<6, SF_AUTHED = 1<<7,
       SF_BLE_CONN = 1<<8, SF_USB_CONN = 1<<9, SF_SLEEP_PEND = 1<<10 };

enum { OTA_IDLE, OTA_RECEIVING, OTA_RECEIVED, OTA_VERIFIED, OTA_ACTIVATING, OTA_ERROR };
enum { PEND_NONE, PEND_REBOOT, PEND_SLEEP, PEND_LINK };

/* ---- 结构 ---- */
typedef struct clp_ctx clp_ctx_t;

typedef struct { uint8_t type, ack, seq, grp, cmd; uint16_t len; const uint8_t *p; } clp_req_t;

/* st 与 d 在内存中相邻：&st 起 1+len 字节即应答 Payload */
typedef struct { uint8_t st; uint8_t d[CLP_RSP_MAX]; uint16_t len; uint8_t flags, force; } clp_rsp_t;

typedef int (*clp_handler_t)(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
typedef struct { clp_handler_t fn; uint8_t flags; } clp_cmd_t;
#define CMDF_AUTH 0x01u

typedef struct {
    uint8_t  st, blk_code, window;
    uint16_t next, total, ver;
    uint32_t size, crc;
    int32_t  erased_pg;
} clp_ota_t;

typedef struct {
    uint8_t  log_level, baud_code, ble_tx;
    uint16_t adv_int, auto_sleep, wdt_ms;
    uint8_t  dev_name[17];                 /* [0]=长度 */
} clp_cfg_t;

typedef struct {
    uint16_t pid;          /* TYPE[15:14] | ID[13:0] */
    uint8_t  maxlen;       /* BLOB 最大长度 */
    uint16_t off;          /* 内置参数：在 clp_cfg_t 内偏移 */
    void    *ptr;          /* 用户参数：直接指向变量（BLOB 为 [len][data...]） */
    uint32_t def;          /* 标量默认值 */
    const char *defstr;    /* BLOB 默认字符串 */
} clp_param_def_t;

typedef void (*clp_tx_fn_t)(uint8_t link, const uint8_t *p, uint16_t n, void *user);

/* 每条链路独立状态：接收字节流、分片上限、发送序号、认证与 LINK_CFG 试用期。
 * 共享资源（CFG/OTA/统计/延迟动作）仍保存在 clp_ctx_t 中。 */
typedef struct {
    uint8_t  used;
    uint8_t  transport;
    uint16_t max_payload;
    /* rx */
    uint8_t  rx_st, rx_idx;
    uint16_t rx_crc;
    uint32_t rx_last;
    uint8_t  f[3 + CLP_MAX_PAYLOAD];
    /* tx seq */
    uint8_t  tx_seq;
    /* 认证 */
    uint8_t  authed, nonce_ok, auth_fail;
    uint8_t  nonce[8];
    uint32_t auth_ctr, auth_last, auth_lock_until;
    /* LINK_CFG 试用期 */
    uint8_t  baud_probation;
    uint32_t baud_prev, baud_deadline;
    uint16_t payload_prev;
#if CLP_F_RX_FRAG
    uint8_t  ra_on, ra_next, ra_h1;
    uint16_t ra_len;
    uint8_t  ra_buf[CLP_REASM_MAX];
#endif
} clp_link_t;

#define CLP_LNK(c)    (&(c)->lnk[(c)->cur_link])
#define CLP_MP(c)     (CLP_LNK(c)->max_payload)
#define CLP_TR(c)     (CLP_LNK(c)->transport)
#define CLP_AUTHED(c) (CLP_LNK(c)->authed)

struct clp_ctx {
    /* 当前活动链路。c->transport / c->max_payload / c->rx_* / c->authed 等
     * 是当前链路状态的镜像，切换时由 clp_select_link() 保存并恢复。 */
    uint8_t  cur_link, transport, time_valid;
    uint16_t max_payload;
    uint16_t ext_flags;            /* 应用置位：LOW_BAT/BLE_CONN/USB_CONN 及 bit11~15 用户位 */
    uint32_t baud, boot_ms;
    /* rx */
    uint8_t  rx_st, rx_idx; uint16_t rx_crc; uint32_t rx_last;
    uint8_t *f;
    /* tx */
    uint8_t  tx_seq; uint8_t tx_buf[6 + CLP_MAX_PAYLOAD];
    /* rsp / 去重缓存 */
    clp_rsp_t rsp, dd_rsp; uint8_t dd_valid, dd_seq, dd_h1, dd_link;
    /* 请求分片重组 */
#if CLP_F_RX_FRAG
    uint8_t  ra_on, ra_next, ra_h1; uint16_t ra_len; uint8_t *ra_buf;
#endif
    /* 认证 */
    uint8_t  authed, nonce_ok, auth_fail; uint8_t nonce[8]; uint32_t auth_ctr;
    uint32_t auth_last, auth_lock_until;
    /* 延迟动作 */
    uint8_t  pend, pend_arg[3], pend_link; uint32_t pend_due;
    /* LINK_CFG 试用期 */
    uint8_t  baud_probation; uint32_t baud_prev, baud_deadline; uint16_t payload_prev;
    /* 统计 */
    uint32_t st_rx, st_tx; uint16_t st_crc, st_to, st_ovr;
    /* 模块状态 */
    clp_ota_t ota;
    clp_cfg_t cfg; uint8_t cfg_dirty; uint8_t flash_err;
    const clp_param_def_t *user_params; uint8_t n_user_params;
    uint8_t  log_en, log_level;
    uint8_t  ota_done_evt, ota_owner, ota_evt_link;
    /* 发送回调：按链路分发，为空时回退到 clp_hal_tx() */
    clp_tx_fn_t tx_fn; void *tx_user;
    clp_link_t lnk[CLP_LINK_MAX];
};

/* ---- 小端读写 ---- */
static inline uint16_t rd16(const uint8_t *p){ return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t rd32(const uint8_t *p){ return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24); }
static inline void wr16(uint8_t *p, uint16_t v){ p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void wr32(uint8_t *p, uint32_t v){ p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }

/* ---- 对外 API ---- */
void     clp_init(clp_ctx_t *c, uint8_t transport);        /* 初始化共享状态与链路 0 */
void     clp_select_link(clp_ctx_t *c, uint8_t link);      /* 切换当前处理链路 */
int      clp_link_config(clp_ctx_t *c, uint8_t link, uint8_t transport, uint16_t max_payload);
void     clp_set_tx(clp_ctx_t *c, clp_tx_fn_t fn, void *user); /* 注册按链路的发送回调 */
int      clp_rx_byte(clp_ctx_t *c, uint8_t b);                  /* 字节流；返回 1=收到有效帧 */
void     clp_rx_buf(clp_ctx_t *c, const uint8_t *p, uint16_t n); /* 字节流，可跨多次调用 */
void     clp_rx_buf_link(clp_ctx_t *c, uint8_t link, const uint8_t *p, uint16_t n);
void     clp_poll(clp_ctx_t *c);                                 /* 主循环周期调用，轮询所有链路 */
void     clp_set_max_payload(clp_ctx_t *c, uint16_t n);          /* 设置当前链路分片长度 */
void     clp_send_event(clp_ctx_t *c, uint8_t grp, uint8_t cmd, const uint8_t *p, uint16_t n);
void     clp_send_event_link(clp_ctx_t *c, uint8_t link, uint8_t grp, uint8_t cmd, const uint8_t *p, uint16_t n);
void     clp_evt_boot(clp_ctx_t *c);
void     clp_evt_alert(clp_ctx_t *c, uint8_t bits, uint16_t value);
void     clp_evt_gpio(clp_ctx_t *c, uint8_t pin, uint8_t level);
#if CLP_F_DBG
void     clp_log(clp_ctx_t *c, uint8_t level, uint8_t module, const char *s);
#else
static inline void clp_log(clp_ctx_t *c, uint8_t l, uint8_t m, const char *s) { (void)c;(void)l;(void)m;(void)s; }
#endif
#if CLP_F_CFG
void     clp_param_register_user(clp_ctx_t *c, const clp_param_def_t *tbl, uint8_t n);
#endif

uint16_t clp_crc16(const uint8_t *p, uint32_t n, uint16_t crc);
uint32_t clp_crc32(const uint8_t *p, uint32_t n, uint32_t crc);
void     clp_sha256(const uint8_t *m, uint32_t n, uint8_t out[32]);
void     clp_hmac_sha256(const uint8_t *key, uint32_t kl, const uint8_t *m, uint32_t n, uint8_t out[32]);

/* ---- 模块内部接口 ---- */
void clp_defer(clp_ctx_t *c, uint8_t kind, uint32_t delay_ms, uint8_t a0, uint8_t a1, uint8_t a2);
void clp_ota_init(clp_ctx_t *c);
#if CLP_F_CFG
void clp_param_init(clp_ctx_t *c);
void clp_param_reset(clp_ctx_t *c);
#else
static inline void clp_param_init(clp_ctx_t *c)  { (void)c; }
static inline void clp_param_reset(clp_ctx_t *c) { (void)c; }
#endif
extern const uint32_t clp_baud_tbl[10];

#endif
