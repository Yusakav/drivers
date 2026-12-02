/* USER 组：GPIO / ADC / PWM / 蜂鸣器 / 透传 */
#include <string.h>
#include "clp.h"
#include "clp_hal.h"

#if CLP_F_BUZZER
#include "clp_buzzer_proto.h"
#endif

/* PIN 6bit：0~15=PA0~PA15，16~39=PB0~PB23（按封装裁剪，由 HAL 返回失败） */
#define PIN_MAX 39u

/* GPIO_ITEM(u16)：PIN[15:10] MODE[9:7] LEVEL[6] IRQ[5:4] DRV[3] RSV[2:0]
 * MODE: 0=浮空输入 1=上拉输入 2=下拉输入 3=推挽输出 4=仅改电平 */
static int h_gpio_set(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    CLP_UNUSED(r);
    if (!CLP_HAS_gpio_cfg) return ST_UNSUPPORTED;
    if (q->len == 0 || (q->len & 1)) return ST_LEN_ERR;
    for (unsigned i = 0; i < q->len; i += 2) {              /* 先整体校验 */
        uint16_t v = rd16(q->p + i);
        if (((v >> 10) & 0x3F) > PIN_MAX || ((v >> 7) & 7) > 4) return ST_BAD_PARAM;
    }
    for (unsigned i = 0; i < q->len; i += 2) {
        uint16_t v = rd16(q->p + i);
        if (clp_hal_gpio_cfg((uint8_t)((v >> 10) & 0x3F), (uint8_t)((v >> 7) & 7), (uint8_t)((v >> 6) & 1),
                              (uint8_t)((v >> 4) & 3), (uint8_t)((v >> 3) & 1)) != 0) return ST_BAD_PARAM;
    }
    return ST_OK;
}

static int h_gpio_get(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    if (!CLP_HAS_gpio_read) return ST_UNSUPPORTED;
    if (q->len == 0 || q->len > 8u * CLP_RSP_MAX) return ST_LEN_ERR;
    unsigned nb = (q->len + 7u) / 8u;
    if (nb > CLP_RSP_MAX) return ST_NO_MEM;
    memset(r->d, 0, nb);
    for (unsigned i = 0; i < q->len; i++) {
        if (q->p[i] > PIN_MAX) return ST_BAD_PARAM;
        int v = clp_hal_gpio_read(q->p[i]);
        if (v < 0) return ST_BAD_PARAM;
        if (v) r->d[i >> 3] |= (uint8_t)(1u << (i & 7));    /* 第 i 位对应第 i 个引脚 */
    }
    r->len = (uint16_t)nb;
    return ST_OK;
}

static int h_adc(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    if (!CLP_HAS_adc_read) return ST_UNSUPPORTED;
    if (q->len != 2) return ST_LEN_ERR;
    uint16_t mask = rd16(q->p);
    if (!mask) return ST_BAD_PARAM;
    for (uint8_t ch = 0; ch < 16; ch++) {
        if (!(mask & (1u << ch))) continue;
        uint16_t mv = 0;
        if (clp_hal_adc_read(ch, &mv) != 0) return ST_BAD_PARAM;
        wr16(r->d + r->len, mv); r->len = (uint16_t)(r->len + 2);
    }
    return ST_OK;
}

/* PWM_SET(5B)：Byte0 [7:5]CH [4]EN；Byte1-2 FREQ_HZ；Byte3-4 DUTY‰(0~1000) */
static int h_pwm(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    CLP_UNUSED(r);
    if (!CLP_HAS_pwm_set) return ST_UNSUPPORTED;
    if (q->len != 5) return ST_LEN_ERR;
    uint16_t duty = rd16(q->p + 3);
    if (duty > 1000) return ST_BAD_PARAM;
    return clp_hal_pwm_set((uint8_t)(q->p[0] >> 5), (q->p[0] >> 4) & 1, rd16(q->p + 1), duty) == 0
           ? ST_OK : ST_BAD_PARAM;
}

static int h_raw(clp_ctx_t *c, const clp_req_t *q, clp_rsp_t *r)
{
    CLP_UNUSED(c);
    if (!CLP_HAS_user_raw) return ST_UNSUPPORTED;
    uint16_t outn = 0;
    int rc = clp_hal_user_raw(q->p, q->len, r->d, &outn, CLP_RSP_MAX);
    if (rc != 0) return ST_BAD_PARAM;
    r->len = outn;
    return ST_OK;
}

void clp_evt_gpio(clp_ctx_t *c, uint8_t pin, uint8_t level)
{
    uint8_t b[2];
    wr16(b, (uint16_t)(((pin & 0x3F) << 10) | ((level & 1) << 6)));
    clp_send_event(c, G_USER, EVT_USER_GPIO, b, 2);
}

const clp_cmd_t clp_tbl_user[32] = {
    [USER_GPIO_SET] = { h_gpio_set, 0 },
    [USER_GPIO_GET] = { h_gpio_get, 0 },
    [USER_ADC_READ] = { h_adc,      0 },
    [USER_PWM_SET]  = { h_pwm,      0 },
#if CLP_F_BUZZER
    [USER_BUZ_PLAY]    = { clp_buz_play,    0 },
    [USER_BUZ_STOP]    = { clp_buz_stop,    0 },
    [USER_BUZ_TONE]    = { clp_buz_tone,    0 },
    [USER_BUZ_STATUS]  = { clp_buz_status,  0 },
    [USER_BUZ_LIST]    = { clp_buz_list,    0 },
    [USER_BUZ_GET]     = { clp_buz_get,     0 },
    [USER_BUZ_SET]     = { clp_buz_set,     0 },
    [USER_BUZ_DEL]     = { clp_buz_del,     0 },
    [USER_BUZ_PREVIEW] = { clp_buz_preview, 0 },
#endif
    [USER_RAW]      = { h_raw,      0 },
};
