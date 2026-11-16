/**
* @file ws2812.c
* @brief 平台无关的 WS2812 像素管理实现
*
* 所属模块：WS2812 LED 驱动（像素管理层，不直接操作硬件寄存器）。
* 对应头文件：ws2812.h；依赖：ws2812_spi.h / ws2812_pwm.h。
*
* 本文件实现：
*   - 设备生命周期管理（ws2812_init + 后端 init + 像素缓冲清零）；
*   - 像素缓冲读写（set_pixel_rgb/hex / fill_rgb/hex / clear）；
*   - 后端调度与忙状态机（show → busy=1 → 后端 start → transfer_complete → busy=0）；
*   - 原子性完成标志（complete_pending + take_complete）；
*   - 修改+show 组合便捷接口（5 个 *_and_show 函数，复用基础接口）。
*
* 注意：所有后端上下文访问通过 void* + 强制类型转换实现，与 SPI/PWM 后端解耦。
*       busy / complete_pending 声明为 volatile，因为后端完成中断会异步写入。
*/
#include "ws2812.h"
#include "ws2812_opts.h"
#if WS2812_USE_PWM
#include "PWM/ws2812_pwm.h"
#else
#include "SPI/ws2812_spi.h"
#include "SPI/ws2812_phy_ch582m.h"
#endif

#include <string.h>

/* ===== 内部共享全局对象（由 WS2812_USE_PWM 编译期二选一） ===== */

#if WS2812_USE_PWM
static ws2812_pwm_t g_backend;                             /**< PWM 后端运行上下文（单实例，驱动内部管理） */
static uint16_t g_tx_buffer[WS2812_PWM_BUFFER_SIZE(WS2812_MAX_PIXELS, WS2812_PWM_CONFIG_RESET_SLOTS)]; /**< PWM DMA 比较值缓冲（单实例，uint16_t 元素） */
static uint8_t g_phy_context;                              /**< PWM PHY 平台上下文占位（PWM 后端无默认 CH582M PHY 实现） */
#else
static ws2812_spi_t g_backend;                             /**< SPI 后端运行上下文（单实例，驱动内部管理） */
static ws2812_phy_ch582m_t g_phy_context;                  /**< SPI CH582M PHY 运行上下文（单实例，含分频/初始化状态） */
static uint32_t g_tx_words[(WS2812_SPI_BUFFER_SIZE(WS2812_MAX_PIXELS,
                                                   WS2812_SPI_CONFIG_HZ,
                                                   WS2812_SPI_CONFIG_RESET_US) + 3U) / 4U]; /**< SPI DMA 发送缓冲（uint32_t 数组保证 4 字节对齐，CH582M SPI DMA 硬性约束） */
#endif

/* ===== SPI/PWM 后端共享：颜色顺序通道提取 ===== */

/**
 * @brief  按指定颜色顺序提取像素的 3 通道值（SPI/PWM 后端通过 extern 共享）
 *
 * 应用层始终以 R/G/B 逻辑顺序写入 pixels，实际线上顺序由本函数按 order 重排。
 * order=GRB（WS2812 默认）时输出 [G, R, B]。
 *
 * @param pixel  输入像素（逻辑 R/G/B，非 NULL）
 * @param order  颜色字节序（合法范围 0..WS2812_ORDER_BGR）
 * @param channels  输出 3 通道数组（[0]=MSB 先发送, [2]=LSB 后发送，长度至少 3）
 */
