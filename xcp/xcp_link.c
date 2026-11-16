/** @file xcp_link.c
 * @brief 无动态内存的普通 PDU 确认与重发。
 */
#include "xcp_link.h"
#include <stddef.h>
#include <string.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "xcp_link.c"
#include "../common/logger.h"
#define XCP_LINK_NONE 0U /**< 无活动传输 */
#define XCP_LINK_DATA 1U /**< 普通消息发送 */
#define XCP_LINK_ACK 2U /**< 确认发送 */
static xcp_link_state_t state;
static uint8_t direction, tx_id, rx_id, retry_limit, retries_used;
static uint8_t tx_frame[XCP_MAX_PDU], ack_frame[2], rx_frame[XCP_MAX_PDU], previous[XCP_MAX_PDU];
static uint16_t tx_len, rx_len, previous_len;
static uint8_t pending, queued, waiting, sent_once, ack_pending, flight, received;
static uint32_t timeout_ms, sent_ms, now_time;
static uint8_t reset_id, reset_seen, accept_seen, accept_ack_pending, accept_timer;
static int8_t reset_event;
static uint8_t reset_started;
#define XCP_EXT_IDLE 0U /**< 没有扩展事务 */
#define XCP_EXT_TX_ACK 1U /**< 等待数据块确认 */
#define XCP_EXT_RX_CHUNK 4U /**< 等待数据块 */
#define XCP_EXT_RX_ACK 5U /**< 已接纳数据，等待发出 GoodCRC */
static uint8_t ext_phase, ext_type, ext_chunk, ext_ready, ext_ack_action;
static uint8_t ext_events;
static uint16_t ext_size, ext_offset, ext_rx_capacity;
static const uint8_t *ext_tx_data;
static uint8_t *ext_rx_data;
static uint32_t ext_request_timeout, ext_chunk_timeout, ext_since, ext_completed_ms;
static uint8_t ext_completed_valid, ext_rx_completed_valid;
static uint32_t ext_rx_completed_ms;
/** @brief 丢弃未完成的扩展事务并通知上层。 */
static void ext_cancel(void)
{
    if (ext_phase != XCP_EXT_IDLE) ext_events |= 4U;
    ext_phase = XCP_EXT_IDLE; ext_tx_data = NULL; ext_ack_action = 0U;
}
/** @brief 在现有 stop-and-wait 缓冲区排队扩展帧。
 * @return DRV_OK 成功；其他值表示内部参数错误
 */
static drv_err_t ext_queue(void)
{
    uint16_t offset = (uint16_t)ext_chunk * XCP_CHUNK_SIZE;
    uint16_t remaining = (uint16_t)(ext_size - offset);
    uint8_t count = (uint8_t)(remaining > XCP_CHUNK_SIZE ? XCP_CHUNK_SIZE : remaining);
    const uint8_t *data = ext_tx_data + offset;
    drv_err_t ret = xcp_build_chunk_into(tx_frame, sizeof(tx_frame), ext_type, direction, tx_id, ext_size, ext_chunk, 0U, data, count, &tx_len);
    if (ret == DRV_OK) { pending = queued = 1U; waiting = sent_once = 0U; retries_used = 0U; }
    return ret;
}

