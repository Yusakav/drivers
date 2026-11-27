/* 蜂鸣器外设扩展协议（GRP = 4 USER，CMD = 8 ~ 17）—— 规范 v1.1
 *
 * 记录 RECORD 布局（4 + 3*N 字节，N <= 40，总长 <= 124）：
 *   Byte 0      ID         (u8)  1 ~ 31
 *   Byte 1      FLAGS      (u8)  PRIO[7:6] 保留[5:4] LOOP[3:0]
 *   Byte 2      VOL        (u8)  0 ~ 100 (%)
 *   Byte 3      NOTE_CNT   (u8)  0 ~ 40
 *   Byte 4..    NOTES      (3B*N) FREQ_HZ(u16 LE) + DUR(u8, 10ms)
 *
 * 全局参数走 CFG 读写机制：主音量 / 静音 / 占空比上限 / 音效使能掩码。
 */
#ifndef CLP_BUZZER_H
#define CLP_BUZZER_H

#include "clp.h"

#define CLP_BUZ_PROTO_VER   0x11u

/* 全局参数 PID（PARAM_ID = TYPE[15:14] | ID[13:0]） */
#define BUZ_PID_VOLUME      ((uint16_t)PID(0, 0x0110u))   /* u8 , 默认 60   */
#define BUZ_PID_MUTE        ((uint16_t)PID(0, 0x0111u))   /* u8 , 默认 0    */
#define BUZ_PID_DUTY_MAX    ((uint16_t)PID(0, 0x0112u))   /* u8 , 默认 50   */
#define BUZ_PID_ENABLE      ((uint16_t)PID(2, 0x0113u))   /* u32, 默认全 1  */

/* 结束原因（EVT USER/17） */
enum { BUZ_REASON_DONE = 0, BUZ_REASON_STOP = 1, BUZ_REASON_PREEMPT = 2 };

/* 播放结果（BUZ_PLAY 应答） */
enum { BUZ_RESULT_STARTED = 0, BUZ_RESULT_SKIPPED = 1, BUZ_RESULT_LOW_PRIO = 2 };

#define BUZ_ID_BIT(id)      ((uint32_t)1u << ((uint8_t)(id) & 31u))

void clp_buzzer_init(clp_ctx_t *c);
void clp_buzzer_poll(clp_ctx_t *c);
int  clp_h_buz(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);

#endif /* CLP_BUZZER_H */
