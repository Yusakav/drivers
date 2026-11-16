/** @file bl0942_opts.h
 * @brief BL0942 编译期接口和可选引脚。
 */
#ifndef BL0942_OPTS_H
#define BL0942_OPTS_H
#ifndef BL0942_USE_UART
#define BL0942_USE_UART 1U /**< 使用 UART */
#endif
#ifndef BL0942_USE_SPI
#define BL0942_USE_SPI 0U /**< 使用 SPI */
#endif
#ifndef BL0942_UART_ADDRESS
#define BL0942_UART_ADDRESS 0U /**< UART 地址；SSOP10L 和 SOP8 固定为 0 */
#endif
#ifndef BL0942_USE_CF1_PIN
#define BL0942_USE_CF1_PIN 0U /**< MCU 读取 CF1 输出 */
#endif
#ifndef BL0942_USE_CF2_PIN
#define BL0942_USE_CF2_PIN 0U /**< MCU 读取 CF2，需 TSSOP14L */
#endif
#ifndef BL0942_USE_ZX_PIN
#define BL0942_USE_ZX_PIN 0U /**< MCU 读取 ZX，需 TSSOP14L */
#endif
#if ((BL0942_USE_UART != 0U) && (BL0942_USE_UART != 1U)) || \
    ((BL0942_USE_SPI != 0U) && (BL0942_USE_SPI != 1U)) || \
    ((BL0942_USE_CF1_PIN != 0U) && (BL0942_USE_CF1_PIN != 1U)) || \
    ((BL0942_USE_CF2_PIN != 0U) && (BL0942_USE_CF2_PIN != 1U)) || \
    ((BL0942_USE_ZX_PIN != 0U) && (BL0942_USE_ZX_PIN != 1U))
#error "BL0942 options must be 0 or 1"
#endif
#if (BL0942_USE_UART + BL0942_USE_SPI) != 1U
#error "Select exactly one BL0942 interface"
#endif
#if BL0942_UART_ADDRESS > 3U
#error "Invalid BL0942 UART address"
#endif
#endif /* BL0942_OPTS_H */