/** @brief 放弃事务并进入恢复状态。 */
static void recover(void)
{
    uint8_t resetting = (uint8_t)(state == XCP_LINK_RESET_WAIT_ACK || state == XCP_LINK_RESET_WAIT_ACCEPT || state == XCP_LINK_RESET_WAIT_ACCEPT_ACK);
    ext_cancel();
    state = resetting ? XCP_LINK_RESET_FAILED : XCP_LINK_RECOVERY;
    if (resetting) reset_event = -1;
    /* flight 属于 PHY，只有 tx_done 可释放其缓冲区。 */
    pending = queued = waiting = sent_once = ack_pending = received = 0U;
    accept_timer = accept_ack_pending = 0U;
    LOG_W("link recovery required");
}
/** @brief 初始化普通消息链路。 */
drv_err_t xcp_link_init(uint8_t local_direction, uint32_t ack_timeout_ms, uint8_t retries)
{
    if (local_direction > 1U || ack_timeout_ms == 0U || ack_timeout_ms > 0x7fffffffUL) return DRV_EINVAL;
    if (flight != XCP_LINK_NONE) return DRV_EBUSY;
    direction = local_direction; timeout_ms = ack_timeout_ms; retry_limit = retries;
    tx_id = rx_id = retries_used = 0U; tx_len = rx_len = previous_len = 0U;
    pending = queued = waiting = sent_once = ack_pending = flight = received = 0U; state = XCP_LINK_READY;
    reset_id = reset_seen = accept_seen = accept_ack_pending = accept_timer = 0U; reset_event = 0; reset_started = 0U; now_time = 0U;
    ext_phase = ext_ready = ext_ack_action = 0U; ext_events = 0U; ext_rx_data = NULL; ext_tx_data = NULL;
    ext_completed_valid = ext_rx_completed_valid = 0U; ext_completed_ms = ext_rx_completed_ms = 0U;
    ext_rx_capacity = ext_size = ext_offset = 0U; ext_request_timeout = ext_chunk_timeout = ack_timeout_ms;
    return DRV_OK;
}
/** @brief 将普通消息编码到重传缓冲区。 */
drv_err_t xcp_link_send(uint8_t type, const uint8_t *data, uint8_t length)
{
    drv_err_t ret;
    if (state != XCP_LINK_READY) return DRV_ERROR;
    if (type == XCP_TYPE_GOODCRC || type == XCP_TYPE_SOFT_RESET || type == XCP_TYPE_ACCEPT) return DRV_EINVAL;
    if (pending || ack_pending || flight || ext_phase != XCP_EXT_IDLE) return DRV_EBUSY;
    ret = xcp_build_standard_into(tx_frame, sizeof(tx_frame), type, direction, tx_id, data, length, &tx_len);
    if (ret != DRV_OK) return ret;
    pending = queued = 1U; waiting = sent_once = 0U; retries_used = 0U; return DRV_OK;
}
/** @brief 优先取得确认帧。 */
drv_err_t xcp_link_next_tx(const uint8_t **data, uint16_t *length)
{
    if (data == NULL || length == NULL) return DRV_EINVAL;
    if (state == XCP_LINK_DOWN || state == XCP_LINK_RECOVERY || state == XCP_LINK_RESET_FAILED) return DRV_ERROR;
    if (flight) return DRV_EBUSY;
    if (ack_pending) { *data = ack_frame; *length = 2U; flight = XCP_LINK_ACK; return DRV_OK; }
    if (queued) { *data = tx_frame; *length = tx_len; flight = XCP_LINK_DATA; queued = 0U; return DRV_OK; }
    return DRV_EBUSY;
}
/** @brief 标记物理发送完成并开始 ACK 计时。 */
drv_err_t xcp_link_tx_done(uint8_t success, uint32_t now_ms)
{
    uint8_t was = flight;
    if (success > 1U || was == XCP_LINK_NONE) return DRV_EINVAL;
    flight = XCP_LINK_NONE; now_time = now_ms;
    if (state == XCP_LINK_DOWN || state == XCP_LINK_RECOVERY || state == XCP_LINK_RESET_FAILED) return DRV_OK;
    if (!success) { recover(); return DRV_OK; }
    if (was == XCP_LINK_ACK) {
        ack_pending = 0U;
        if (ext_ack_action && state == XCP_LINK_READY) {
            ext_ack_action = 0U;
            if (ext_phase == XCP_EXT_RX_ACK) {
                if (ext_offset == ext_size) { ext_phase = XCP_EXT_IDLE; ext_ready = 1U; ext_events |= 2U; }
                else { ++ext_chunk; ext_phase = XCP_EXT_RX_CHUNK; ext_since = now_ms; }
            }
        }
        if (accept_ack_pending) {
            accept_ack_pending = 0U;
            if (state == XCP_LINK_RESET_WAIT_ACCEPT) {
                state = XCP_LINK_READY; tx_id = 0U; rx_id = 1U; previous_len = 0U;
                accept_seen = 1U; accept_timer = 0U; reset_event = 1;
            }
        }
    } else if (pending) { waiting = sent_once = 1U; sent_ms = now_ms; }
    return DRV_OK;
}
/** @brief 排队不消耗发送序号的 GoodCRC。
 * @param id 待确认消息编号
 * @return DRV_OK 成功；DRV_EBUSY 确认缓冲正忙
 */
