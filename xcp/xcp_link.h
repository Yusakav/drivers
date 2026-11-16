/** @file xcp_link.h
 * @brief XCP 普通消息 stop-and-wait 与 Soft Reset 同步。
 */
#ifndef XCP_LINK_H
#define XCP_LINK_H
#include "xcp.h"
/** Compile-time Extended wire mode; V1.1 is incompatible with V1.0 pull. */
#ifndef XCP_EXTENDED_MODE
#define XCP_EXTENDED_MODE 11U
#endif
#if XCP_EXTENDED_MODE != 11U
#error "Only XCP Extended V1.1 sequential push is supported"
#endif
/** @brief 链路状态。 */
typedef enum {
    XCP_LINK_DOWN, /**< 未连接 */
    XCP_LINK_READY, /**< 正常 */
    XCP_LINK_RECOVERY, /**< 协议错误或重试耗尽，主控可发起复位 */
    XCP_LINK_RESET_WAIT_ACK, /**< 主控等待 Soft Reset 确认 */
    XCP_LINK_RESET_WAIT_ACCEPT, /**< 主控等待 Accept 或其 GoodCRC 发送完成 */
    XCP_LINK_RESET_WAIT_ACCEPT_ACK, /**< 模块等待 Accept 确认 */
    XCP_LINK_RESET_FAILED /**< 复位重试耗尽 */
} xcp_link_state_t;
/** @brief 初始化链路参数并复位状态。
 * @param direction 本端方向，0 模块、1 主控
 * @param ack_timeout_ms 完整发送后的 ACK 超时，1..2147483647 ms
 * @param retries 最大额外重传次数，默认由调用者传 2
 * @return DRV_OK 成功；DRV_EINVAL 参数错误
 * @note 单实例；调用方串行调用所有接口，链路重建时须重新初始化；PHY 尚持有发送帧时返回 DRV_EBUSY。
 */
drv_err_t xcp_link_init(uint8_t direction, uint32_t ack_timeout_ms, uint8_t retries);
/** @brief 请求发送普通消息，保留副本直到确认。
 * @param type 消息类型；不支持 GoodCRC、Soft_Reset 和 Accept
 * @param data 数据字节，长度为零可为 NULL
 * @param length 字节数，必须为 4 的倍数且不超过 28
 * @return DRV_OK 已排队；DRV_EBUSY 未空闲；DRV_EINVAL 参数错误；DRV_ERROR 链路未就绪
 */
drv_err_t xcp_link_send(uint8_t type, const uint8_t *data, uint8_t length);
/** @brief 取下一帧以交给 PHY，确认帧优先。
 * @param data 输出指向内部帧的指针，不可为 NULL
 * @param length 输出帧长，不可为 NULL
 * @return DRV_OK 有帧；DRV_EBUSY 暂无帧；DRV_EINVAL 参数错误；DRV_ERROR 链路未就绪
 * @note 帧指针在对应 xcp_link_tx_done 前有效；断线或超时后 PHY 必须停止使用并报告完成，才可重建链路。
 */
drv_err_t xcp_link_next_tx(const uint8_t **data, uint16_t *length);
/** @brief 通知当前帧已实际完整发送或失败。
 * @param success 1 成功，0 失败
 * @param now_ms 单调毫秒计数，允许无符号回绕
 * @return DRV_OK 已处理；DRV_EINVAL 参数或调用顺序错误
 * @note 传输层应先通知发送完成再交付对端应答；失败进入恢复。
 */
drv_err_t xcp_link_tx_done(uint8_t success, uint32_t now_ms);
/** @brief 交付经过物理层完整性检查的 PDU。
 * @param data 完整帧，不可为 NULL
 * @param length 帧长
 * @return DRV_OK 接受或忽略无关确认；DRV_EBUSY 接收资源不足未确认；DRV_EINVAL 帧非法；DRV_ERROR 进入恢复
 * @note 使用最近一次 poll 或 tx_done 的时间处理协议超时。
 */
drv_err_t xcp_link_receive(const uint8_t *data, uint16_t length);
/** @brief 复制一个已接纳的普通消息。
 * @param buffer 输出缓冲区，不可为 NULL
 * @param capacity 缓冲区大小
 * @param length 输出帧长，不可为 NULL
 * @return DRV_OK 成功；DRV_EBUSY 无消息；DRV_EINVAL 缓冲区不足或参数错误
 */
drv_err_t xcp_link_take(uint8_t *buffer, uint16_t capacity, uint16_t *length);
/** @brief 推进超时检查。
 * @param now_ms 单调毫秒计数
 * @return 无
 * @note 同一时刻收到的帧先调用 receive_at，再调用 poll；到期先轮询可能先触发重试或失败。
 */
