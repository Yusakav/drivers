/**
* @file ws2812.h
* @brief 平台无关的 WS2812 像素管理对外接口声明
*
* 所属模块：WS2812 LED 驱动（像素管理层，不直接操作硬件）。
* 底层后端：SPI 后端（ws2812_spi.h / ws2812_spi.c）或 PWM 后端（ws2812_pwm.h / ws2812_pwm.c），
*           由 ws2812_opts.h 的 WS2812_USE_PWM / WS2812_USE_SPI 在编译期互斥选择。
*
* 分层职责：
*   - 本层（ws2812.{h,c}）：像素缓冲管理、颜色顺序映射、后端调度、忙状态机；
*   - 后端层：时序生成（SPI 发送 0 码/1 码、PWM 占空比 + DMA）。
*
* 使用约定：
*   1. 构造 ws2812_config_t（像素数组 + 数量 + 颜色顺序 + 后端 + 后端上下文）；
*   2. 调用 ws2812_init() 初始化（内部自动调用后端 init 并清空像素缓冲）；
*   3. 修改像素（set / fill / clear）→ ws2812_show() 触发传输；
*   4. 传输完成中断中调用 ws2812_transfer_complete()；
*   5. 主循环轮询 ws2812_is_busy() 或 ws2812_take_complete() 同步。
*/
#ifndef WS2812_H
#define WS2812_H

#include "ws2812_opts.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ===== 返回码枚举 ===== */

/** @brief 返回码（负值表示错误） */
typedef enum
{
    WS2812_OK = 0,                  /**< 成功 */
    WS2812_RET_NULL = -1,           /**< 空指针参数（dev/config/pixels 为 NULL） */
    WS2812_RET_PARAM = -2,          /**< 参数非法（未初始化 / 配置越界 / 颜色顺序非法） */
    WS2812_RET_RANGE = -3,          /**< 像素索引越界（index >= pixel_count） */
    WS2812_RET_BUFFER = -4,         /**< 后端发送缓冲不足（< 帧大小） */
    WS2812_RET_BUSY = -5,           /**< 传输忙中（上一帧 DMA 未完成） */
    WS2812_RET_IO = -6,             /**< 后端 IO 错误（PHY init/transmit 返回非 0） */
} ws2812_ret_t;

/* ===== 颜色顺序枚举 ===== */

/** @brief 颜色字节序（WS2812 默认 GRB，部分兼容灯珠使用 RGB/BGR 等） */
typedef enum
{
    WS2812_ORDER_GRB = 0,   /**< GRB（WS2812 默认，线上顺序 绿→红→蓝） */
    WS2812_ORDER_RGB,       /**< RGB（线上顺序 红→绿→蓝） */
    WS2812_ORDER_RBG,       /**< RBG（线上顺序 红→蓝→绿） */
    WS2812_ORDER_GBR,       /**< GBR（线上顺序 绿→蓝→红） */
    WS2812_ORDER_BRG,       /**< BRG（线上顺序 蓝→红→绿） */
    WS2812_ORDER_BGR,       /**< BGR（线上顺序 蓝→绿→红） */
} ws2812_color_order_t;

/* ===== 数据结构 ===== */

/** @brief 单像素 RGB 值（应用层写入时的逻辑颜色，实际线上顺序由 color_order 决定） */
typedef struct
{
    uint8_t r;   /**< 红通道亮度（0..255，0=灭，255=最亮） */
    uint8_t g;   /**< 绿通道亮度（0..255，0=灭，255=最亮） */
    uint8_t b;   /**< 蓝通道亮度（0..255，0=灭，255=最亮） */
} ws2812_rgb_t;

/** @brief 初始化配置（由应用层构造，传入 ws2812_init） */
typedef struct
{
    ws2812_rgb_t *pixels;           /**< 像素缓冲数组（应用层分配，本层不 malloc，仅读写） */
    uint16_t pixel_count;           /**< 像素数量（1..WS2812_MAX_PIXELS，≤ 数组长度） */
    ws2812_color_order_t color_order; /**< 颜色字节序（GRB/RGB/...，非法值 init 返回 RET_PARAM） */
} ws2812_config_t;