void ordered_channels(const ws2812_rgb_t *pixel, ws2812_color_order_t order, uint8_t channels[3])
{
    switch (order)
    {
    case WS2812_ORDER_RGB:
        channels[0] = pixel->r;
        channels[1] = pixel->g;
        channels[2] = pixel->b;
        break;
    case WS2812_ORDER_RBG:
        channels[0] = pixel->r;
        channels[1] = pixel->b;
        channels[2] = pixel->g;
        break;
    case WS2812_ORDER_GBR:
        channels[0] = pixel->g;
        channels[1] = pixel->b;
        channels[2] = pixel->r;
        break;
    case WS2812_ORDER_BRG:
        channels[0] = pixel->b;
        channels[1] = pixel->r;
        channels[2] = pixel->g;
        break;
    case WS2812_ORDER_BGR:
        channels[0] = pixel->b;
        channels[1] = pixel->g;
        channels[2] = pixel->r;
        break;
    case WS2812_ORDER_GRB:
    default:
        channels[0] = pixel->g;
        channels[1] = pixel->r;
        channels[2] = pixel->b;
        break;
    }
}

/* ===== 后端配置调度（SPI/PWM 二选一，由 WS2812_USE_PWM 决定） ===== */

/**
 * @brief  绑定并校验后端配置（内部单例 g_backend + 编译时宏参数）
 *
 * 根据编译宏 WS2812_USE_PWM 选择构造 ws2812_pwm_config_t 或 ws2812_spi_config_t，
 * 并调用对应后端的 configure 函数。缓冲容量、时序参数均取 ws2812_opts.h 所包含的时序默认值
 * （或编译期 -D 覆盖值）。
 *
 * @param pixel_count  灯珠数量（1..WS2812_MAX_PIXELS）
 * @return WS2812_OK 配置成功；WS2812_RET_PARAM / RET_BUFFER 等后端返回码
 */
static ws2812_ret_t backend_configure(uint16_t pixel_count)
{
#if WS2812_USE_PWM
    ws2812_pwm_config_t config = {
        &g_phy_context,
        g_tx_buffer,
        sizeof(g_tx_buffer) / sizeof(g_tx_buffer[0]),
        WS2812_PWM_CONFIG_PERIOD_TICKS,
        WS2812_PWM_CONFIG_T0H_TICKS,
        WS2812_PWM_CONFIG_T1H_TICKS,
        WS2812_PWM_CONFIG_RESET_SLOTS,
    };
    return ws2812_pwm_configure(&g_backend, &config, pixel_count);
#else
    ws2812_spi_config_t config = {
        &g_phy_context,
        (uint8_t *)g_tx_words,
        sizeof(g_tx_words),
        WS2812_SPI_CONFIG_HZ,
        WS2812_SPI_CONFIG_RESET_US,
    };
    return ws2812_spi_configure(&g_backend, &config, pixel_count);
#endif
}

/* ===== 内部辅助函数 ===== */

/**
 * @brief  统一校验设备句柄是否就绪（非空 + 已初始化）
 *
 * 本层几乎所有对外函数都先调 check_ready。ws2812_show 额外检查 busy。
 * init 成功后 pixels 指针不修改，不再校验 pixels==NULL。
 *
 * @param dev  设备句柄
 * @return WS2812_OK 就绪；WS2812_RET_NULL 指针空；WS2812_RET_PARAM 未初始化
 */
static ws2812_ret_t check_ready(const ws2812_t *dev)
{
    if (dev == NULL)
    {
        return WS2812_RET_NULL;
    }
    if (dev->initialized == 0U)
    {
        return WS2812_RET_PARAM;
    }
    return WS2812_OK;
}

/**
 * @brief  无校验单像素写入（仅 *_and_show 便捷接口内部使用）
 *
 * 内部私有函数：便捷接口已在入口做过一次 check_ready + 越界检查后直接调用，避免基础 API 重复判定。
 * 调用方必须确保：dev 非 NULL、已初始化、index < dev->pixel_count。
 *
 * @param dev  已校验的设备句柄
 * @param index  像素索引（已校验 < pixel_count）
 * @param r  红（0..255）
 * @param g  绿（0..255）
 * @param b  蓝（0..255）
 */
