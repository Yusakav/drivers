/** @file opt3001.c
 * @brief OPT3001 寄存器与照度转换。
 */
#include "opt3001.h"
#include "port/opt3001_phy.h"
#include <stddef.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "opt3001.c"
#include "../common/logger.h"
#define OPT3001_REG_RESULT 0x00U /**< 测量结果 */
#define OPT3001_REG_CONFIG 0x01U /**< 配置及状态 */
#define OPT3001_REG_LOW 0x02U /**< 低阈值 */
#define OPT3001_REG_HIGH 0x03U /**< 高阈值 */
#define OPT3001_REG_MFR 0x7eU /**< 制造商 ID */
#define OPT3001_REG_DEVICE 0x7fU /**< 设备 ID */
/** @brief 读取两个标识，全部成功后提交输出。 */
drv_err_t opt3001_read_id(uint16_t *manufacturer, uint16_t *device)
{
    uint16_t m, d; drv_err_t ret;
    if (manufacturer == NULL || device == NULL) return DRV_EINVAL;
    ret = opt3001_phy_read_reg(OPT3001_REG_MFR, &m); if (ret != DRV_OK) return ret;
    ret = opt3001_phy_read_reg(OPT3001_REG_DEVICE, &d); if (ret != DRV_OK) return ret;
    *manufacturer = m; *device = d; return DRV_OK;
}
/** @brief 校验 TI 厂商和 OPT3001 器件标识。 */
drv_err_t opt3001_check_id(void)
{
    uint16_t m, d; drv_err_t ret = opt3001_read_id(&m, &d);
    if (ret != DRV_OK) return ret;
    if (m != 0x5449U || d != 0x3001U) { LOG_E("ID mismatch"); return DRV_ERROR; }
    return DRV_OK;
}
/** @brief 组织寄存器位域并写入。 */
drv_err_t opt3001_configure(const opt3001_config_t *config)
{
    uint16_t value;
    if (config == NULL || config->range > 12U || config->conversion_800ms > 1U || config->mode > 3U || config->latch > 1U || config->polarity > 1U || config->mask_exponent > 1U || config->fault_count > 3U || (config->mask_exponent && config->range == 12U)) return DRV_EINVAL;
    value = (uint16_t)(((uint16_t)config->range << 12) | ((uint16_t)config->conversion_800ms << 11) | ((uint16_t)config->mode << 9) | ((uint16_t)config->latch << 4) | ((uint16_t)config->polarity << 3) | ((uint16_t)config->mask_exponent << 2) | config->fault_count);
    return opt3001_phy_write_reg(OPT3001_REG_CONFIG, value);
}
/** @brief 读取配置与状态位。 */
drv_err_t opt3001_read_status(uint16_t *value)
{
    if (value == NULL) return DRV_EINVAL;
    return opt3001_phy_read_reg(OPT3001_REG_CONFIG, value);
}
/** @brief 读取结果寄存器。 */
drv_err_t opt3001_read_result(uint16_t *value)
{
    if (value == NULL) return DRV_EINVAL;
    return opt3001_phy_read_reg(OPT3001_REG_RESULT, value);
}
/** @brief 根据指数和尾数换算照度。 */
drv_err_t opt3001_result_to_lux(uint16_t raw, const opt3001_config_t *config, float *lux)
{
    uint8_t exponent;
    if (config == NULL || lux == NULL || config->mask_exponent > 1U) return DRV_EINVAL;
    exponent = config->mask_exponent ? config->range : (uint8_t)(raw >> 12);
    if (exponent > 11U) return DRV_EINVAL;
    *lux = 0.01f * (float)(1UL << exponent) * (float)(raw & 0x0fffU);
    return DRV_OK;
}
/** @brief 写入高限或低限原始阈值。 */
drv_err_t opt3001_write_limit(uint8_t high, uint8_t exponent, uint16_t mantissa)
{
    if (high > 1U || exponent > (high ? 11U : 15U) || mantissa > 0x0fffU) return DRV_EINVAL;
    return opt3001_phy_write_reg(high ? OPT3001_REG_HIGH : OPT3001_REG_LOW, (uint16_t)(((uint16_t)exponent << 12) | mantissa));
}
/** @brief 读取高限或低限原始阈值。 */
drv_err_t opt3001_read_limit(uint8_t high, uint16_t *value)
{
    if (high > 1U || value == NULL) return DRV_EINVAL;
    return opt3001_phy_read_reg(high ? OPT3001_REG_HIGH : OPT3001_REG_LOW, value);
}
