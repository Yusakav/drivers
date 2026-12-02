/* 无源蜂鸣器：播放器 + 音效库（内置 ROM 默认 + DataFlash 用户覆盖）。
 * 固件任何地方都可以直接  buz_play(BUZ_SND_KEY);  与 CLP 协议解耦。
 *
 * 线路/存储统一的「音效记录」：
 *   [0] ID(1~31)  [1] FLAGS: [7:6]优先级0~3 [5:4]保留(0) [3:0]循环次数(1~14, 15=无限, 0按1)
 *   [2] VOL(0~100)  [3] NOTE_CNT(0~40)  [4..] 音符×N，每个 FREQ_HZ(2,小端,0=休止) DUR(1,单位10ms,1~255)
 */
#ifndef BUZZER_H
#define BUZZER_H
#include <stdint.h>
#include "clp_conf.h"

#if CLP_F_BUZZER

/* ---- 固定的音效 ID ---- */
enum {
    BUZ_SND_BOOT = 1, BUZ_SND_KEY, BUZ_SND_SWITCH_ON, BUZ_SND_SWITCH_OFF, BUZ_SND_OK, BUZ_SND_ERROR,
    BUZ_SND_WARN, BUZ_SND_ALARM, BUZ_SND_CONNECT, BUZ_SND_DISCONNECT, BUZ_SND_PROVISION,
    BUZ_SND_PROVISION_OK, BUZ_SND_OTA_START, BUZ_SND_OTA_DONE, BUZ_SND_LOW_BAT,
    BUZ_SND_USER_FIRST = 16, BUZ_SND_MAX = 31
};

#define BUZ_REC_MAX   (4u + 3u * CLP_BUZ_MAX_NOTES)       /* 124 */
#define BUZ_ARG_DEFAULT 0xFFu                              /* vol/loop 参数：用音效自带值 */

/* buz_play 结果 */
enum { BUZ_PLAY_STARTED = 0, BUZ_PLAY_SKIPPED = 1 /*静音/未使能/音量为0*/, BUZ_PLAY_IGNORED = 2 /*优先级低*/, BUZ_PLAY_NOTFOUND = 3 };
/* 设置/校验错误码（负数） */
enum { BUZ_E_LEN = -1, BUZ_E_PARAM = -2, BUZ_E_NOMEM = -3, BUZ_E_FLASH = -4 };
/* 播放结束原因 */
enum { BUZ_DONE_FINISHED = 0, BUZ_DONE_STOPPED = 1, BUZ_DONE_PREEMPTED = 2 };
/* 状态 */
enum { BUZ_ST_IDLE = 0, BUZ_ST_PLAYING = 1, BUZ_ST_PREVIEW = 2 /*预览或单音*/ };
enum { BUZ_SRC_BUILTIN = 0, BUZ_SRC_USER = 1 };

/* 全局参数（CFG：0x0110 音量 / 0x0111 静音 / 0x0112 占空比上限 / 0x8113 使能掩码 / 0x0114 事件使能） */
typedef struct {
    uint8_t  volume;        /* 主音量 0~100，默认 60 */
    uint8_t  mute;          /* 1=静音（只影响 buz_play） */
    uint8_t  duty_max;      /* 占空比上限 %，默认 50（方波 50% 最响，超过反而变小） */
    uint8_t  evt_en;        /* 1=播放结束时上报 USER/BUZ_DONE 事件 */
    uint32_t enable_mask;   /* 位 n = ID n 允许播放，默认全 1 */
} buz_cfg_t;
extern buz_cfg_t g_buz_cfg;

/* 硬件层（buzzer_hw_ch58x.c）：hz=0 或 duty=0 表示静音；duty 单位 ‰ */
void buz_hw_init(void);
void buz_hw_tone(uint16_t hz, uint16_t duty_permille);

void buz_init(void);
void buz_poll(void);                                       /* 主循环周期调用，音符时长精度 = 调用周期 */

int  buz_play(uint8_t id);                                 /* 主循环上下文调用 */
int  buz_play_ex(uint8_t id, uint8_t vol, uint8_t loop);   /* vol/loop=BUZ_ARG_DEFAULT 用音效自带 */
void buz_request(uint8_t id);                              /* 中断/回调安全：登记（最后一次生效），下次 buz_poll 执行 */
void buz_stop(void);
void buz_stop_id(uint8_t id);                              /* id=0 或等于当前 ID 才停 */
int  buz_tone(uint16_t hz, uint16_t dur_ms, uint8_t vol);  /* 直接放单音，忽略静音/掩码/主音量 */
int  buz_preview(const uint8_t *rec, uint16_t len);        /* 临时播放一条记录，不保存 */

void buz_status(uint8_t *state, uint8_t *id, uint8_t *loop_remain);
uint32_t buz_defined_mask(void);                           /* 位 n = ID n 有定义（内置或覆盖） */
uint32_t buz_override_mask(void);                          /* 位 n = ID n 有用户覆盖 */
int  buz_get(uint8_t id, uint8_t *out, uint8_t *src);      /* 返回记录长度；<0 表示不存在 */
int  buz_set(const uint8_t *rec, uint16_t len, uint8_t *scratch128);   /* 保存覆盖；scratch 至少 128B */
int  buz_del(uint8_t id);                                  /* id=0xFF 删除全部覆盖 */
int  buz_check_record(const uint8_t *rec, uint16_t len);   /* 0=合法，否则 BUZ_E_* */
int  buz_take_done(uint8_t *id, uint8_t *reason);          /* 取走最近一次结束信息，1=有 */

#endif
#endif
