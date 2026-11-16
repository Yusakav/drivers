/** @file bl0942_pin_phy.h
 * @brief 可选数字输出引脚用户接口。
 */
#ifndef BL0942_PIN_PHY_H
#define BL0942_PIN_PHY_H
#include <stdint.h>
#include "../bl0942_opts.h"
#include "../../common/drv_errno.h"
#if BL0942_USE_CF1_PIN
/** @brief 读取 CF1 输入。
 * @param level 输出电平，不可为 NULL
 * @return DRV_OK 成功；其他值为硬件错误
 */
drv_err_t bl0942_phy_read_cf1(uint8_t *level);
#endif
#if BL0942_USE_CF2_PIN
/** @brief 读取 CF2 输入。
 * @param level 输出电平，不可为 NULL
 * @return DRV_OK 成功；其他值为硬件错误
 */
drv_err_t bl0942_phy_read_cf2(uint8_t *level);
#endif
#if BL0942_USE_ZX_PIN
/** @brief 读取 ZX 输入。
 * @param level 输出电平，不可为 NULL
 * @return DRV_OK 成功；其他值为硬件错误
 */
drv_err_t bl0942_phy_read_zx(uint8_t *level);
#endif
#endif /* BL0942_PIN_PHY_H */
