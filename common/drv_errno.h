/**
 * @file drv_errno.h
 * @author Yusakav (YusakaVivy@gmail.com)
 * @brief 公共错误码
 * @version 0.1
 * @date 2026-11-14
 *
 * @copyright Copyright (c) 2026
 *
 * @note 所有 Driver、PHY 和 APP 使用同一组返回值。 
 */

#ifndef DRV_ERRNO_H
#define DRV_ERRNO_H

/** @brief 驱动统一错误码。 */
typedef enum {
  DRV_OK = 0,        /**< 成功 */
  DRV_ERROR = -1,    /**< 通用失败 */
  DRV_EINVAL = -2,   /**< 输入参数错误 */
  DRV_ETIMEOUT = -3, /**< 操作超时 */
  DRV_EBUSY = -4,    /**< 设备或传输忙 */
  DRV_ECRC = -5      /**< 数据 CRC 校验失败 */
} drv_err_t;

#endif /* DRV_ERRNO_H */
