/** @file xcp_fwu.c
 * @brief XCP-FWU V0.5 模块端同步业务与存储验证。
 */
#include "xcp_fwu.h"
#include "xcp_fwu_storage.h"
#include <stddef.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "xcp_fwu.c"
#include "../common/logger.h"
#define XCP_FWU_DATA_MAX 256U /**< 单次固件数据的最大字节数 */
#define XCP_FWU_CRC_BLOCK 64U /**< 从存储读取 CRC 的临时缓冲大小 */
static xcp_fwu_state_t state;
static uint16_t image_id;
static uint32_t image_size, image_crc, image_version, next_offset;
static uint8_t response_pending, activation_pending, activation_event;
/** @brief 读取小端 16 位字段。
 * @param p 输入至少两字节
 * @return 字段值
 */
static uint16_t read16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
/** @brief 读取小端 32 位字段。
 * @param p 输入至少四字节
 * @return 字段值
 */
static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
/** @brief 写入小端 16 位字段。
 * @param p 输出至少两字节
 * @param value 字段值
 */
static void write16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
}
/** @brief 写入小端 32 位字段。
 * @param p 输出至少四字节
 * @param value 字段值
 */
static void write32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16); p[3] = (uint8_t)(value >> 24);
}
/** @brief 从存储介质计算 CRC-32/ISO-HDLC。
 * @param result 输出 CRC，不可为 NULL
 * @return DRV_OK 成功；其他值来自存储接口
 */
