#ifndef CLP_BUZZER_PROTO_H
#define CLP_BUZZER_PROTO_H
#include "clp.h"
#if CLP_F_BUZZER
void clp_buz_init(clp_ctx_t *c);   /* 注册 CFG 参数、初始化播放器（clp_app_init 调用） */
void clp_buz_poll(clp_ctx_t *c);   /* 播放器节拍 + BUZ_DONE 事件（clp_app_poll 调用） */
int  clp_buz_play(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
int  clp_buz_stop(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
int  clp_buz_tone(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
int  clp_buz_status(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
int  clp_buz_list(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
int  clp_buz_get(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
int  clp_buz_set(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
int  clp_buz_del(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
int  clp_buz_preview(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r);
#endif
#endif
