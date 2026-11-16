/**
* @file ws2812_config.h
* @brief WS2812 驱动后端时序与容量默认配置
*
* 所属模块：WS2812 LED 驱动（配置层，驱动内部头）
* 对应实现：ws2812.c / SPI/ws2812_spi.c / PWM/ws2812_pwm.c
* 依赖：无（纯宏定义，可被编译参数 -D 覆盖）
*
* 内容/覆盖范围：
*   - 最大灯珠数量 WS2812_MAX_PIXELS
*   - SPI 后端：时钟频率 + RESET 低电平时间
*   - PWM 后端：周期计数、T0H/T1H 高电平宽度、RESET 槽数量
*
* 使用约定：
*   1. 所有宏均为 #ifndef 包裹，可在 CFLAGS 中提前定义覆盖默认值
*   2. PWM tick 参数需与平台定时器时钟匹配（默认按 80MHz → 1.25µs 周期配置）
*   3. RESET 时间需 > 280µs 才能保证 WS2812 锁存上一帧
*/

#ifndef WS2812_CONFIG_H
#define WS2812_CONFIG_H

#ifndef WS2812_MAX_PIXELS
#define WS2812_MAX_PIXELS 64U                     /**< 最大灯珠数量（默认64颗，驱动内部缓冲容量上限） */
#endif

#ifndef WS2812_SPI_CONFIG_HZ
#define WS2812_SPI_CONFIG_HZ 2400000UL            /**< SPI 后端时钟频率（Hz，默认 2.4MHz → 3bit≈1250ns） */
#endif

#ifndef WS2812_SPI_CONFIG_RESET_US
#define WS2812_SPI_CONFIG_RESET_US 300UL          /**< SPI 后端 RESET 低电平保持时间（µs，>280µs 锁存） */
#endif

#ifndef WS2812_PWM_CONFIG_PERIOD_TICKS
#define WS2812_PWM_CONFIG_PERIOD_TICKS 100U       /**< PWM 后端周期计数（tick，默认 80MHz 下 ≈ 1.25µs） */
#endif

#ifndef WS2812_PWM_CONFIG_T0H_TICKS
#define WS2812_PWM_CONFIG_T0H_TICKS 28U           /**< PWM 后端逻辑 0 高电平宽度（tick，需 0 < T0H < T1H） */
#endif

#ifndef WS2812_PWM_CONFIG_T1H_TICKS
#define WS2812_PWM_CONFIG_T1H_TICKS 60U           /**< PWM 后端逻辑 1 高电平宽度（tick，需 T1H < PERIOD） */
#endif

#ifndef WS2812_PWM_CONFIG_RESET_SLOTS
#define WS2812_PWM_CONFIG_RESET_SLOTS 240U        /**< PWM 后端 RESET 低电平槽数（默认 240×1.25µs = 300µs） */
#endif

#endif /* WS2812_CONFIG_H */
