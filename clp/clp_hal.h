/* CLP 硬件抽象：全部是直接函数调用（无函数指针表）。
 * 启用的功能需要在 clp_hal_ch58x.c 中实现对应函数；未启用的功能在此给出 inline 桩，编译器会整块优化掉。 */
#ifndef CLP_HAL_H
#define CLP_HAL_H
#include <stdint.h>
#include "clp_conf.h"

/* ---- 必需 ---- */
uint32_t clp_hal_ms(void);
void     clp_hal_tx(const uint8_t *p, uint16_t n);       /* 发送一帧（USB: 一次或多次 bulk-in） */
void     clp_hal_reset(uint8_t mode);                    /* 0=软复位 1=看门狗复位，不返回 */
void     clp_hal_get_uid(uint8_t uid[8]);
uint16_t clp_hal_chip_id(void);
uint8_t  clp_hal_rst_reason(void);                       /* [3:0]原因 [7:4]故障码 */

/* ---- 按开关 ---- */
#if CLP_F_OTA
int  clp_hal_flash_read (uint32_t addr, void *buf, uint32_t n);
int  clp_hal_flash_erase(uint32_t addr, uint32_t n);     /* 4KB 对齐 */
int  clp_hal_flash_write(uint32_t addr, const void *buf, uint32_t n); /* 4 字节对齐 */
#else
static inline int clp_hal_flash_read (uint32_t a, void *b, uint32_t n)       { (void)a;(void)b;(void)n; return -1; }
static inline int clp_hal_flash_erase(uint32_t a, uint32_t n)                { (void)a;(void)n; return -1; }
static inline int clp_hal_flash_write(uint32_t a, const void *b, uint32_t n) { (void)a;(void)b;(void)n; return -1; }
#endif

#if CLP_F_OTA
int  clp_hal_iap_commit(void);                           /* 写 ImageFlag=IMAGE_IAP_FLAG，下次复位由 IAP 拷贝 B→A */
#else
static inline int clp_hal_iap_commit(void) { return 0; }
#endif

#if CLP_F_CFG
int  clp_hal_df_read (uint32_t off, void *buf, uint32_t n);
int  clp_hal_df_erase(uint32_t off, uint32_t n);
int  clp_hal_df_write(uint32_t off, const void *buf, uint32_t n);
#else
static inline int clp_hal_df_read (uint32_t o, void *b, uint32_t n)       { (void)o;(void)b;(void)n; return -1; }
static inline int clp_hal_df_erase(uint32_t o, uint32_t n)                { (void)o;(void)n; return -1; }
static inline int clp_hal_df_write(uint32_t o, const void *b, uint32_t n) { (void)o;(void)b;(void)n; return -1; }
#endif

#if CLP_F_AUTH
void           clp_hal_rand(uint8_t *buf, uint8_t n);    /* 量产请接真随机源 */
const uint8_t *clp_hal_auth_key(void);                   /* 返回 CLP_AUTH_KEY_LEN 字节密钥 */
#else
static inline void clp_hal_rand(uint8_t *b, uint8_t n) { (void)b;(void)n; }
static inline const uint8_t *clp_hal_auth_key(void)    { return 0; }
#endif

