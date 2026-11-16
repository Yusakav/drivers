/** @file bmp280_opts.h
 * @brief BMP280 总线选择。
 */
#ifndef BMP280_OPTS_H
#define BMP280_OPTS_H
#ifndef BMP280_USE_I2C
#define BMP280_USE_I2C 1U /**< 使用 I2C */
#endif
#ifndef BMP280_USE_SPI4
#define BMP280_USE_SPI4 0U /**< 使用四线 SPI */
#endif
#ifndef BMP280_USE_SPI3
#define BMP280_USE_SPI3 0U /**< 使用三线 SPI */
#endif
#if ((BMP280_USE_I2C != 0U) && (BMP280_USE_I2C != 1U)) || \
    ((BMP280_USE_SPI4 != 0U) && (BMP280_USE_SPI4 != 1U)) || \
    ((BMP280_USE_SPI3 != 0U) && (BMP280_USE_SPI3 != 1U))
#error "BMP280 options must be 0 or 1"
#endif
#if (BMP280_USE_I2C + BMP280_USE_SPI4 + BMP280_USE_SPI3) != 1U
#error "Select exactly one BMP280 interface"
#endif
#endif /* BMP280_OPTS_H */
