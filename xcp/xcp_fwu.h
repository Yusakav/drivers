/** @file xcp_fwu.h
 * @brief XCP-FWU V0.5 模块端同步业务处理。
 */
#ifndef XCP_FWU_H
#define XCP_FWU_H
#include <stdint.h>
#include "../common/drv_errno.h"
#define XCP_FWU_BEGIN 0x01U /**< 开始升级 */
#define XCP_FWU_DATA 0x02U /**< 写入数据 */
#define XCP_FWU_END 0x03U /**< 验证完成 */
#define XCP_FWU_ACTIVATE 0x04U /**< 准备激活 */
#define XCP_FWU_QUERY 0x05U /**< 查询当前状态 */
#define XCP_FWU_ABORT 0x06U /**< 取消升级 */
/** @brief 业务响应状态。 */
typedef enum {
    XCP_FWU_OK = 0, /**< 成功 */
    XCP_FWU_BUSY = 1, /**< 忙 */
    XCP_FWU_INVALID_STATE = 2, /**< 状态错误 */
    XCP_FWU_INVALID_PARAM = 3, /**< 参数错误 */
    XCP_FWU_OFFSET_ERROR = 4, /**< 偏移不匹配 */
    XCP_FWU_WRITE_ERROR = 5, /**< 存储错误 */
    XCP_FWU_CRC_ERROR = 6, /**< CRC 错误 */
    XCP_FWU_IMAGE_INVALID = 7, /**< 镜像不合格 */
    XCP_FWU_VERIFIED_STATUS = 8, /**< 验证完成 */
    XCP_FWU_NOT_SUPPORTED = 9 /**< 不支持目标或操作 */
} xcp_fwu_status_t;
/** @brief 模块升级状态。 */
typedef enum {
    XCP_FWU_IDLE, /**< 空闲 */
    XCP_FWU_PREPARING, /**< 同步准备存储 */
    XCP_FWU_RECEIVING, /**< 接收固件 */
    XCP_FWU_VERIFYING, /**< 同步验证 */
    XCP_FWU_VERIFIED, /**< 已验证 */
    XCP_FWU_ACTIVATING, /**< 激活意图已持久化 */
    XCP_FWU_ERROR /**< 错误，需安全失效和恢复 */
} xcp_fwu_state_t;
/** @brief 初始化业务状态。
 * @return 无
 * @note 仅在启动时调用；既有候选镜像的持久化恢复策略由平台负责。
 */
void xcp_fwu_init(void);
/** @brief 处理一个完整的 FW_UPDATE_REQUEST 载荷并构造响应。
 * @param request 载荷，不可为 NULL
 * @param length 请求字节数
 * @param response 输出缓冲，不可为 NULL，容量至少 12 字节
 * @param capacity 输出缓冲容量
 * @param response_length 输出响应长度，不可为 NULL
 * @return DRV_OK 响应已构造；DRV_EINVAL 参数错误；DRV_EBUSY 前一响应未完成
 * @note 单实例、同步调用；调用者仅在收到完整且可靠接纳的请求后调用，随后以 Type 0x0B 发送输出，并在发送结果确定后调用 xcp_fwu_response_done。同步存储调用期间不能并行处理其他消息。
 */
drv_err_t xcp_fwu_handle(const uint8_t *request, uint16_t length, uint8_t *response, uint16_t capacity, uint16_t *response_length);
/** @brief 通知当前业务响应在 Extended Message 层完成或失败。
 * @param acknowledged 1 表示最后块 GoodCRC 已收到；0 表示发送失败或断线
 * @return DRV_OK 已处理；DRV_EINVAL 参数或调用顺序错误
 * @note 仅在被确认的响应确属当前事务时传 1；ACTIVATE 仅在最终 GoodCRC 后写入激活标志并产生激活事件；标志写入失败返回错误。
 */
drv_err_t xcp_fwu_response_done(uint8_t acknowledged);
/** @brief 通知 Soft Reset 或链路中断并使未激活镜像失效。
 * @return DRV_OK 安全失效或无需处理；其他值表示失效失败
 * @note ACTIVATING 的持久化意图不可回滚；上层不得由未确认响应触发激活。
 */
drv_err_t xcp_fwu_interrupt(void);
/** @brief 获取状态。
 * @return 当前 FWU 状态
 */
xcp_fwu_state_t xcp_fwu_get_state(void);
/** @brief 获取待激活事件并清除。
 * @return 1 允许上层执行激活或重启；0 没有事件
 */
uint8_t xcp_fwu_take_activation(void);
#endif /* XCP_FWU_H */