static drv_err_t queue_ack(uint8_t id)
{
    uint16_t n;
    if (ack_pending || flight == XCP_LINK_ACK) return DRV_EBUSY;
    if (xcp_build_standard_into(ack_frame, sizeof(ack_frame), XCP_TYPE_GOODCRC, direction, id, NULL, 0U, &n) != DRV_OK) return DRV_ERROR;
    ack_pending = 1U; return DRV_OK;
}
/** @brief 接收、去重并处理复位握手。 */
drv_err_t xcp_link_receive_at(const uint8_t *data, uint16_t length, uint32_t now_ms)
{
    xcp_pdu_view_t v; uint8_t duplicate; drv_err_t ret;
    now_time = now_ms;
    if (state == XCP_LINK_DOWN) return DRV_ERROR;
    if (xcp_parse(data, length, &v) != DRV_OK || v.direction == direction) return DRV_EINVAL;
    if (!v.extended && v.ndo == 0U && v.type == XCP_TYPE_SOFT_RESET) {
        if (direction != 0U) return DRV_EINVAL;
        if (state == XCP_LINK_RESET_WAIT_ACCEPT_ACK && reset_seen && v.message_id == reset_id) return queue_ack(v.message_id);
        if (reset_started || reset_event != 0) return DRV_EBUSY;
        if (flight != XCP_LINK_NONE || ack_pending) return DRV_EBUSY;
        if (queue_ack(v.message_id) != DRV_OK) return DRV_EBUSY;
        /* 已经收到 GoodCRC 的发送完成事实不得被后续复位抹掉。 */
        ext_cancel(); ext_ready = 0U; ext_events &= 5U;
        ext_completed_valid = ext_rx_completed_valid = 0U; reset_started = 1U;
        reset_id = v.message_id; reset_seen = 1U; accept_seen = 0U;
        pending = queued = waiting = sent_once = received = 0U; previous_len = 0U; tx_id = 0U; rx_id = 0U;
        ret = xcp_build_standard_into(tx_frame, sizeof(tx_frame), XCP_TYPE_ACCEPT, direction, 0U, NULL, 0U, &tx_len);
        if (ret != DRV_OK) { recover(); return ret; }
        pending = queued = 1U; retries_used = 0U; reset_event = 0; state = XCP_LINK_RESET_WAIT_ACCEPT_ACK;
        return DRV_OK;
    }
    if (state == XCP_LINK_RESET_FAILED) return DRV_ERROR;
    if (!v.extended && v.ndo == 0U && v.type == XCP_TYPE_ACCEPT) {
        if (direction != 1U || v.message_id != 0U) return DRV_EINVAL;
        if (state == XCP_LINK_READY && accept_seen) return queue_ack(0U);
        if (state != XCP_LINK_RESET_WAIT_ACK && state != XCP_LINK_RESET_WAIT_ACCEPT) return DRV_EINVAL;
        if (flight == XCP_LINK_DATA) return DRV_EBUSY;
        if (queue_ack(0U) != DRV_OK) return DRV_EBUSY;
        pending = queued = waiting = sent_once = 0U; accept_timer = 0U;
        state = XCP_LINK_RESET_WAIT_ACCEPT; accept_ack_pending = 1U;
        return DRV_OK;
    }
    if (!v.extended && v.ndo == 0U && v.type == XCP_TYPE_GOODCRC) {
        if (pending && sent_once && v.message_id == tx_id) {
            /* A delayed ACK may arrive while the PHY owns a retransmission.
             * Do not overwrite tx_frame until that ownership is released. */
            if (flight == XCP_LINK_DATA) return DRV_EBUSY;
            pending = queued = waiting = 0U;
            if (state == XCP_LINK_RESET_WAIT_ACK) { state = XCP_LINK_RESET_WAIT_ACCEPT; sent_ms = now_ms; accept_timer = 1U; retries_used = 0U; }
            else if (state == XCP_LINK_RESET_WAIT_ACCEPT_ACK) { state = XCP_LINK_READY; tx_id = 1U; rx_id = 0U; previous_len = 0U; reset_event = 1; }
            else if (state == XCP_LINK_READY) {
                tx_id = (uint8_t)((tx_id + 1U) & 7U);
                if (ext_phase == XCP_EXT_TX_ACK) {
                    if (((uint16_t)ext_chunk + 1U) * XCP_CHUNK_SIZE >= ext_size) { ext_phase = XCP_EXT_IDLE; ext_tx_data = NULL; ext_completed_ms = now_ms; ext_completed_valid = 1U; ext_events |= 1U; }
                    else { ++ext_chunk; if (ext_queue() != DRV_OK) recover(); }
                }
            }
        }
        return DRV_OK;
    }
    if (state != XCP_LINK_READY) return DRV_EBUSY;
    duplicate = previous_len == length && previous_len != 0U && memcmp(previous, data, length) == 0;
    if (v.message_id != rx_id && !(v.message_id == ((rx_id + 7U) & 7U) && duplicate)) { recover(); return DRV_ERROR; }
    if (v.extended) {
        /* Pull-mode packets are incompatible even if their bytes repeat. */
        if (v.request_chunk) { recover(); return DRV_ERROR; }
        if (duplicate) return queue_ack(v.message_id);
        /* 已建立事务期间不接纳竞争首块，也不推进接收序号。 */
        if (!v.request_chunk && v.chunk_number == 0U && ext_phase != XCP_EXT_IDLE &&
            (ext_phase != XCP_EXT_TX_ACK || ext_chunk != 0U)) return DRV_EBUSY;
        {
            if (ext_phase == XCP_EXT_TX_ACK && ext_chunk == 0U && direction == 0U && pending && !flight) { ext_cancel(); pending = queued = waiting = sent_once = 0U; }
            if (ext_phase == XCP_EXT_TX_ACK && ext_chunk == 0U && direction == 1U) return DRV_EBUSY;
            if (ext_phase == XCP_EXT_IDLE) {
                if (v.chunk_number != 0U) { recover(); return DRV_ERROR; }
                if (ext_ready || ext_rx_data == NULL || ext_rx_capacity < v.data_size) return DRV_EBUSY;
            } else if (ext_phase != XCP_EXT_RX_CHUNK || v.type != ext_type || v.data_size != ext_size || v.chunk_number != ext_chunk) { recover(); return DRV_ERROR; }
            ret = queue_ack(v.message_id); if (ret != DRV_OK) return ret;
            if (ext_phase == XCP_EXT_IDLE) { ext_size = v.data_size; ext_type = v.type; ext_chunk = 0U; ext_offset = 0U; }
            memcpy(ext_rx_data + ext_offset, v.data, v.data_length); ext_offset = (uint16_t)(ext_offset + v.data_length);
            if (ext_offset == ext_size) { ext_rx_completed_ms = now_ms; ext_rx_completed_valid = 1U; }
            ext_phase = XCP_EXT_RX_ACK; ext_ack_action = 1U;
        }
        memcpy(previous, data, length); previous_len = length; rx_id = (uint8_t)((rx_id + 1U) & 7U);
        return DRV_OK;
    }
    if (ext_phase != XCP_EXT_IDLE) return DRV_EBUSY;
    if (!duplicate && received) return DRV_EBUSY;
    ret = queue_ack(v.message_id); if (ret != DRV_OK) return ret;
    if (!duplicate) {
        memcpy(previous, data, length); previous_len = length;
        memcpy(rx_frame, data, length); rx_len = length; received = 1U; rx_id = (uint8_t)((rx_id + 1U) & 7U);
        if (direction == 1U) accept_seen = 0U;
    }
    return DRV_OK;
}
/** @brief 使用最近时间接收 PDU。 */
drv_err_t xcp_link_receive(const uint8_t *data, uint16_t length)
{
    return xcp_link_receive_at(data, length, now_time);
}
/** @brief 复制接收缓冲中的消息。 */
drv_err_t xcp_link_take(uint8_t *buffer, uint16_t capacity, uint16_t *length)
{
    if (buffer == NULL || length == NULL) return DRV_EINVAL;
    if (!received) return DRV_EBUSY;
    if (capacity < rx_len) return DRV_EINVAL;
    memcpy(buffer, rx_frame, rx_len); *length = rx_len; received = 0U; return DRV_OK;
}
/** @brief 根据完成发送或进入等待的时间检查超时。 */
void xcp_link_poll(uint32_t now_ms)
{
    now_time = now_ms;
    if (state == XCP_LINK_READY && (ext_phase == XCP_EXT_RX_CHUNK && (uint32_t)(now_ms - ext_since) >= ext_chunk_timeout)) { recover(); return; }
    if (state == XCP_LINK_RESET_WAIT_ACCEPT && accept_timer && (uint32_t)(now_ms - sent_ms) >= timeout_ms) {
        if (retries_used >= retry_limit) { recover(); return; }
        ++retries_used; accept_timer = 0U;
        pending = queued = 1U; waiting = 0U; state = XCP_LINK_RESET_WAIT_ACK;
        return;
    }
    if ((state != XCP_LINK_READY && state != XCP_LINK_RESET_WAIT_ACK && state != XCP_LINK_RESET_WAIT_ACCEPT_ACK) || !pending || !waiting || (uint32_t)(now_ms - sent_ms) < timeout_ms) return;
    if (retries_used >= retry_limit) { recover(); return; }
    ++retries_used; waiting = 0U; queued = 1U;
}
/** @brief 中止链路并清除未完成操作。 */
void xcp_link_disconnect(void)
{
    ext_cancel();
    pending = queued = waiting = sent_once = ack_pending = received = 0U;
    accept_ack_pending = 0U; previous_len = 0U; ext_ready = 0U; ext_events &= 4U;
    ext_completed_valid = ext_rx_completed_valid = 0U; state = XCP_LINK_DOWN;
}
/** @brief 返回链路当前状态。 */
xcp_link_state_t xcp_link_get_state(void) { return state; }

