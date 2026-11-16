/** @file xcp_fwu_link.c
 * @brief FWU 模块和 XCP 扩展消息之间的事件衔接。
 */
#include "xcp_fwu_link.h"
#include "xcp_fwu.h"
#include "xcp_link.h"
#include <stddef.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "xcp_fwu_link.c"
#include "../common/logger.h"
#define XCP_FWU_REQUEST_CAPACITY 264U /**< 最大 FW_DATA 请求长度 */
static uint8_t *request_data;
static uint8_t response[12];
static uint16_t response_size;
static uint8_t response_queued, response_inflight;
/** @brief 初始化缓冲区并注册接收。 */
drv_err_t xcp_fwu_link_init(uint8_t *request_buffer, uint16_t capacity)
{
    drv_err_t ret;
    if (request_buffer == NULL || capacity < XCP_FWU_REQUEST_CAPACITY) return DRV_EINVAL;
    if (request_data != NULL) {
        if (xcp_fwu_get_state() == XCP_FWU_ACTIVATING) return DRV_EBUSY;
        ret = xcp_fwu_interrupt(); if (ret != DRV_OK) return ret;
    }
    ret = xcp_link_ext_set_rx(request_buffer, capacity); if (ret != DRV_OK) return ret;
    request_data = request_buffer; response_size = 0U; response_queued = response_inflight = 0U;
    xcp_fwu_init(); return DRV_OK;
}
/** @brief 接收请求、发送响应并根据最终 GoodCRC 通知 FWU。 */
drv_err_t xcp_fwu_link_proc(void)
{
    uint8_t type; uint16_t length; int8_t event; drv_err_t ret;
    if (request_data == NULL) return DRV_ERROR;
    /* 此适配器独占模块端复位事件，避免未消费事件阻塞后续复位。 */
    (void)xcp_link_take_reset_event();
    if (xcp_link_take_reset_started() || xcp_link_get_state() != XCP_LINK_READY) {
        /* 先交付复位前已收到最终 GoodCRC 的响应，再丢弃旧接收。 */
        while ((event = xcp_link_ext_event()) != 0) {
            if (event == 1 && response_inflight) {
                response_inflight = 0U;
                ret = xcp_fwu_response_done(1U);
                if (ret != DRV_OK) return ret;
            } else if (event == 2) (void)xcp_link_ext_take(&type, &length);
        }
        response_queued = response_inflight = 0U;
        ret = xcp_fwu_interrupt();
        if (ret != DRV_OK) { LOG_E("FWU invalidation failed: %d", (int)ret); return ret; }
        (void)xcp_link_ext_take(&type, &length);
        return DRV_OK;
    }
    while ((event = xcp_link_ext_event()) != 0) {
        if (event < 0) {
            if (response_inflight) { response_inflight = 0U; ret = xcp_fwu_response_done(0U); }
            else ret = xcp_fwu_interrupt();
            response_queued = 0U; if (ret != DRV_OK) return ret;
        } else if (event == 1) {
            if (!response_inflight) return DRV_ERROR;
            response_inflight = 0U; ret = xcp_fwu_response_done(1U); if (ret != DRV_OK) return ret;
        } else if (event == 2) {
            ret = xcp_link_ext_take(&type, &length); if (ret != DRV_OK) return ret;
            if (type != XCP_TYPE_FW_REQUEST) return DRV_EINVAL;
            ret = xcp_fwu_handle(request_data, length, response, sizeof(response), &response_size);
            if (ret != DRV_OK) return ret;
            response_queued = 1U;
        }
    }
    if (response_queued && xcp_link_get_state() == XCP_LINK_READY) {
        ret = xcp_link_ext_send(XCP_TYPE_FW_RESPONSE, response, response_size);
        if (ret != DRV_OK) return ret;
        response_queued = 0U; response_inflight = 1U;
    }
    return DRV_OK;
}