void xcp_link_poll(uint32_t now_ms);
/** @brief 报告物理链路断开或失败，丢弃未完成事务。
 * @return 无
 * @note 如 PHY 仍持有发送帧，必须停止发送并调用 xcp_link_tx_done，然后才能重新初始化。
 */
void xcp_link_disconnect(void);
/** @brief 获取状态。
 * @return 当前链路状态
 */
xcp_link_state_t xcp_link_get_state(void);
/** @brief 由主控发起 Soft Reset，可中止未完成的普通消息。
 * @return DRV_OK 已排队；DRV_EINVAL 模块无权发起；DRV_EBUSY 物理帧仍在发送或上轮复位事件尚未消费；DRV_ERROR 链路不可用
 */
drv_err_t xcp_link_soft_reset(void);
/** @brief 按当前时刻接收完整 PDU。
 * @param data 接收帧，不可为 NULL
 * @param length 帧长
 * @param now_ms 单调毫秒时间
 * @return 与 xcp_link_receive 相同
 */
drv_err_t xcp_link_receive_at(const uint8_t *data, uint16_t length, uint32_t now_ms);
/** @brief 取出一次复位结果事件。
 * @return 1 完成、-1 失败、0 无新事件；读取后清除
 */
int8_t xcp_link_take_reset_event(void);
/** @brief 配置扩展事务的等待时间。
 * @param request_ms 等待下一块请求的超时毫秒数
 * @param chunk_ms 等待请求块响应的超时毫秒数
 * @return DRV_OK 成功；DRV_EINVAL 参数非法；DRV_EBUSY 扩展事务进行中
 */
drv_err_t xcp_link_ext_timeouts(uint32_t request_ms, uint32_t chunk_ms);
/** @brief 注册接收完整扩展消息的缓冲区。
 * @param buffer 调用者持有的缓冲区，不可为 NULL
 * @param capacity 字节容量，最大可接收长度以此为准
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 缓冲区正在使用
 * @note 在接收完成被取出或中止前，调用者不得更改或释放缓冲区；不能与 PHY 的下一帧 DMA 接收缓冲区重叠。
 */
drv_err_t xcp_link_ext_set_rx(uint8_t *buffer, uint16_t capacity);
/** @brief 开始发送完整扩展消息。
 * @param type 扩展消息类型 0..31
 * @param data 数据缓冲区，不可为 NULL
 * @param length 数据字节数 1..416
 * @return DRV_OK 已排队；DRV_EINVAL 参数错误；DRV_EBUSY 链路或扩展事务忙；DRV_ERROR 链路未就绪
 * @note 缓冲区必须保持不变且有效直到发送完成、失败或复位取消；上一次扩展事件须先消费，避免事件合并。
 */
drv_err_t xcp_link_ext_send(uint8_t type, const uint8_t *data, uint16_t length);
/** @brief 获取已经完整接收的消息信息并释放接收缓冲区占用。
 * @param type 输出扩展类型，不可为 NULL
 * @param length 输出有效字节数，不可为 NULL
 * @return DRV_OK 成功；DRV_EBUSY 无完整消息；DRV_EINVAL 参数错误
 * @note 数据保留在已注册缓冲区；调用后可用于下一事务。
 */
drv_err_t xcp_link_ext_take(uint8_t *type, uint16_t *length);
/** @brief 取出扩展发送或接收事件。
 * @return 1 发送完成，2 接收完成，-1 失败或取消，0 无事件；每次只清除一个事件类型
 * @note Soft Reset 保留此前已获最终 GoodCRC 的发送完成事件，但丢弃未交付的接收结果。
 */
int8_t xcp_link_ext_event(void);
/** @brief 取出新一轮 Soft Reset 开始事件。
 * @return 1 表示发生新复位，0 表示无事件；读取后清除
 * @note 与完成事件分开，供升级层及时失效未完成镜像；重复帧不再次触发。上轮开始和完成事件均须消费后才能开始新一轮复位。
 */
uint8_t xcp_link_take_reset_started(void);
/** @brief 获取最近一次扩展发送最终 GoodCRC 的接收时间。
 * @param now_ms 输出单调毫秒时间，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 尚无完成事件
 * @note 时间在最终 GoodCRC 接收时记录；Soft Reset、断线或链路初始化会清除记录。
 */
drv_err_t xcp_link_ext_tx_completed_at(uint32_t *now_ms);
/** @brief 获取最近一个扩展消息末块被接纳的时间。
 * @param now_ms 输出单调毫秒时间，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_EBUSY 尚无结果
 */
drv_err_t xcp_link_ext_rx_completed_at(uint32_t *now_ms);
#endif /* XCP_LINK_H */