/** @brief 主控发起复位握手。 */
drv_err_t xcp_link_soft_reset(void)
{
    drv_err_t ret;
    if (direction != 1U) return DRV_EINVAL;
    if (reset_started || reset_event != 0) return DRV_EBUSY;
    if (state != XCP_LINK_READY && state != XCP_LINK_RECOVERY && state != XCP_LINK_RESET_FAILED) return DRV_ERROR;
    if (flight != XCP_LINK_NONE || ack_pending) return DRV_EBUSY;
    ret = xcp_build_standard_into(tx_frame, sizeof(tx_frame), XCP_TYPE_SOFT_RESET, direction, tx_id, NULL, 0U, &tx_len);
    if (ret != DRV_OK) return ret;
    ext_cancel(); ext_ready = 0U; ext_events &= 5U;
    ext_completed_valid = ext_rx_completed_valid = 0U; reset_started = 1U;
    pending = queued = 1U; waiting = sent_once = received = 0U; previous_len = 0U;
    retries_used = accept_timer = accept_seen = 0U; reset_event = 0; state = XCP_LINK_RESET_WAIT_ACK;
    return DRV_OK;
}
/** @brief 取出并清除复位事件。 */
int8_t xcp_link_take_reset_event(void)
{
    int8_t event = reset_event; reset_event = 0; return event;
}

