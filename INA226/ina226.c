/**
 * @file ina226.c
 * @brief INA226 寄存器操作和单位换算
 */
#include "ina226.h"
#include "port/ina226_phy.h"
#include <stddef.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "ina226.c"
#include "../common/logger.h"
/* ==================== 寄存器地址 ==================== */
#define INA226_REG_CONFIG       0x00U /**< 配置 */
#define INA226_REG_SHUNT        0x01U /**< 分流电压 */
#define INA226_REG_BUS          0x02U /**< 总线电压 */
#define INA226_REG_POWER        0x03U /**< 功率 */
#define INA226_REG_CURRENT      0x04U /**< 电流 */
#define INA226_REG_CALIBRATION  0x05U /**< 校准 */
#define INA226_REG_MASK         0x06U /**< Alert 状态 */
#define INA226_REG_MANUFACTURER 0xFEU /**< 厂商 ID */
#define INA226_REG_DIE          0xFFU /**< 芯片 ID */
#define INA226_MANUFACTURER_ID  0x5449U /**< TI */
#define INA226_DIE_ID           0x2260U /**< 型号，低位标识产地 */
static float current_lsb; /* 量化校准值对应的 A/bit；零表示未校准。 */
/**
 * @brief 将补码寄存器转换成有符号数，避免依赖实现定义转换。
 * @param raw 输入的 16 位补码
 * @return 对应的有符号整数
 */
static int32_t signed_word(uint16_t raw)
{
    return (raw & 0x8000U) ? (int32_t)raw - 65536L : (int32_t)raw;
}
/** @brief 读取制造商及芯片 ID，参数和返回值见 ina226.h。 */
drv_err_t ina226_read_id(uint16_t *manufacturer, uint16_t *die)
{
    uint16_t m, d;
    drv_err_t ret;
    if (manufacturer == NULL || die == NULL) return DRV_EINVAL;
    ret = ina226_phy_read_reg(INA226_REG_MANUFACTURER, &m);
    if (ret != DRV_OK) return ret;
    ret = ina226_phy_read_reg(INA226_REG_DIE, &d);
    if (ret != DRV_OK) return ret;
    *manufacturer = m; *die = d;
    return DRV_OK;
}
/** @brief 校验器件 ID，参数和返回值见 ina226.h。 */
drv_err_t ina226_check_id(void)
{
    uint16_t m, d;
    drv_err_t ret = ina226_read_id(&m, &d);
    if (ret != DRV_OK) return ret;
    if (m != INA226_MANUFACTURER_ID || (d != INA226_DIE_ID && d != 0x2261U)) {
        LOG_E("device ID mismatch: %04x %04x", (unsigned)m, (unsigned)d);
        return DRV_ERROR;
    }
    return DRV_OK;
}
/** @brief 写入转换配置，参数和返回值见 ina226.h。 */
drv_err_t ina226_configure(uint8_t average, uint8_t bus_time, uint8_t shunt_time, uint8_t mode)
{
    uint16_t config;
    if (average > 7U || bus_time > 7U || shunt_time > 7U || mode > 7U) return DRV_EINVAL;
    /* 保留数据手册规定的配置寄存器保留位 14。 */
    config = (uint16_t)(0x4000U | ((uint16_t)average << 9) | ((uint16_t)bus_time << 6) | ((uint16_t)shunt_time << 3) | mode);
    return ina226_phy_write_reg(INA226_REG_CONFIG, config);
}
/** @brief 计算并写入校准值，参数和返回值见 ina226.h。 */
drv_err_t ina226_calibrate(float shunt_ohm, float current_lsb_a)
{
    double cal;
    uint16_t word;
    drv_err_t ret;
    if (!(shunt_ohm > 0.0f) || !(current_lsb_a > 0.0f)) return DRV_EINVAL;
    cal = 0.00512 / ((double)shunt_ohm * (double)current_lsb_a);
    if (!(cal >= 1.0 && cal < 65536.0)) return DRV_EINVAL;
    word = (uint16_t)cal;
    /* 写入失败时器件状态未知，禁止使用旧换算系数。 */
    current_lsb = 0.0f;
    ret = ina226_phy_write_reg(INA226_REG_CALIBRATION, word);
    if (ret != DRV_OK) { LOG_E("calibration write failed: %d", (int)ret); return ret; }
    current_lsb = (float)(0.00512 / ((double)word * (double)shunt_ohm));
    LOG_I("calibration complete");
    return DRV_OK;
}
/**
 * @brief 按寄存器格式换算，失败不修改输出。
 * @param reg 待读取的寄存器地址
 * @param scale 每个寄存器计数对应的换算系数
 * @param is_signed 非零时按 16 位补码解释，否则按无符号数解释
 * @param value 输出换算结果，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
static drv_err_t read_scaled(uint8_t reg, float scale, uint8_t is_signed, float *value)
{
    uint16_t raw;
    drv_err_t ret;
    if (value == NULL) return DRV_EINVAL;
    ret = ina226_phy_read_reg(reg, &raw);
    if (ret != DRV_OK) return ret;
    *value = (is_signed ? (float)signed_word(raw) : (float)raw) * scale;
    return DRV_OK;
}
/** @brief 读取总线电压，参数和返回值见 ina226.h。 */
drv_err_t ina226_read_bus_voltage(float *value) { return read_scaled(INA226_REG_BUS, 0.00125f, 0U, value); }
/** @brief 读取分流电压，参数和返回值见 ina226.h。 */
drv_err_t ina226_read_shunt_voltage(float *value) { return read_scaled(INA226_REG_SHUNT, 0.0000025f, 1U, value); }
/** @brief 读取电流，参数和返回值见 ina226.h。 */
drv_err_t ina226_read_current(float *value)
{
    if (value == NULL) return DRV_EINVAL;
    if (current_lsb == 0.0f) return DRV_EBUSY;
    return read_scaled(INA226_REG_CURRENT, current_lsb, 1U, value);
}
/** @brief 读取功率，参数和返回值见 ina226.h。 */
drv_err_t ina226_read_power(float *value)
{
    if (value == NULL) return DRV_EINVAL;
    if (current_lsb == 0.0f) return DRV_EBUSY;
    return read_scaled(INA226_REG_POWER, current_lsb * 25.0f, 0U, value);
}
/** @brief 读取 Alert 状态，参数和返回值见 ina226.h。 */
drv_err_t ina226_read_alert(uint16_t *status)
{
    if (status == NULL) return DRV_EINVAL;
    return ina226_phy_read_reg(INA226_REG_MASK, status);
}
/** @brief 依次读取完整测量数据，参数和返回值见 ina226.h。 */
drv_err_t ina226_read_measurement(ina226_measurement_t *measurement)
{
    ina226_measurement_t value;
    drv_err_t ret;
    if (measurement == NULL) return DRV_EINVAL;
    ret = ina226_read_bus_voltage(&value.bus_v); if (ret != DRV_OK) return ret;
    ret = ina226_read_shunt_voltage(&value.shunt_v); if (ret != DRV_OK) return ret;
    ret = ina226_read_current(&value.current_a); if (ret != DRV_OK) return ret;
    ret = ina226_read_power(&value.power_w); if (ret != DRV_OK) return ret;
    ret = ina226_read_alert(&value.alert); if (ret != DRV_OK) return ret;
    *measurement = value;
    return DRV_OK;
}