/** @brief WS2812 设备运行句柄（由 ws2812_init 填充，字段私有，应用只通过 API 访问） */
typedef struct ws2812_t
{
    ws2812_rgb_t *pixels;           /**< 像素缓冲数组（同 config->pixels，init 后不修改） */
    uint16_t pixel_count;           /**< 像素数量（init 后不修改） */
    ws2812_color_order_t color_order; /**< 颜色字节序（init 后不修改） */
    volatile unsigned busy : 1;          /**< [Bit0] 传输忙标志（1=后端 DMA/SPI 传输中，ISR 异步清零） */
    volatile unsigned complete_pending : 1; /**< [Bit1] 完成挂起标志（transfer_complete 置位，take_complete 原子清零） */
    volatile unsigned initialized : 1;            /**< [Bit2] 初始化完成标志（1=已调 ws2812_init 成功，未 init 调用 API 返回 RET_PARAM） */
} ws2812_t;

/* ===== 生命周期 ===== */

/**
 * @brief  初始化 WS2812 设备句柄
 *
 * 调用后端 backend_init、清空像素缓冲、置 initialized=1。
 * 失败时自动 memset(dev, 0) 回滚，保证 dev 处于可重新 init 的干净状态。
 *
 * @param dev  输出设备句柄（由调用者分配）
 * @param config  初始化配置（pixels、pixel_count 和 color_order 必须有效）
 * @return WS2812_OK 成功；WS2812_RET_NULL / PARAM / 后端返回码
 */
ws2812_ret_t ws2812_init(ws2812_t *dev, const ws2812_config_t *config);

/* ===== 像素修改 ===== */

/**
 * @brief  设置单个像素的 RGB 值（不触发传输）
 *
 * @param dev  已初始化设备句柄
 * @param index  像素索引（0 基）
 * @param r  红（0..255）
 * @param g  绿（0..255）
 * @param b  蓝（0..255）
 * @return WS2812_OK 成功；WS2812_RET_RANGE / PARAM / NULL
 */
ws2812_ret_t ws2812_set_pixel_rgb(ws2812_t *dev, uint16_t index, uint8_t r, uint8_t g, uint8_t b);

/**
 * @brief  设置单个像素（24 位十六进制颜色，0xRRGGBB）
 * @param dev  已初始化设备句柄
 * @param index  像素索引
 * @param rgb  24 位颜色（bit23..16=R, bit15..8=G, bit7..0=B）
 * @return 同 ws2812_set_pixel_rgb
 */
ws2812_ret_t ws2812_set_pixel_hex(ws2812_t *dev, uint16_t index, uint32_t rgb);

/**
 * @brief  将全部像素填充为指定 RGB 值（不触发传输）
 * @param dev  已初始化设备句柄
 * @param r  红（0..255）
 * @param g  绿（0..255）
 * @param b  蓝（0..255）
 * @return WS2812_OK 成功；WS2812_RET_PARAM / RET_NULL
 */
ws2812_ret_t ws2812_fill_rgb(ws2812_t *dev, uint8_t r, uint8_t g, uint8_t b);

/**
 * @brief  将全部像素填充为指定十六进制颜色（不触发传输）
 * @param dev  已初始化设备句柄
 * @param rgb  24 位颜色（0xRRGGBB，bit23..16=R, bit15..8=G, bit7..0=B）
 * @return WS2812_OK 成功；WS2812_RET_PARAM / RET_NULL
 */
ws2812_ret_t ws2812_fill_hex(ws2812_t *dev, uint32_t rgb);

/**
 * @brief  清空全部像素（填充黑色 0,0,0，不触发传输）
 * @param dev  已初始化设备句柄
 * @return WS2812_OK 成功；WS2812_RET_PARAM / RET_NULL
 */
