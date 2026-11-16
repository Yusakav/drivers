/** @file xcp.c
 * @brief XCP 帧长度、位域和块格式处理。
 */
#include "xcp.h"
#include <stddef.h>
#include <string.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "xcp.c"
#include "../common/logger.h"
#define XCP_REVISION 0x0040U /**< Revision 01b */
/** @brief 按字节读取小端 16 位数。
 * @param p 至少两个字节
 * @return 解码结果
 */
static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
/** @brief 按字节写入小端 16 位数。
 * @param p 至少两个字节
 * @param v 待写入值
 */
static void write_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
/** @brief 计算指定块的有效长度，越界返回零。
 * @param total 逻辑总长度
 * @param number 块号
 * @return 有效字节数，零表示无效
 */
static uint8_t chunk_length(uint16_t total, uint8_t number)
{
    uint16_t offset = (uint16_t)number * XCP_CHUNK_SIZE;
    uint16_t remain;
    if (total == 0U || total > XCP_MAX_DATA || number > 15U || offset >= total) return 0U;
    remain = (uint16_t)(total - offset);
    return (uint8_t)(remain > XCP_CHUNK_SIZE ? XCP_CHUNK_SIZE : remain);
}
/** @brief 验证和解析 XCP PDU。 */
drv_err_t xcp_parse(const uint8_t *buffer, uint16_t length, xcp_pdu_view_t *view)
{
    uint16_t header, ext, payload, i; uint8_t valid, expected; xcp_pdu_view_t result;
    if (buffer == NULL || view == NULL || length < 2U || length > XCP_MAX_PDU) return DRV_EINVAL;
    header = read_le16(buffer); result.extended = (uint8_t)(header >> 15);
    result.ndo = (uint8_t)((header >> 12) & 7U); result.message_id = (uint8_t)((header >> 9) & 7U);
    result.direction = (uint8_t)((header >> 5) & 1U); result.type = (uint8_t)(header & 31U);
    if ((header & 0x0100U) != 0U || (header & 0x00c0U) != XCP_REVISION || length != 2U + 4U * result.ndo || (result.extended && result.ndo == 0U)) return DRV_EINVAL;
    result.data_size = 0U; result.chunk_number = 0U; result.request_chunk = 0U;
    result.data = buffer + 2U; result.data_length = (uint8_t)(4U * result.ndo);
    if (result.extended) {
        ext = read_le16(buffer + 2U); result.data_size = ext & 0x01ffU;
        result.chunk_number = (uint8_t)((ext >> 11) & 15U); result.request_chunk = (uint8_t)((ext >> 10) & 1U);
        if ((ext & 0x8000U) == 0U || (ext & 0x0200U) != 0U) return DRV_EINVAL;
        valid = chunk_length(result.data_size, result.chunk_number); if (valid == 0U) return DRV_EINVAL;
        if (result.request_chunk) {
            if (result.ndo != 1U) return DRV_EINVAL;
            valid = 0U;
        }
        expected = (uint8_t)((2U + valid + 3U) / 4U);
        if (result.ndo != expected) return DRV_EINVAL;
        payload = (uint16_t)(result.ndo * 4U);
        for (i = (uint16_t)(2U + valid); i < payload; ++i) if (buffer[2U + i] != 0U) return DRV_EINVAL;
        result.data = buffer + 4U; result.data_length = valid;
    }
    *view = result; return DRV_OK;
}
/** @brief 构造控制或普通数据 PDU。 */
drv_err_t xcp_build_standard(uint8_t *buffer, uint8_t type, uint8_t direction, uint8_t id, const uint8_t *data, uint8_t data_length, uint16_t *out_length)
{
    uint16_t header;
    if (buffer == NULL || out_length == NULL || type > 31U || direction > 1U || id > 7U || data_length > 28U || (data_length % 4U) != 0U || (data_length && data == NULL)) return DRV_EINVAL;
    header = (uint16_t)(((uint16_t)(data_length / 4U) << 12) | ((uint16_t)id << 9) | XCP_REVISION | ((uint16_t)direction << 5) | type);
    if (data_length != 0U) memmove(buffer + 2U, data, data_length);
    write_le16(buffer, header); *out_length = (uint16_t)(2U + data_length); return DRV_OK;
}
/** @brief 构造扩展块并补零对齐。 */
drv_err_t xcp_build_chunk(uint8_t *buffer, uint8_t type, uint8_t direction, uint8_t id, uint16_t data_size, uint8_t chunk_number, uint8_t request, const uint8_t *data, uint8_t data_length, uint16_t *out_length)
{
    uint8_t valid, ndo; uint16_t header, ext, size;
    if (buffer == NULL || out_length == NULL || type > 31U || direction > 1U || id > 7U || request > 1U) return DRV_EINVAL;
    valid = chunk_length(data_size, chunk_number);
    if (valid == 0U || (request && data_length != 0U) || (!request && (data == NULL || data_length != valid))) return DRV_EINVAL;
    ndo = (uint8_t)((2U + data_length + 3U) / 4U); size = (uint16_t)(2U + 4U * ndo);
    if (data_length) memmove(buffer + 4U, data, data_length);
    memset(buffer + 4U + data_length, 0, (size_t)(size - 4U - data_length));
    header = (uint16_t)(0x8000U | ((uint16_t)ndo << 12) | ((uint16_t)id << 9) | XCP_REVISION | ((uint16_t)direction << 5) | type);
    ext = (uint16_t)(0x8000U | ((uint16_t)chunk_number << 11) | ((uint16_t)request << 10) | data_size);
    write_le16(buffer, header); write_le16(buffer + 2U, ext); *out_length = size; return DRV_OK;
}

/** @brief 检查输出容量后构造普通 PDU。 */
drv_err_t xcp_build_standard_into(uint8_t *buffer, uint16_t capacity, uint8_t type, uint8_t direction, uint8_t id, const uint8_t *data, uint8_t data_length, uint16_t *out_length)
{
    if (capacity < (uint16_t)(2U + data_length)) return DRV_EINVAL;
    return xcp_build_standard(buffer, type, direction, id, data, data_length, out_length);
}
/** @brief 检查输出容量后构造扩展块。 */
drv_err_t xcp_build_chunk_into(uint8_t *buffer, uint16_t capacity, uint8_t type, uint8_t direction, uint8_t id, uint16_t data_size, uint8_t chunk_number, uint8_t request, const uint8_t *data, uint8_t data_length, uint16_t *out_length)
{
    uint16_t required = (uint16_t)(2U + 4U * ((2U + (uint16_t)data_length + 3U) / 4U));
    if (capacity < required) return DRV_EINVAL;
    return xcp_build_chunk(buffer, type, direction, id, data_size, chunk_number, request, data, data_length, out_length);
}
