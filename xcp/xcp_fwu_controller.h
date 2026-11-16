/** @file xcp_fwu_controller.h
 * @brief XCP-FWU V0.5 单实例主控流程。
 */
#ifndef XCP_FWU_CONTROLLER_H
#define XCP_FWU_CONTROLLER_H
#include <stdint.h>
#include "../common/drv_errno.h"
/** @brief 主控升级状态。 */
typedef enum {
    XCP_FWUC_IDLE, /**< 空闲 */
    XCP_FWUC_STEP, /**< 可提交 QUERY/ABORT 或继续下一步 */
    XCP_FWUC_SENDING, /**< 请求分块发送中 */
    XCP_FWUC_WAIT_RESPONSE, /**< 等待业务响应 */
    XCP_FWUC_RESET_START, /**< 等待发起 Soft Reset */
    XCP_FWUC_RESET_WAIT, /**< 等待 Soft Reset 完成 */
    XCP_FWUC_DONE, /**< 完成或取消 */
    XCP_FWUC_FAILED, /**< 升级终止或复位失败 */
    XCP_FWUC_ACTIVATION_UNCERTAIN /**< 激活结果不确定，不得自动重试 */
} xcp_fwuc_state_t;
/** @brief 升级结果事件。 */
typedef enum {
    XCP_FWUC_EVENT_NONE, /**< 无事件 */
    XCP_FWUC_EVENT_VERIFIED, /**< 镜像验证完成，未请求激活 */
    XCP_FWUC_EVENT_ACTIVATION_ACCEPTED, /**< 激活响应被确认；不代表启动成功 */
    XCP_FWUC_EVENT_ABORTED, /**< 正常取消 */
    XCP_FWUC_EVENT_TERMINATED, /**< 复位同步后终止 */
    XCP_FWUC_EVENT_FAILED, /**< 恢复失败或链路不可用 */
    XCP_FWUC_EVENT_UNCERTAIN /**< 激活响应超时或传输失败 */
} xcp_fwuc_event_t;
/** @brief 初始化主控及注册响应缓冲区。
 * @param request_buf 调用者请求缓冲区，不可为 NULL
 * @param request_capacity 至少 264 字节
 * @param response_buf 响应缓冲区，不可为 NULL，与 PHY DMA 缓冲区不重叠
 * @param response_capacity 至少 12 字节
 * @param timeouts_ms 六个独立超时，按 BEGIN、DATA、END、ACTIVATE、QUERY、ABORT 排列；每项 1..2147483647 ms
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；其他错误来自链路
 * @note 先初始化主控端 xcp_link。缓冲区在控制器使用期间持续有效，彼此及固件缓冲区不得重叠；此模块独占扩展和复位事件。
 */
drv_err_t xcp_fwuc_init(uint8_t *request_buf, uint16_t request_capacity, uint8_t *response_buf, uint16_t response_capacity, const uint32_t timeouts_ms[6]);
/** @brief 从零启动升级。
 * @param id 镜像 ID
 * @param image 固件完整字节缓冲，不可为 NULL
 * @param size 镜像字节数，必须大于 0
 * @param crc32 固件 CRC-32/ISO-HDLC
 * @param version 固件版本
 * @param activate 1 升级验证后请求激活，0 仅验证
 * @return DRV_OK 已排队；DRV_EINVAL 参数错误；DRV_EBUSY 不可启动；其他错误来自链路
 * @note 固件缓冲须保持不变且有效，直至 DONE、FAILED 或 ACTIVATION_UNCERTAIN；不支持续传。
 */
drv_err_t xcp_fwuc_start(uint16_t id, const uint8_t *image, uint32_t size, uint32_t crc32, uint32_t version, uint8_t activate);
/** @brief 在 STEP 状态发送下一条 DATA、END 或 ACTIVATE；应用需主动调用以允许 QUERY/ABORT 插入。
 * @return DRV_OK 已排队；DRV_EBUSY 当前不可推进；其他错误来自链路
 */
drv_err_t xcp_fwuc_next(void);
/** @brief 在 STEP 状态发送查询，不改变已确认偏移。
 * @return DRV_OK 成功；DRV_EBUSY 不在可操作状态；其他错误来自链路
 */
drv_err_t xcp_fwuc_query(void);
/** @brief 在 STEP 状态发送业务 ABORT 并等待响应。
 * @return DRV_OK 成功；DRV_EBUSY 不在可操作状态；其他错误来自链路
 */
drv_err_t xcp_fwuc_abort(void);
/** @brief 中止当前事务并通过 Soft Reset 同步。
 * @return DRV_OK 请求恢复；DRV_EBUSY 激活结果不确定；DRV_ERROR 未初始化或链路断开
 */
drv_err_t xcp_fwuc_cancel(void);
/** @brief 处理链路事件及业务超时。
 * @param now_ms 单调毫秒计数
 * @return 无
 * @note 每次链路收发事件之后及时调用；链路的 poll/PHY 驱动仍由调用者执行。
 */
void xcp_fwuc_proc(uint32_t now_ms);
/** @brief 获取当前状态。
 * @return 状态
 */
xcp_fwuc_state_t xcp_fwuc_get_state(void);
/** @brief 获取已确认固件字节数。
 * @return 字节数；恢复启动时清零
 */
uint32_t xcp_fwuc_get_offset(void);
/** @brief 获取最近一次模块返回的状态码。
 * @return FWU 状态值；没有响应时为 0xff
 */
uint8_t xcp_fwuc_get_status(void);
/** @brief 取出并清除升级结果事件。
 * @return 事件枚举
 */
xcp_fwuc_event_t xcp_fwuc_take_event(void);
#endif /* XCP_FWU_CONTROLLER_H */