static inline void set_pixel_rgb_raw(ws2812_t *dev, uint16_t index, uint8_t r, uint8_t g, uint8_t b)
{
    dev->pixels[index].r = r;
    dev->pixels[index].g = g;
    dev->pixels[index].b = b;
}

/**
 * @brief  无校验全像素填充（仅 *_and_show 便捷接口内部使用）
 *
 * 调用方需确保 dev 非 NULL、已初始化。
 *
 * @param dev  已校验的设备句柄
 * @param r  红（0..255）
 * @param g  绿（0..255）
 * @param b  蓝（0..255）
 */
static inline void fill_rgb_raw(ws2812_t *dev, uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t i;
    for (i = 0U; i < dev->pixel_count; ++i)
    {
        set_pixel_rgb_raw(dev, i, r, g, b);
    }
}

/* ===== 传输完成回调（ISR 中调用） ===== */

/**
 * @brief  传输完成回调（由后端 DMA/SPI 完成中断调用）
 *
 * 清除 busy 标志，置位 complete_pending。ISR 中安全，内部无阻塞操作。
 * 若 dev 为空或 busy 已为 0（重复调用），直接 return 忽略。
 *
 * @param dev  设备句柄
 */
void ws2812_transfer_complete(ws2812_t *dev)
{
    if ((dev == NULL) || (dev->busy == 0U))
    {
        return;
    }
    dev->busy = 0U;
    dev->complete_pending = 1U;
}

/* ===== 生命周期 ===== */

/**
 * @brief  初始化 WS2812 设备句柄
 *
 * 校验 config → memset(dev,0) → 拷贝字段 → 调后端 init → 清空像素缓冲 → initialized=1。
 * 后端 init 失败时回滚 memset(dev,0)，保证 dev 处于可重新 init 的干净状态。
 *
 * @param dev  输出设备句柄
 * @param config  初始化配置（pixels、pixel_count 和 color_order 必须有效）
 * @return WS2812_OK / RET_NULL / RET_PARAM / 后端返回码
 */
ws2812_ret_t ws2812_init(ws2812_t *dev, const ws2812_config_t *config)
{
    ws2812_ret_t ret;

    if ((dev == NULL) || (config == NULL))
    {
        return WS2812_RET_NULL;
    }
    if ((config->pixels == NULL) || (config->pixel_count == 0U) ||
        (config->pixel_count > WS2812_MAX_PIXELS) || !(config->color_order <= WS2812_ORDER_BGR))
    {
        return WS2812_RET_PARAM;
    }

    memset(dev, 0, sizeof(*dev));
    dev->pixels = config->pixels;
    dev->pixel_count = config->pixel_count;
    dev->color_order = config->color_order;
    ret = backend_configure(dev->pixel_count);
    if (ret != WS2812_OK)
    {
        memset(dev, 0, sizeof(*dev));
        return ret;
    }

#if WS2812_USE_PWM
    ret = ws2812_pwm_backend_init(&g_backend);
#else
    ret = ws2812_spi_backend_init(&g_backend);
#endif
    if (ret != WS2812_OK)
    {
        memset(dev, 0, sizeof(*dev));
        return ret;
    }

    memset(dev->pixels, 0, (size_t)dev->pixel_count * sizeof(dev->pixels[0]));
    dev->initialized = 1U;
    return WS2812_OK;
}

/* ===== 像素修改 ===== */

/**
 * @brief  设置单个像素的 RGB 值（不触发传输）
 * @param dev  已初始化设备句柄
 * @param index  像素索引（0 基）
 * @param r/g/b  RGB 值（0..255）
 * @return WS2812_OK / RET_RANGE / RET_PARAM / RET_NULL
 */
ws2812_ret_t ws2812_set_pixel_rgb(ws2812_t *dev, uint16_t index, uint8_t r, uint8_t g, uint8_t b)
{
    ws2812_ret_t ret = check_ready(dev);

    if (ret != WS2812_OK)
    {
        return ret;
    }
    if (index >= dev->pixel_count)
    {
        return WS2812_RET_RANGE;
    }
    dev->pixels[index].r = r;
    dev->pixels[index].g = g;
    dev->pixels[index].b = b;
    return WS2812_OK;
}

