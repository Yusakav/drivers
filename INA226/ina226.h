/**
 * @file ina226.h
 * @brief INA226 寄存器协议和测量接口
 */
#ifndef INA226_H
#define INA226_H
#include <stdint.h>
#include "../common/drv_errno.h"
/** @brief 测量结果；各寄存器依次读取，连续转换时不保证同一转换周期。 */
typedef struct {
    float bus_v; /**< 总线电压 V */
    float shunt_v; /**< 分流电压 V */
    float current_a; /**< 电流 A */
    float power_w; /**< 功率 W */
    uint16_t alert; /**< Mask/Enable 寄存器原始值 */
} ina226_measurement_t;
/**
 * @brief 读取制造商及芯片 ID
 * @param manufacturer 输出制造商 ID，不可为 NULL
 * @param die 输出芯片 ID，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t ina226_read_id(uint16_t *manufacturer, uint16_t *die);
/**
 * @brief 验证两个 ID（芯片 ID 支持 2260 和 2261）
 * @return DRV_OK 匹配；DRV_ERROR 不匹配；其他错误来自 PHY
 */
drv_err_t ina226_check_id(void);
/**
 * @brief 设置平均次数、总线及分流转换时间和工作模式
 * @param average 平均次数编码 0..7，分别为 1、4、16、64、128、256、512、1024
 * @param bus_time 总线转换时间编码 0..7：140、204、332、588、1100、2116、4156、8244 us
 * @param shunt_time 分流转换时间编码，同 bus_time
 * @param mode 工作模式寄存器编码 0..7
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t ina226_configure(uint8_t average, uint8_t bus_time, uint8_t shunt_time, uint8_t mode);
/**
 * @brief 计算并写入电流校准值
 * @param shunt_ohm 分流电阻，单位欧姆，必须大于零
 * @param current_lsb_a 期望电流 LSB，单位 A，必须大于零
 * @return DRV_OK 成功；DRV_EINVAL 参数或校准值超范围；其他错误来自 PHY
 * @note 以量化后的校准值计算实际 LSB；设备复位后必须重新校准。
 */
drv_err_t ina226_calibrate(float shunt_ohm, float current_lsb_a);
/**
 * @brief 读取总线电压
 * @param value 输出值，单位 V，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t ina226_read_bus_voltage(float *value);
/**
 * @brief 读取分流电压
 * @param value 输出值，单位 V，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t ina226_read_shunt_voltage(float *value);
/**
 * @brief 读取电流
 * @param value 输出值，单位 A，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 尚未校准；其他错误来自 PHY
 */
drv_err_t ina226_read_current(float *value);
/**
 * @brief 读取功率
 * @param value 输出值，单位 W，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 尚未校准；其他错误来自 PHY
 */
drv_err_t ina226_read_power(float *value);
/**
 * @brief 读取 Mask/Enable 寄存器（读取可能清除锁存标志）
 * @param status 输出原始状态位，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自 PHY
 */
drv_err_t ina226_read_alert(uint16_t *status);
/**
 * @brief 依次读取所有测量寄存器及 Alert 状态
 * @param measurement 输出结果，不可为 NULL；失败时保持不变
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 尚未校准；其他错误来自 PHY
 * @note 连续模式下各寄存器可能来自不同转换周期；读取 Alert 可能清除锁存标志。
 */
drv_err_t ina226_read_measurement(ina226_measurement_t *measurement);
#endif /* INA226_H */
