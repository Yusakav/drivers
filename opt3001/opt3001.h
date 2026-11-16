/** @file opt3001.h
 * @brief OPT3001 光照传感器接口。
 */
#ifndef OPT3001_H
#define OPT3001_H
#include <stdint.h>
#include "../common/drv_errno.h"
#define OPT3001_STATUS_OVF 0x0100U /**< 溢出标志 */
#define OPT3001_STATUS_READY 0x0080U /**< 转换完成标志，读取配置后清除 */
#define OPT3001_STATUS_HIGH 0x0040U /**< 高限标志 */
#define OPT3001_STATUS_LOW 0x0020U /**< 低限标志 */
/** @brief 配置寄存器可写字段。
 * @note 范围与模式使用数据手册中的编码，未列出的状态位只读。
 */
typedef struct {
    uint8_t range; /**< RN：0..11 固定范围，12 自动 */
    uint8_t conversion_800ms; /**< CT：0 为 100 ms，1 为 800 ms */
    uint8_t mode; /**< M：0 关闭，1 单次，2 或 3 连续 */
    uint8_t latch; /**< L：0 透明滞回，1 锁存窗口 */
    uint8_t polarity; /**< POL：0 低电平有效，1 高电平有效 */
    uint8_t mask_exponent; /**< ME：1 时结果指数屏蔽，适用于手动范围 */
    uint8_t fault_count; /**< FC：0..3 对应 1、2、4、8 次 */
} opt3001_config_t;
/** @brief 读取制造商及器件 ID。
 * @param manufacturer 输出制造商 ID，不可为 NULL
 * @param device 输出器件 ID，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t opt3001_read_id(uint16_t *manufacturer, uint16_t *device);
/** @brief 校验制造商及器件 ID。
 * @return DRV_OK 匹配；DRV_ERROR 不匹配；其他错误来自 PHY
 */
drv_err_t opt3001_check_id(void);
/** @brief 写入配置并启动所选工作模式。
 * @param config 配置，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 * @note 写入会中止正在进行的转换；不读取配置寄存器以避免清除状态。
 */
drv_err_t opt3001_configure(const opt3001_config_t *config);
/** @brief 读取配置和状态。
 * @param value 输出原始配置寄存器，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 * @note 读取清除 CRF；锁存模式下还清除 FH、FL 和 INT。
 */
drv_err_t opt3001_read_status(uint16_t *value);
/** @brief 读取原始结果寄存器。
 * @param value 输出 16 位结果，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t opt3001_read_result(uint16_t *value);
/** @brief 将结果转换为 lux。
 * @param raw 结果寄存器值
 * @param config 采集时使用的配置，不可为 NULL
 * @param lux 输出 lux，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数或指数无效
 * @note ME=1 时使用配置的固定范围；溢出须另查状态 OVF。
 */
drv_err_t opt3001_result_to_lux(uint16_t raw, const opt3001_config_t *config, float *lux);
/** @brief 写入低限或高限寄存器。
 * @param high 0 为低限，1 为高限
 * @param exponent 指数编码 0..11；低限可用 12..15 启用转换完成中断模式
 * @param mantissa 12 位尾数
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 * @note 阈值为 0.01 * 2^exponent * mantissa lux；转换完成模式不作普通低限使用。
 */
drv_err_t opt3001_write_limit(uint8_t high, uint8_t exponent, uint16_t mantissa);
/** @brief 读取低限或高限寄存器。
 * @param high 0 为低限，1 为高限
 * @param value 输出原始 16 位阈值，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t opt3001_read_limit(uint8_t high, uint16_t *value);
#endif /* OPT3001_H */
