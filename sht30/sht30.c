/** @file sht30.c
 * @brief SHT30-DIS 命令、CRC 和数据转换。
 */
#include "sht30.h"
#include "port/sht30_phy.h"
#include <stddef.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "sht30.c"
#include "../common/logger.h"
/** @brief 计算两个字节的 CRC-8，初值 FF，多项式 31。 */
static uint8_t crc_word(const uint8_t *p)
{
    uint8_t crc = 0xffU, i, b;
    for (i = 0; i < 2U; ++i) {
        crc ^= p[i];
        for (b = 0; b < 8U; ++b) crc = (uint8_t)((crc & 0x80U) ? ((unsigned)crc << 1) ^ 0x31U : (unsigned)crc << 1);
    }
    return crc;
}
/** @brief 以高字节在前发送命令。 */
static drv_err_t command(uint16_t cmd)
{
    uint8_t data[2] = {(uint8_t)(cmd >> 8), (uint8_t)cmd};
    return sht30_phy_write(data, 2U);
}
/** @brief 命令后读取并校验一个 16 位字。 */
static drv_err_t read_word(uint16_t cmd, uint16_t *value)
{
    uint8_t data[3];
    drv_err_t ret = command(cmd);
    if (ret != DRV_OK) return ret;
    ret = sht30_phy_read(data, 3U);
    if (ret != DRV_OK) return ret;
    if (crc_word(data) != data[2]) return DRV_ECRC;
    *value = (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
    return DRV_OK;
}
/** @brief 选择并发送单次测量命令。 */
drv_err_t sht30_start_single(sht30_repeat_t repeat, uint8_t stretch)
{
    static const uint16_t commands[2][3] = {{0x2400U,0x240bU,0x2416U},{0x2c06U,0x2c0dU,0x2c10U}};
    if ((unsigned)repeat > 2U || stretch > 1U) return DRV_EINVAL;
    return command(commands[stretch][repeat]);
}
/** @brief 选择并发送周期测量命令。 */
drv_err_t sht30_start_periodic(sht30_rate_t rate, sht30_repeat_t repeat)
{
    static const uint16_t commands[5][3] = {{0x2032U,0x2024U,0x202fU},{0x2130U,0x2126U,0x212dU},{0x2236U,0x2220U,0x222bU},{0x2334U,0x2322U,0x2329U},{0x2737U,0x2721U,0x272aU}};
    if ((unsigned)rate > 4U || (unsigned)repeat > 2U) return DRV_EINVAL;
    return command(commands[rate][repeat]);
}
/** @brief 读取并校验温湿度。 */
drv_err_t sht30_read_measurement(float *temperature_c, float *humidity_pct)
{
    uint8_t d[6]; uint16_t t, h; drv_err_t ret;
    if (temperature_c == NULL || humidity_pct == NULL) return DRV_EINVAL;
    ret = sht30_phy_read(d, 6U); if (ret != DRV_OK) return ret;
    if (crc_word(d) != d[2] || crc_word(d + 3) != d[5]) { LOG_W("measurement CRC error"); return DRV_ECRC; }
    t = (uint16_t)(((uint16_t)d[0] << 8) | d[1]); h = (uint16_t)(((uint16_t)d[3] << 8) | d[4]);
    *temperature_c = -45.0f + 175.0f * t / 65535.0f; *humidity_pct = 100.0f * h / 65535.0f;
    return DRV_OK;
}
/** @brief 发送周期数据读取命令。 */
drv_err_t sht30_fetch(void) { return command(0xe000U); }
/** @brief 停止周期测量；调用者等待至少 1 ms。 */
drv_err_t sht30_break_periodic(void) { return command(0x3093U); }
/** @brief 启动 4 Hz ART 周期测量。 */
drv_err_t sht30_start_art(void) { return command(0x2b32U); }
/** @brief 发送软复位；调用者负责复位等待。 */
drv_err_t sht30_soft_reset(void) { return command(0x30a2U); }
/** @brief 清除状态标志。 */
drv_err_t sht30_clear_status(void) { return command(0x3041U); }
/** @brief 启用加热器。 */
drv_err_t sht30_heater_on(void) { return command(0x306dU); }
/** @brief 关闭加热器。 */
drv_err_t sht30_heater_off(void) { return command(0x3066U); }
/** @brief 读取并校验状态寄存器。 */
drv_err_t sht30_read_status(uint16_t *status)
{
    if (status == NULL) return DRV_EINVAL;
    return read_word(0xf32dU, status);
}
/** @brief 写入选定的告警阈值及 CRC。 */
drv_err_t sht30_write_limit(sht30_limit_t limit, uint16_t packed)
{
    static const uint16_t commands[4] = {0x611dU,0x6116U,0x610bU,0x6100U};
    uint8_t d[5]; uint16_t cmd;
    if ((unsigned)limit > 3U) return DRV_EINVAL;
    cmd = commands[limit]; d[0]=(uint8_t)(cmd >> 8); d[1]=(uint8_t)cmd;
    d[2]=(uint8_t)(packed >> 8); d[3]=(uint8_t)packed; d[4]=crc_word(d+2);
    return sht30_phy_write(d, 5U);
}
/** @brief 读取选定的告警阈值。 */
drv_err_t sht30_read_limit(sht30_limit_t limit, uint16_t *packed)
{
    static const uint16_t commands[4] = {0xe11fU,0xe114U,0xe109U,0xe102U};
    if ((unsigned)limit > 3U || packed == NULL) return DRV_EINVAL;
    return read_word(commands[limit], packed);
}


#if SHT30_USE_ALERT_PIN
/** @brief 读取 ALERT 电平；接口约定见 sht30.h。 */
drv_err_t sht30_read_alert_pin(uint8_t *level)
{
    if (level == NULL) return DRV_EINVAL;
    return sht30_phy_alert_read(level);
}
#endif /* SHT30_USE_ALERT_PIN */
#if SHT30_USE_RESET_PIN
/** @brief 控制 nRESET 电平；接口约定见 sht30.h。 */
drv_err_t sht30_set_reset_pin(uint8_t level)
{
    if (level > 1U) return DRV_EINVAL;
    return sht30_phy_reset_write(level);
}
#endif /* SHT30_USE_RESET_PIN */
