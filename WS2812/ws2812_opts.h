/**
 * @file ws2812_opts.h
 * @brief WS2812 编译期硬件方案与时序配置入口。
 * @note 所有翻译单元必须使用相同选项；时序参数由旧配置头提供。
 */
#ifndef WS2812_OPTS_H
#define WS2812_OPTS_H
#ifndef WS2812_USE_PWM
#define WS2812_USE_PWM 0U /**< 1：选择 PWM 后端；默认关闭 */
#endif
#ifndef WS2812_USE_SPI
#define WS2812_USE_SPI (1U - WS2812_USE_PWM) /**< 1：选择 SPI 后端；默认与 PWM 互斥 */
#endif
#if ((WS2812_USE_PWM != 0U) && (WS2812_USE_PWM != 1U)) || \
    ((WS2812_USE_SPI != 0U) && (WS2812_USE_SPI != 1U))
#error "WS2812 PHY options must be 0 or 1"
#endif
#if (WS2812_USE_PWM + WS2812_USE_SPI) != 1U
#error "Select exactly one WS2812 PHY"
#endif
#include "ws2812_config.h"
#endif /* WS2812_OPTS_H */