ws2812_ret_t ws2812_clear(ws2812_t *dev);

/* ===== 传输控制 ===== */

/**
 * @brief  触发一次后端传输（异步，立即返回）
 *
 * 设置 busy=1，调用后端 backend_start 启动 DMA/SPI 发送。
 * 传输完成时，后端中断应调用 ws2812_transfer_complete() 清除 busy。
 *
 * @param dev  已初始化设备句柄
 * @return WS2812_OK 成功启动；WS2812_RET_BUSY 上一帧未传完；WS2812_RET_PARAM / NULL / 后端返回码
 */
ws2812_ret_t ws2812_show(ws2812_t *dev);

/**
 * @brief  传输完成回调（由后端 DMA/SPI 完成中断调用）
 *
 * 清除 busy 标志，置位 complete_pending。ISR 中安全，内部无阻塞操作。
 * 若 dev 为空或 busy 已为 0（重复调用），直接 return 忽略。
 *
 * @param dev  设备句柄
 */
void ws2812_transfer_complete(ws2812_t *dev);

/**
 * @brief  查询传输是否忙
 * @param dev  设备句柄（为 NULL 返回 0）
 * @return 1=后端传输中；0=空闲（可调用 show）
 */
uint8_t ws2812_is_busy(const ws2812_t *dev);

/**
 * @brief  原子性取出并清除 complete_pending 标志
 *
 * 典型用法：ISR 中 transfer_complete 置位 → 主循环 take_complete 取出并清零。
 *
 * @param dev  设备句柄（为 NULL 返回 0）
 * @return 1=自上次取出以来有传输完成；0=未完成
 */
uint8_t ws2812_take_complete(ws2812_t *dev);

/* ===== 便捷接口：修改 + show 一步完成 ===== */

/**
 * @brief  设置单像素 RGB 并立即触发传输（一步完成，避免双重校验）
 *
 * 内部做一次 check_ready → 越界检查 → 像素写入 → show
 *
 * @param dev  已初始化设备句柄
 * @param index  像素索引（0 基）
 * @param r  红（0..255）
 * @param g  绿（0..255）
 * @param b  蓝（0..255）
 * @return WS2812_OK 成功；WS2812_RET_RANGE / PARAM / NULL / BUSY / 后端返回码
 */
ws2812_ret_t ws2812_set_pixel_rgb_and_show(ws2812_t *dev, uint16_t index, uint8_t r, uint8_t g, uint8_t b);

/**
 * @brief  设置单像素十六进制颜色并立即触发传输
 * @param dev  已初始化设备句柄
 * @param index  像素索引（0 基）
 * @param rgb  24 位颜色（0xRRGGBB）
 * @return 同 ws2812_set_pixel_rgb_and_show
 */
ws2812_ret_t ws2812_set_pixel_hex_and_show(ws2812_t *dev, uint16_t index, uint32_t rgb);

/**
 * @brief  填充全部像素为指定 RGB 并立即触发传输
 * @param dev  已初始化设备句柄
 * @param r  红（0..255）
 * @param g  绿（0..255）
 * @param b  蓝（0..255）
 * @return WS2812_OK 成功；WS2812_RET_PARAM / NULL / BUSY / 后端返回码
 */
ws2812_ret_t ws2812_fill_rgb_and_show(ws2812_t *dev, uint8_t r, uint8_t g, uint8_t b);

/**
 * @brief  填充全部像素为指定十六进制颜色并立即触发传输
 * @param dev  已初始化设备句柄
 * @param rgb  24 位颜色（0xRRGGBB）
 * @return 同 ws2812_fill_rgb_and_show
 */
ws2812_ret_t ws2812_fill_hex_and_show(ws2812_t *dev, uint32_t rgb);

/**
 * @brief  清空全部像素（黑色）并立即触发传输
 * @param dev  已初始化设备句柄
 * @return 同 ws2812_fill_rgb_and_show
 */
ws2812_ret_t ws2812_clear_and_show(ws2812_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* WS2812_H */