/** @brief 设置扩展事务的独立超时。 */
drv_err_t xcp_link_ext_timeouts(uint32_t request_ms, uint32_t chunk_ms)
{
    if (!request_ms || !chunk_ms || request_ms > 0x7fffffffUL || chunk_ms > 0x7fffffffUL) return DRV_EINVAL;
    if (ext_phase != XCP_EXT_IDLE) return DRV_EBUSY;
    ext_request_timeout = request_ms; ext_chunk_timeout = chunk_ms; return DRV_OK;
}
/** @brief 注册由调用者提供的扩展接收缓冲。 */
drv_err_t xcp_link_ext_set_rx(uint8_t *buffer, uint16_t capacity)
{
    if (buffer == NULL || capacity == 0U) return DRV_EINVAL;
    if (ext_phase != XCP_EXT_IDLE || ext_ready) return DRV_EBUSY;
    ext_rx_data = buffer; ext_rx_capacity = capacity; return DRV_OK;
}
/** @brief 开始分块发送。 */
drv_err_t xcp_link_ext_send(uint8_t type, const uint8_t *data, uint16_t length)
{
    drv_err_t ret;
    if (state != XCP_LINK_READY) return DRV_ERROR;
    if (data == NULL || length == 0U || length > XCP_MAX_DATA || type > 31U) return DRV_EINVAL;
    if (pending || ack_pending || flight || ext_phase != XCP_EXT_IDLE || ext_ready || ext_events != 0U) return DRV_EBUSY;
    ext_type = type; ext_size = length; ext_chunk = 0U; ext_tx_data = data; ext_phase = XCP_EXT_TX_ACK;
    ret = ext_queue(); if (ret != DRV_OK) ext_cancel();
    return ret;
}
/** @brief 取出已收到的扩展消息描述。 */
drv_err_t xcp_link_ext_take(uint8_t *type, uint16_t *length)
{
    if (type == NULL || length == NULL) return DRV_EINVAL;
    if (!ext_ready) return DRV_EBUSY;
    *type = ext_type; *length = ext_size; ext_ready = 0U; return DRV_OK;
}
/** @brief 获取并清除扩展事务事件。 */
int8_t xcp_link_ext_event(void)
{
    if (ext_events & 4U) { ext_events &= (uint8_t)~4U; return -1; }
    if (ext_events & 1U) { ext_events &= (uint8_t)~1U; return 1; }
    if (ext_events & 2U) { ext_events &= (uint8_t)~2U; return 2; }
    return 0;
}

/** @brief 获取并清除复位开始事件。 */
uint8_t xcp_link_take_reset_started(void)
{
    uint8_t event = reset_started; reset_started = 0U; return event;
}

/** @brief 获取最近一次扩展发送完成的确认时刻。 */
drv_err_t xcp_link_ext_tx_completed_at(uint32_t *now_ms)
{
    if (now_ms == NULL) return DRV_EINVAL;
    if (!ext_completed_valid) return DRV_EBUSY;
    *now_ms = ext_completed_ms; return DRV_OK;
}

/** @brief 获取最近一个扩展消息末块接纳时间。 */
drv_err_t xcp_link_ext_rx_completed_at(uint32_t *now_ms)
{
    if (now_ms == NULL) return DRV_EINVAL;
    if (!ext_rx_completed_valid) return DRV_EBUSY;
    *now_ms = ext_rx_completed_ms; return DRV_OK;
}