#if CLP_F_SLEEP
uint8_t clp_hal_sleep(uint8_t mode, uint8_t wake_src, uint16_t rtc_s);
#else
static inline uint8_t clp_hal_sleep(uint8_t m, uint8_t w, uint16_t r) { (void)m;(void)w;(void)r; return 0; }
#endif
#if CLP_F_BAUD
int clp_hal_set_baud(uint32_t baud);
#else
static inline int clp_hal_set_baud(uint32_t b) { (void)b; return -1; }
#endif
#if CLP_F_RTC
void clp_hal_time_set(uint32_t utc);
#else
static inline void clp_hal_time_set(uint32_t u) { (void)u; }
#endif
#if CLP_F_VBAT
int clp_hal_vbat_temp(uint16_t *mv, int16_t *t01c);
#else
static inline int clp_hal_vbat_temp(uint16_t *m, int16_t *t) { (void)m;(void)t; return -1; }
#endif
#if CLP_F_RESET_EXT
int clp_hal_factory_reset(uint8_t mask);
#else
static inline int clp_hal_factory_reset(uint8_t m) { (void)m; return -1; }
#endif
#if CLP_F_GPIO
int clp_hal_gpio_cfg(uint8_t pin, uint8_t mode, uint8_t level, uint8_t irq, uint8_t drv);
int clp_hal_gpio_read(uint8_t pin);
#else
static inline int clp_hal_gpio_cfg(uint8_t p, uint8_t m, uint8_t l, uint8_t i, uint8_t d) { (void)p;(void)m;(void)l;(void)i;(void)d; return -1; }
static inline int clp_hal_gpio_read(uint8_t p) { (void)p; return -1; }
#endif
#if CLP_F_ADC
int clp_hal_adc_read(uint8_t ch, uint16_t *mv);
#else
static inline int clp_hal_adc_read(uint8_t c, uint16_t *m) { (void)c;(void)m; return -1; }
#endif
#if CLP_F_PWM
int clp_hal_pwm_set(uint8_t ch, uint8_t en, uint16_t hz, uint16_t duty_permille);
#else
static inline int clp_hal_pwm_set(uint8_t c, uint8_t e, uint16_t h, uint16_t d) { (void)c;(void)e;(void)h;(void)d; return -1; }
#endif
#if CLP_F_USER_RAW
/* 业务自定义命令：in/n 为请求数据；out 写应答，*outn 为长度(≤outmax)；返回 0=成功 */
int clp_hal_user_raw(const uint8_t *in, uint16_t n, uint8_t *out, uint16_t *outn, uint16_t outmax);
#else
static inline int clp_hal_user_raw(const uint8_t *i, uint16_t n, uint8_t *o, uint16_t *on, uint16_t m) { (void)i;(void)n;(void)o;(void)on;(void)m; return -1; }
#endif
#if CLP_F_DBG
int clp_hal_fault_dump(uint32_t out[4]);                 /* mcause mepc mtval sp，0=有效 */
#else
static inline int clp_hal_fault_dump(uint32_t o[4]) { (void)o; return -1; }
#endif
#if CLP_F_TX_FLUSH
void clp_hal_tx_flush(void);
#else
#define clp_hal_tx_flush() ((void)0)
#endif
#if CLP_F_WDT_FEED
void clp_hal_wdt_feed(void);
#else
#define clp_hal_wdt_feed() ((void)0)
#endif

/* ---- 能力判定（编译期常量）---- */
#define CLP_HAS_ms            1
#define CLP_HAS_flash_read    CLP_F_OTA
#define CLP_HAS_flash_erase   CLP_F_OTA
#define CLP_HAS_flash_write   CLP_F_OTA
#define CLP_HAS_df_read       CLP_F_CFG
#define CLP_HAS_df_erase      CLP_F_CFG
#define CLP_HAS_df_write      CLP_F_CFG
#define CLP_HAS_reset         1
#define CLP_HAS_sleep         CLP_F_SLEEP
#define CLP_HAS_set_baud      CLP_F_BAUD
#define CLP_HAS_factory_reset CLP_F_RESET_EXT
#define CLP_HAS_get_uid       1
#define CLP_HAS_chip_id       1
#define CLP_HAS_rst_reason    1
#define CLP_HAS_vbat_temp     CLP_F_VBAT
#define CLP_HAS_rand          CLP_F_AUTH
#define CLP_HAS_auth_key      CLP_F_AUTH
#define CLP_HAS_time_set      CLP_F_RTC
#define CLP_HAS_wdt_feed      CLP_F_WDT_FEED
#define CLP_HAS_tx_flush      CLP_F_TX_FLUSH
#define CLP_HAS_gpio_cfg      CLP_F_GPIO
#define CLP_HAS_gpio_read     CLP_F_GPIO
#define CLP_HAS_adc_read      CLP_F_ADC
#define CLP_HAS_pwm_set       CLP_F_PWM
#define CLP_HAS_user_raw      CLP_F_USER_RAW
#define CLP_HAS_fault_dump    CLP_F_DBG

#endif