/**
 * @brief  设置单个像素（24 位十六进制颜色 0xRRGGBB）
 * @param dev  已初始化设备句柄
 * @param index  像素索引
 * @param rgb  24 位颜色值
 * @return 同 ws2812_set_pixel_rgb
 */
ws2812_ret_t ws2812_set_pixel_hex(ws2812_t *dev, uint16_t index, uint32_t rgb)
{
    return ws2812_set_pixel_rgb(dev, index, (uint8_t)((rgb >> 16) & 0xFFU), (uint8_t)((rgb >> 8) & 0xFFU),
                                (uint8_t)(rgb & 0xFFU));
}

/**
 * @brief  将全部像素填充为指定 RGB 值（不触发传输）
 * @param dev  已初始化设备句柄
 * @param r/g/b  RGB 值
 * @return WS2812_OK / RET_PARAM / RET_NULL
 */
ws2812_ret_t ws2812_fill_rgb(ws2812_t *dev, uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t i;
    ws2812_ret_t ret = check_ready(dev);

    if (ret != WS2812_OK)
    {
        return ret;
    }
    for (i = 0U; i < dev->pixel_count; ++i)
    {
        dev->pixels[i].r = r;
        dev->pixels[i].g = g;
        dev->pixels[i].b = b;
    }
    return WS2812_OK;
}

/**
 * @brief  将全部像素填充为指定十六进制颜色（不触发传输）
 * @param dev  已初始化设备句柄
 * @param rgb  24 位颜色值
 * @return 同 ws2812_fill_rgb
 */
ws2812_ret_t ws2812_fill_hex(ws2812_t *dev, uint32_t rgb)
{
    return ws2812_fill_rgb(dev, (uint8_t)((rgb >> 16) & 0xFFU), (uint8_t)((rgb >> 8) & 0xFFU), (uint8_t)(rgb & 0xFFU));
}

/**
 * @brief  清空全部像素（填充黑色 0,0,0，不触发传输）
 * @param dev  已初始化设备句柄
 * @return 同 ws2812_fill_rgb
 */
ws2812_ret_t ws2812_clear(ws2812_t *dev)
{
    return ws2812_fill_rgb(dev, 0U, 0U, 0U);
}

/* ===== 传输控制 ===== */

/**
 * @brief  触发一次后端传输（异步，立即返回）
 *
 * 忙状态机：busy=0 → 置 busy=1, complete_pending=0 → 调后端 start → 后端 DMA 完成中断 →
 *           transfer_complete → busy=0, complete_pending=1 → 主循环 take_complete 清零。
 * 后端 start 返回非 OK 时，立即清 busy，可立即重试。
 *
 * @param dev  已初始化设备句柄
 * @return WS2812_OK / RET_BUSY / RET_PARAM / RET_NULL / 后端返回码
 */
ws2812_ret_t ws2812_show(ws2812_t *dev)
{
    ws2812_ret_t ret = check_ready(dev);

    if (ret != WS2812_OK)
    {
        return ret;
    }
    if (dev->busy != 0U)
    {
        return WS2812_RET_BUSY;
    }

    dev->busy = 1U;
    dev->complete_pending = 0U;
#if WS2812_USE_PWM
    ret = ws2812_pwm_backend_start(&g_backend, dev->pixels, dev->pixel_count,
                                   dev->color_order, dev);
#else
    ret = ws2812_spi_backend_start(&g_backend, dev->pixels, dev->pixel_count,
                                   dev->color_order, dev);
#endif
    if (ret != WS2812_OK)
    {
        dev->busy = 0U;
    }
    return ret;
}