static drv_err_t stored_crc(uint32_t *result)
{
    uint8_t buf[XCP_FWU_CRC_BLOCK], bit; uint16_t count, i; uint32_t offset = 0U, crc = 0xffffffffUL;
    drv_err_t ret;
    while (offset < image_size) {
        uint32_t left = image_size - offset;
        count = (uint16_t)(left > XCP_FWU_CRC_BLOCK ? XCP_FWU_CRC_BLOCK : left);
        ret = xcp_fwu_storage_read(offset, buf, count); if (ret != DRV_OK) return ret;
        for (i = 0U; i < count; ++i) {
            crc ^= buf[i];
            for (bit = 0U; bit < 8U; ++bit) crc = (crc >> 1) ^ ((crc & 1U) ? 0xedb88320UL : 0U);
        }
        offset += count;
    }
    *result = crc ^ 0xffffffffUL; return DRV_OK;
}
/** @brief 清空内存中的未完成事务信息。 */
static void clear_transaction(void)
{
    image_id = 0U; image_size = image_crc = image_version = next_offset = 0U;
}
/** @brief 启动业务状态。 */
void xcp_fwu_init(void)
{
    state = XCP_FWU_IDLE; clear_transaction(); response_pending = activation_pending = activation_event = 0U;
    LOG_I("FWU initialized");
}
/** @brief 校验请求、执行同步存储操作并编码响应。 */
drv_err_t xcp_fwu_handle(const uint8_t *request, uint16_t length, uint8_t *response, uint16_t capacity, uint16_t *response_length)
{
    uint8_t opcode; uint16_t id; uint32_t offset, crc, size; uint16_t data_len;
    xcp_fwu_status_t result = XCP_FWU_INVALID_PARAM; drv_err_t ret;
    if (request == NULL || response == NULL || response_length == NULL || length == 0U || capacity < 12U) return DRV_EINVAL;
    if (response_pending) return DRV_EBUSY;
    opcode = request[0]; id = length >= 4U ? read16(request + 2U) : 0U;
    if (length < 4U || request[1] != 0U) goto respond;
    switch (opcode) {
    case XCP_FWU_BEGIN:
        if (length != 16U) break;
        if (state != XCP_FWU_IDLE) { result = XCP_FWU_INVALID_STATE; break; }
        size = read32(request + 4U); if (size == 0U) break;
        ret = xcp_fwu_storage_check_target(id);
        if (ret != DRV_OK) { result = ret == DRV_EINVAL ? XCP_FWU_IMAGE_INVALID : XCP_FWU_WRITE_ERROR; break; }
        state = XCP_FWU_PREPARING;
        ret = xcp_fwu_storage_invalidate();
        if (ret != DRV_OK) { state = XCP_FWU_ERROR; result = XCP_FWU_WRITE_ERROR; break; }
        ret = xcp_fwu_storage_prepare(id, size, read32(request + 12U));
        if (ret != DRV_OK) { state = XCP_FWU_ERROR; result = ret == DRV_EINVAL ? XCP_FWU_INVALID_PARAM : XCP_FWU_WRITE_ERROR; break; }
        image_id = id; image_size = size; image_crc = read32(request + 8U);
        image_version = read32(request + 12U); next_offset = 0U; state = XCP_FWU_RECEIVING; result = XCP_FWU_OK; break;
    case XCP_FWU_DATA:
        if (length < 9U || length > 264U) break;
        if (state != XCP_FWU_RECEIVING) { result = XCP_FWU_INVALID_STATE; break; }
        if (id != image_id) break;
        offset = read32(request + 4U); data_len = (uint16_t)(length - 8U);
        if (offset != next_offset) { result = XCP_FWU_OFFSET_ERROR; break; }
        if (next_offset >= image_size || data_len > image_size - next_offset || (data_len < XCP_FWU_DATA_MAX && data_len != image_size - next_offset)) break;
        ret = xcp_fwu_storage_write(offset, request + 8U, data_len);
        if (ret != DRV_OK) { state = XCP_FWU_ERROR; result = XCP_FWU_WRITE_ERROR; break; }
        next_offset += data_len; result = XCP_FWU_OK; break;
    case XCP_FWU_END:
        if (length != 8U) break;
        if (state != XCP_FWU_RECEIVING || next_offset != image_size) { result = XCP_FWU_INVALID_STATE; break; }
        if (id != image_id || read32(request + 4U) != image_crc) break;
        state = XCP_FWU_VERIFYING; ret = stored_crc(&crc);
        if (ret != DRV_OK) { state = XCP_FWU_ERROR; result = XCP_FWU_WRITE_ERROR; break; }
        if (crc != image_crc) { state = XCP_FWU_ERROR; result = XCP_FWU_CRC_ERROR; break; }
        if (xcp_fwu_storage_validate(image_id, image_size, image_version) != DRV_OK) { state = XCP_FWU_ERROR; result = XCP_FWU_IMAGE_INVALID; break; }
        if (xcp_fwu_storage_mark_verified() != DRV_OK) { state = XCP_FWU_ERROR; result = XCP_FWU_WRITE_ERROR; break; }
        state = XCP_FWU_VERIFIED; result = XCP_FWU_VERIFIED_STATUS; break;
    case XCP_FWU_ACTIVATE:
        if (length != 4U) break;
        if (state != XCP_FWU_VERIFIED) { result = XCP_FWU_INVALID_STATE; break; }
        if (id != image_id) break;
        activation_pending = 1U; result = XCP_FWU_OK; break;
    case XCP_FWU_QUERY:
        if (length != 4U) break;
        if (state == XCP_FWU_IDLE) { result = XCP_FWU_INVALID_STATE; break; }
        if (id != image_id) break;
        result = state == XCP_FWU_VERIFIED ? XCP_FWU_VERIFIED_STATUS : XCP_FWU_OK; break;
    case XCP_FWU_ABORT:
        if (length != 4U) break;
        if (state != XCP_FWU_PREPARING && state != XCP_FWU_RECEIVING && state != XCP_FWU_VERIFYING && state != XCP_FWU_VERIFIED) { result = XCP_FWU_INVALID_STATE; break; }
        if (id != image_id) break;
        if (xcp_fwu_storage_invalidate() != DRV_OK) { state = XCP_FWU_ERROR; result = XCP_FWU_WRITE_ERROR; break; }
        clear_transaction(); state = XCP_FWU_IDLE; result = XCP_FWU_OK; break;
    default: result = XCP_FWU_NOT_SUPPORTED; break;
    }
respond:
    response[0] = opcode; response[1] = (uint8_t)result; write16(response + 2U, id);
    write32(response + 4U, next_offset);
    if (opcode == XCP_FWU_BEGIN) { write16(response + 8U, result == XCP_FWU_OK ? XCP_FWU_DATA_MAX : 0U); write16(response + 10U, 0U); *response_length = 12U; }
    else *response_length = 8U;
    response_pending = 1U; return DRV_OK;
}
/** @brief 处理当前响应的链路确认。 */
drv_err_t xcp_fwu_response_done(uint8_t acknowledged)
{
    if (acknowledged > 1U || !response_pending) return DRV_EINVAL;
    response_pending = 0U;
    if (activation_pending) {
        activation_pending = 0U;
        if (acknowledged) {
            if (xcp_fwu_storage_mark_activate() != DRV_OK) {
                state = XCP_FWU_ERROR;
                return DRV_ERROR;
            }
            state = XCP_FWU_ACTIVATING;
            activation_event = 1U;
        }
    }
    if (!acknowledged) return xcp_fwu_interrupt();
    return DRV_OK;
}
/** @brief 中断当前升级并使未激活候选失效。 */
drv_err_t xcp_fwu_interrupt(void)
{
    drv_err_t ret;
    response_pending = activation_pending = 0U;
    /* 已确认的激活通知必须保留；未确认的激活不会置位通知。 */
    if (state == XCP_FWU_ACTIVATING) return DRV_OK;
    activation_event = 0U;
    if (state == XCP_FWU_IDLE) return DRV_OK;
    ret = xcp_fwu_storage_invalidate();
    if (ret != DRV_OK) { state = XCP_FWU_ERROR; LOG_E("candidate invalidation failed"); return ret; }
    clear_transaction(); state = XCP_FWU_IDLE; return DRV_OK;
}
/** @brief 获取当前状态。 */
xcp_fwu_state_t xcp_fwu_get_state(void) { return state; }
/** @brief 取出已确认的激活通知。 */
uint8_t xcp_fwu_take_activation(void)
{
    uint8_t result = activation_event; activation_event = 0U; return result;
}
