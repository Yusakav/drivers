/** @file xcp_fwu_storage.h
 * @brief 用户实现的同步、持久化固件存储适配接口。
 */
#ifndef XCP_FWU_STORAGE_H
#define XCP_FWU_STORAGE_H
#include <stdint.h>
#include "../common/drv_errno.h"
/** @brief 判断升级目标是否受支持。
 * @param image_id 镜像标识
 * @return DRV_OK 支持；DRV_EINVAL 不支持；其他值表示存储检查失败
 */
drv_err_t xcp_fwu_storage_check_target(uint16_t image_id);
/** @brief 准备目标区域；返回前候选镜像必须处于不可激活状态。
 * @param image_id 镜像标识
 * @param size 镜像长度，字节
 * @param version 镜像版本
 * @return DRV_OK 成功；DRV_EINVAL 镜像容量无效；其他值表示存储失败
 */
drv_err_t xcp_fwu_storage_prepare(uint16_t image_id, uint32_t size, uint32_t version);
/** @brief 写入并持久化、验证一段固件。
 * @param offset 相对镜像起点字节偏移
 * @param data 输入数据，不可为 NULL
 * @param length 字节数
 * @return DRV_OK 表示可靠写入；其他值表示失败
 */
drv_err_t xcp_fwu_storage_write(uint32_t offset, const uint8_t *data, uint16_t length);
/** @brief 从持久存储读取数据。
 * @param offset 镜像相对偏移
 * @param data 输出缓冲区，不可为 NULL
 * @param length 字节数
 * @return DRV_OK 成功；其他值表示失败
 */
drv_err_t xcp_fwu_storage_read(uint32_t offset, uint8_t *data, uint16_t length);
/** @brief 检查实际镜像结构、目标与版本兼容性。
 * @param image_id 镜像标识
 * @param size 镜像字节数
 * @param version 镜像版本
 * @return DRV_OK 合格；其他值表示不合格或读取失败
 */
drv_err_t xcp_fwu_storage_validate(uint16_t image_id, uint32_t size, uint32_t version);
/** @brief 持久化候选镜像已验证标记。
 * @return DRV_OK 完成；其他值表示失败
 */
drv_err_t xcp_fwu_storage_mark_verified(void);
/** @brief 确认候选有效并持久化激活意图。
 * @return DRV_OK 完成；其他值表示失败
 * @note 平台必须保证失败不会留下可执行的激活标记；电源故障需由启动逻辑保证原子性。
 */
drv_err_t xcp_fwu_storage_mark_activate(void);
/** @brief 取消升级并持久化使候选镜像失效。
 * @return DRV_OK 已安全失效；其他值表示失败
 */
drv_err_t xcp_fwu_storage_invalidate(void);
#endif /* XCP_FWU_STORAGE_H */
