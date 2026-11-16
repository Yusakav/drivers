/** @file xcp_fwu_link.h
 * @brief 模块端 FWU 与 XCP 扩展消息的单实例绑定。
 */
#ifndef XCP_FWU_LINK_H
#define XCP_FWU_LINK_H
#include <stdint.h>
#include "../common/drv_errno.h"
/** @brief 注册 FWU 请求接收区并初始化 FWU。
 * @param request_buffer 由调用者提供的缓冲区，不能与 PHY DMA 缓冲区重叠
 * @param capacity 缓冲区容量，至少 264 字节
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自链路
 * @note 先初始化模块端 XCP 链路；此适配器独占扩展消息接收和发送事件。
 */
drv_err_t xcp_fwu_link_init(uint8_t *request_buffer, uint16_t capacity);
/** @brief 处理链路事件并驱动 FWU 请求及响应。
 * @return DRV_OK 完成；DRV_EBUSY 链路忙，稍后再调；其他值表示失败
 * @note 所有链路入口调用后、交付下一帧前调用本函数；存储操作是同步的。断线必须先调用本函数处理 DOWN 状态，再重新初始化链路。不要由其他代码消费扩展或复位开始/完成事件，亦不要并发发送其他扩展消息。
 */
drv_err_t xcp_fwu_link_proc(void);
#endif /* XCP_FWU_LINK_H */