/**
 * @brief  查询传输是否忙
 * @param dev  设备句柄
 * @return 1=后端传输中；0=空闲（dev 为 NULL 也返回 0）
 */
uint8_t ws2812_is_busy(const ws2812_t *dev)
{
    return (dev != NULL) ? dev->busy : 0U;
}

/**
 * @brief  原子性取出并清除 complete_pending 标志
 *
 * 典型用法：ISR 中 transfer_complete 置位 → 主循环 take_complete 取出并清零。
 *
 * @param dev  设备句柄
 * @return 1=自上次取出以来有传输完成；0=未完成
 */
uint8_t ws2812_take_complete(ws2812_t *dev)
{
    uint8_t pending;

    if (dev == NULL)
    {
        return 0U;
    }
    pending = dev->complete_pending;
    dev->complete_pending = 0U;
    return pending;
}

/* ===== 便捷接口：修改 + show 一步完成 ===== */
/* 策略：一次 check_ready + raw 像素修改 + 一次 show（跳过基础接口的重复校验）。*/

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
ws2812_ret_t ws2812_set_pixel_rgb_and_show(ws2812_t *dev, uint16_t index, uint8_t r, uint8_t g, uint8_t b)
{
    ws2812_ret_t ret = check_ready(dev);
    if (ret != WS2812_OK)
    {
        return ret;
    }
    if (index >= dev->pixel_count)
    {
        return WS2812_RET_RANGE;
    }
    set_pixel_rgb_raw(dev, index, r, g, b);
    return ws2812_show(dev);
}

/**
 * @brief  设置单像素十六进制颜色并立即触发传输
 * @param dev  已初始化设备句柄
 * @param index  像素索引（0 基）
 * @param rgb  24 位颜色（0xRRGGBB）
 * @return 同 ws2812_set_pixel_rgb_and_show
 */
ws2812_ret_t ws2812_set_pixel_hex_and_show(ws2812_t *dev, uint16_t index, uint32_t rgb)
{
    return ws2812_set_pixel_rgb_and_show(dev, index,
                                          (uint8_t)((rgb >> 16) & 0xFFU),
                                          (uint8_t)((rgb >> 8) & 0xFFU),
                                          (uint8_t)(rgb & 0xFFU));
}

/**
 * @brief  填充全部像素为指定 RGB 并立即触发传输
 * @param dev  已初始化设备句柄
 * @param r  红（0..255）
 * @param g  绿（0..255）
 * @param b  蓝（0..255）
 * @return WS2812_OK 成功；WS2812_RET_PARAM / NULL / BUSY / 后端返回码
 */
ws2812_ret_t ws2812_fill_rgb_and_show(ws2812_t *dev, uint8_t r, uint8_t g, uint8_t b)
{
    ws2812_ret_t ret = check_ready(dev);
    if (ret != WS2812_OK)
    {
        return ret;
    }
    fill_rgb_raw(dev, r, g, b);
    return ws2812_show(dev);
}

/**
 * @brief  填充全部像素为指定十六进制颜色并立即触发传输
 * @param dev  已初始化设备句柄
 * @param rgb  24 位颜色（0xRRGGBB）
 * @return 同 ws2812_fill_rgb_and_show
 */
ws2812_ret_t ws2812_fill_hex_and_show(ws2812_t *dev, uint32_t rgb)
{
    return ws2812_fill_rgb_and_show(dev,
                                     (uint8_t)((rgb >> 16) & 0xFFU),
                                     (uint8_t)((rgb >> 8) & 0xFFU),
                                     (uint8_t)(rgb & 0xFFU));
}

/**
 * @brief  清空全部像素（黑色）并立即触发传输
 * @param dev  已初始化设备句柄
 * @return 同 ws2812_fill_rgb_and_show
 */
ws2812_ret_t ws2812_clear_and_show(ws2812_t *dev)
{
    return ws2812_fill_rgb_and_show(dev, 0U, 0U, 0U);
}
