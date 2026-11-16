/** @file xcp.h
 * @brief XCP Base V1.0 报文编码与验证接口。
 * @note 仅 PDU 编解码，尚不实现可靠传输或 FWU 流程。
 */
#ifndef XCP_H
#define XCP_H
#include <stdint.h>
#include "../common/drv_errno.h"
#define XCP_MAX_PDU 30U /**< 普通传输最大 PDU 字节数 */
#define XCP_MAX_DATA 416U /**< 扩展逻辑消息最大字节数 */
#define XCP_CHUNK_SIZE 26U /**< 每块最大有效数据 */
#define XCP_TYPE_GOODCRC 0x01U /**< 链路确认 */
#define XCP_TYPE_ACCEPT 0x03U /**< 复位应答 */
#define XCP_TYPE_SOFT_RESET 0x0dU /**< 软复位 */
#define XCP_TYPE_FW_REQUEST 0x0aU /**< FWU 请求 */
#define XCP_TYPE_FW_RESPONSE 0x0bU /**< FWU 响应 */
/** @brief 已验证的 PDU 视图；data 指向调用者持有的缓冲区。 */
typedef struct {
    uint8_t type; /**< 5 位消息类型 */
    uint8_t direction; /**< 0 模块发送，1 网关发送 */
    uint8_t message_id; /**< 3 位发送序号 */
    uint8_t ndo; /**< 数据对象数 */
    uint8_t extended; /**< 1 表示扩展消息 */
    uint8_t chunk_number; /**< 扩展块编号 */
    uint8_t request_chunk; /**< 1 为请求块 */
    uint16_t data_size; /**< 扩展逻辑消息总长度 */
    const uint8_t *data; /**< 普通载荷或当前有效块起始地址 */
    uint8_t data_length; /**< 当前载荷有效字节数 */
} xcp_pdu_view_t;
/** @brief 验证并解析完整 XCP PDU。
 * @param buffer 输入字节，不可为 NULL；调用者需保证视图使用期内有效
 * @param length 输入字节数
 * @param view 输出视图，不可为 NULL；失败不修改
 * @return DRV_OK 成功；DRV_EINVAL 参数或帧格式错误
 * @note 传输层必须先验证帧边界与完整性，方向及序号会话检查由上层执行。
 */
drv_err_t xcp_parse(const uint8_t *buffer, uint16_t length, xcp_pdu_view_t *view);
/** @brief 写入控制或普通数据 PDU。
 * @param buffer 输出缓冲区，不可为 NULL，容量至少 XCP_MAX_PDU
 * @param type 消息类型 0..31
 * @param direction 0 模块、1 网关
 * @param id 消息序号 0..7
 * @param data 数据对象字节，长度为零时可为 NULL
 * @param data_length 0 或 4 的倍数，最大 28
 * @param out_length 输出帧长，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数非法
 */
drv_err_t xcp_build_standard(uint8_t *buffer, uint8_t type, uint8_t direction, uint8_t id, const uint8_t *data, uint8_t data_length, uint16_t *out_length);
/** @brief 写入一个扩展数据块或请求块。
 * @param buffer 输出缓冲区，不可为 NULL，容量至少 XCP_MAX_PDU
 * @param type 0..31 的扩展类型
 * @param direction 0 模块、1 网关
 * @param id 消息序号 0..7
 * @param data_size 完整逻辑消息长度 1..416
 * @param chunk_number 块编号 0..15，必须处于消息范围
 * @param request 1 请求块，0 数据块
 * @param data 当前块数据，请求块时可为 NULL
 * @param data_length 请求块为 0；数据块必须与总长度和块编号匹配
 * @param out_length 输出帧长，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数非法
 */
drv_err_t xcp_build_chunk(uint8_t *buffer, uint8_t type, uint8_t direction, uint8_t id, uint16_t data_size, uint8_t chunk_number, uint8_t request, const uint8_t *data, uint8_t data_length, uint16_t *out_length);
/** @brief 在指定容量内构造普通 PDU。
 * @param buffer 输出缓冲区，不可为 NULL
 * @param capacity 缓冲区容量，单位字节
 * @param type 消息类型 0..31
 * @param direction 0 模块、1 网关
 * @param id 消息序号 0..7
 * @param data 数据对象字节，长度为零时可为 NULL
 * @param data_length 0 或 4 的倍数，最大 28
 * @param out_length 输出帧长，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误或容量不足
 */
drv_err_t xcp_build_standard_into(uint8_t *buffer, uint16_t capacity, uint8_t type, uint8_t direction, uint8_t id, const uint8_t *data, uint8_t data_length, uint16_t *out_length);
/** @brief 在指定容量内构造扩展块。
 * @param buffer 输出缓冲区，不可为 NULL
 * @param capacity 缓冲区容量，单位字节
 * @param type 扩展类型 0..31
 * @param direction 0 模块、1 网关
 * @param id 消息序号 0..7
 * @param data_size 逻辑消息长度 1..416
 * @param chunk_number 块号 0..15
 * @param request 1 请求块，0 数据块
 * @param data 块数据；请求块可为 NULL
 * @param data_length 当前块有效长度，请求块为 0
 * @param out_length 输出帧长，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误或容量不足
 */
drv_err_t xcp_build_chunk_into(uint8_t *buffer, uint16_t capacity, uint8_t type, uint8_t direction, uint8_t id, uint16_t data_size, uint8_t chunk_number, uint8_t request, const uint8_t *data, uint8_t data_length, uint16_t *out_length);
#endif /* XCP_H */
