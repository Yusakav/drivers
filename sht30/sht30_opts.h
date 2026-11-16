/**
 * @file sht30_opts.h
 * @brief SHT30-DIS 编译期硬件配置。
 * @note 各翻译单元必须使用相同配置；可在工程中统一定义覆盖默认值。
 */
#ifndef SHT30_OPTS_H
#define SHT30_OPTS_H
#ifndef SHT30_USE_ALERT_PIN
#define SHT30_USE_ALERT_PIN 0U /**< 1：使用 MCU 输入读取 ALERT；默认关闭 */
#endif
#ifndef SHT30_USE_RESET_PIN
#define SHT30_USE_RESET_PIN 0U /**< 1：使用 MCU 输出控制低有效 nRESET；默认关闭 */
#endif
#if ((SHT30_USE_ALERT_PIN != 0U) && (SHT30_USE_ALERT_PIN != 1U)) || \
    ((SHT30_USE_RESET_PIN != 0U) && (SHT30_USE_RESET_PIN != 1U))
#error "SHT30 options must be 0 or 1"
#endif
#endif /* SHT30_OPTS_H */
