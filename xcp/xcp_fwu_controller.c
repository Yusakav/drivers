/** @file xcp_fwu_controller.c
 * @brief XCP-FWU 主控端单请求升级流程。
 */
#include "xcp_fwu_controller.h"
#include "xcp_fwu.h"
#include "xcp_link.h"
#include <stddef.h>
#include <string.h>
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "xcp_fwu_controller.c"
#include "../common/logger.h"
#define XCP_FWUC_MAX_BLOCK 256U /**< FW_DATA 最大数据长度 */
#define XCP_FWUC_REQUEST_CAPACITY 264U /**< 8 字节 DATA 头和 256 字节数据 */
static xcp_fwuc_state_t state;
static xcp_fwuc_event_t event;
static uint8_t *request_buffer, *response_buffer;
static const uint8_t *firmware;
static uint32_t image_size, image_crc, image_version, offset, expected_offset, deadline_start;
static uint32_t timeouts[6];
static uint16_t image_id, request_length;
static uint8_t current_opcode, auto_activate, last_status, verified;
/** @brief 小端写入 16 位。
 * @param p 输出位置
 * @param v 写入值
 */
static void put16(uint8_t *p, uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
/** @brief 小端写入 32 位。
 * @param p 输出位置
 * @param v 写入值
 */
static void put32(uint8_t *p, uint32_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
/** @brief 小端读取 16 位。
 * @param p 输入位置
 * @return 读取值
 */
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1]<<8)); }
/** @brief 小端读取 32 位。
 * @param p 输入位置
 * @return 读取值
 */
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24); }
/** @brief 清除升级上下文并安排软复位。 */
static void recover(void)
{
    firmware = NULL; image_size = offset = expected_offset = 0U; verified = 0U;
    state = XCP_FWUC_RESET_START; LOG_W("FWU recovery requested");
}
/** @brief 标记激活结果不确定，禁止自动重新激活。 */
static void uncertain(void)
{
    firmware = NULL; state = XCP_FWUC_ACTIVATION_UNCERTAIN; event = XCP_FWUC_EVENT_UNCERTAIN;
    LOG_W("activation result uncertain");
}
/** @brief 构造并交给链路发送单条业务请求。
 * @param opcode 请求操作码
 * @return DRV_OK 已排队；其他错误来自链路
 */
static drv_err_t send_request(uint8_t opcode)
{
    uint32_t left; uint16_t count; drv_err_t ret;
    request_buffer[0]=opcode; request_buffer[1]=0U; put16(request_buffer+2U,image_id);
    switch (opcode) {
    case XCP_FWU_BEGIN:
        put32(request_buffer+4U,image_size); put32(request_buffer+8U,image_crc); put32(request_buffer+12U,image_version); request_length=16U; break;
    case XCP_FWU_DATA:
        left=image_size-offset; count=(uint16_t)(left>XCP_FWUC_MAX_BLOCK?XCP_FWUC_MAX_BLOCK:left);
        if (!count || firmware == NULL) return DRV_EINVAL;
        put32(request_buffer+4U,offset); memcpy(request_buffer+8U,firmware+offset,count);
        expected_offset=offset+count; request_length=(uint16_t)(8U+count); break;
    case XCP_FWU_END: put32(request_buffer+4U,image_crc); request_length=8U; break;
    case XCP_FWU_ACTIVATE: case XCP_FWU_QUERY: case XCP_FWU_ABORT: request_length=4U; break;
    default: return DRV_EINVAL;
    }
    ret=xcp_link_ext_send(XCP_TYPE_FW_REQUEST,request_buffer,request_length);
    if (ret==DRV_OK) { current_opcode=opcode; state=XCP_FWUC_SENDING; }
    return ret;
}
/** @brief 初始化所需缓冲区和业务超时。 */
drv_err_t xcp_fwuc_init(uint8_t *request_buf, uint16_t request_capacity, uint8_t *response_buf, uint16_t response_capacity, const uint32_t timeouts_ms[6])
{
    uint8_t i; drv_err_t ret;
    if (request_buf==NULL || response_buf==NULL || timeouts_ms==NULL || request_capacity<XCP_FWUC_REQUEST_CAPACITY || response_capacity<12U) return DRV_EINVAL;
    for(i=0U;i<6U;++i) if(timeouts_ms[i]==0U || timeouts_ms[i]>0x7fffffffUL) return DRV_EINVAL;
    if (request_buffer != NULL && state!=XCP_FWUC_IDLE && state!=XCP_FWUC_DONE && state!=XCP_FWUC_FAILED) return DRV_EBUSY;
    ret=xcp_link_ext_set_rx(response_buf,response_capacity); if(ret!=DRV_OK) return ret;
    for(i=0U;i<6U;++i) timeouts[i]=timeouts_ms[i];
    request_buffer=request_buf; response_buffer=response_buf; firmware=NULL; image_size=offset=0U;
    state=XCP_FWUC_IDLE; event=XCP_FWUC_EVENT_NONE; last_status=0xffU; verified=0U; return DRV_OK;
}
/** @brief 从零建立升级事务并发送 BEGIN。 */
drv_err_t xcp_fwuc_start(uint16_t id, const uint8_t *image, uint32_t size, uint32_t crc32, uint32_t version, uint8_t activate)
{
    drv_err_t ret;
    if (request_buffer==NULL) return DRV_ERROR;
    if (image==NULL || size==0U || activate>1U) return DRV_EINVAL;
    if (state!=XCP_FWUC_IDLE && state!=XCP_FWUC_DONE && state!=XCP_FWUC_FAILED) return DRV_EBUSY;
    if (xcp_link_get_state()!=XCP_LINK_READY) return DRV_ERROR;
    image_id=id; firmware=image; image_size=size; image_crc=crc32; image_version=version; offset=expected_offset=0U;
    auto_activate=activate; verified=0U; last_status=0xffU; event=XCP_FWUC_EVENT_NONE;
    ret=send_request(XCP_FWU_BEGIN); if(ret!=DRV_OK) { firmware=NULL; state=XCP_FWUC_IDLE; } return ret;
}
/** @brief 发起当前事务查询。 */
drv_err_t xcp_fwuc_query(void) { if(state!=XCP_FWUC_STEP) return DRV_EBUSY; return send_request(XCP_FWU_QUERY); }
/** @brief 发起正常业务取消。 */
drv_err_t xcp_fwuc_abort(void) { if(state!=XCP_FWUC_STEP) return DRV_EBUSY; return send_request(XCP_FWU_ABORT); }
/** @brief 中止升级并安排软复位。 */
drv_err_t xcp_fwuc_cancel(void)
{
    if (request_buffer==NULL || xcp_link_get_state()==XCP_LINK_DOWN) return DRV_ERROR;
    if (state==XCP_FWUC_ACTIVATION_UNCERTAIN || ((state==XCP_FWUC_SENDING || state==XCP_FWUC_WAIT_RESPONSE) && current_opcode==XCP_FWU_ACTIVATE)) { uncertain(); return DRV_EBUSY; }
    if (state!=XCP_FWUC_STEP && state!=XCP_FWUC_SENDING && state!=XCP_FWUC_WAIT_RESPONSE) return DRV_EBUSY;
    recover(); return DRV_OK;
}
/** @brief 检验响应字段并驱动业务状态。
 * @param length 扩展响应长度
 */
static void handle_response(uint16_t length)
{
    uint8_t code; uint32_t next;
    if (state!=XCP_FWUC_WAIT_RESPONSE || length!=(current_opcode==XCP_FWU_BEGIN?12U:8U) || response_buffer[0]!=current_opcode || get16(response_buffer+2U)!=image_id) return;
    code=response_buffer[1]; next=get32(response_buffer+4U);
    if (code> XCP_FWU_NOT_SUPPORTED) return;
    if (current_opcode==XCP_FWU_BEGIN && (response_buffer[10]!=0U || response_buffer[11]!=0U)) return;
    if (code!=XCP_FWU_OK && !(current_opcode==XCP_FWU_END && code==XCP_FWU_VERIFIED_STATUS) && !(current_opcode==XCP_FWU_QUERY && code==XCP_FWU_VERIFIED_STATUS)) {
        last_status=code; recover(); return;
    }
    switch(current_opcode) {
    case XCP_FWU_BEGIN:
        if(next!=0U || get16(response_buffer+8U)!=256U) return;
        last_status=code; state=XCP_FWUC_STEP; break;
    case XCP_FWU_DATA:
        if(next!=expected_offset) return;
        last_status=code; offset=next; state=XCP_FWUC_STEP; break;
    case XCP_FWU_END:
        if(code!=XCP_FWU_VERIFIED_STATUS || next!=offset) return;
        last_status=code; verified=1U;
        if(auto_activate) state=XCP_FWUC_STEP;
        else { firmware=NULL; state=XCP_FWUC_DONE; event=XCP_FWUC_EVENT_VERIFIED; }
        break;
    case XCP_FWU_ACTIVATE:
        if(next!=offset) return;
        last_status=code; firmware=NULL; state=XCP_FWUC_DONE; event=XCP_FWUC_EVENT_ACTIVATION_ACCEPTED; break;
    case XCP_FWU_QUERY:
        if(next!=offset) return;
        last_status=code; state=XCP_FWUC_STEP; break;
    case XCP_FWU_ABORT:
        if(next!=0U) return;
        last_status=code; firmware=NULL; offset=0U; state=XCP_FWUC_DONE; event=XCP_FWUC_EVENT_ABORTED; break;
    default: break;
    }
}
/** @brief 消费扩展链路事件、处理超时和状态转换。 */
void xcp_fwuc_proc(uint32_t now_ms)
{
    int8_t link_event, reset_result; uint8_t type; uint16_t length; uint32_t rx_ms; drv_err_t ret;
    if (request_buffer==NULL) return;
    if (xcp_link_take_reset_started()) {
        if (state!=XCP_FWUC_RESET_START && state!=XCP_FWUC_RESET_WAIT) {
            if ((state==XCP_FWUC_SENDING || state==XCP_FWUC_WAIT_RESPONSE) && current_opcode==XCP_FWU_ACTIVATE) uncertain();
            else { firmware=NULL; offset=expected_offset=0U; state=XCP_FWUC_RESET_WAIT; }
        }
    }
    reset_result=xcp_link_take_reset_event();
    if (state==XCP_FWUC_RESET_WAIT && reset_result!=0) {
        state=XCP_FWUC_FAILED; event=reset_result>0?XCP_FWUC_EVENT_TERMINATED:XCP_FWUC_EVENT_FAILED;
    }
    while ((link_event=xcp_link_ext_event())!=0) {
        if (link_event<0) {
            if (state==XCP_FWUC_SENDING && current_opcode==XCP_FWU_ACTIVATE) uncertain();
            else if (state==XCP_FWUC_SENDING || state==XCP_FWUC_WAIT_RESPONSE || state==XCP_FWUC_STEP) recover();
        } else if (link_event==1) {
            if (state==XCP_FWUC_SENDING) {
                ret=xcp_link_ext_tx_completed_at(&deadline_start);
                if(ret!=DRV_OK) { recover(); break; }
                state=XCP_FWUC_WAIT_RESPONSE;
            }
        } else if (link_event==2) {
            ret=xcp_link_ext_take(&type,&length);
            if(ret==DRV_OK && type==XCP_TYPE_FW_RESPONSE && state==XCP_FWUC_WAIT_RESPONSE) {
                if (xcp_link_ext_rx_completed_at(&rx_ms)!=DRV_OK || (uint32_t)(rx_ms-deadline_start)>=timeouts[current_opcode-1U]) {
                    if (current_opcode==XCP_FWU_ACTIVATE) uncertain(); else recover();
                } else handle_response(length);
            }
        }
    }
    if (state==XCP_FWUC_WAIT_RESPONSE && (uint32_t)(now_ms-deadline_start)>=timeouts[current_opcode-1U]) {
        if(current_opcode==XCP_FWU_ACTIVATE) uncertain(); else recover();
    }
    if ((state==XCP_FWUC_SENDING || state==XCP_FWUC_WAIT_RESPONSE || state==XCP_FWUC_STEP) && xcp_link_get_state()!=XCP_LINK_READY) {
        if(current_opcode==XCP_FWU_ACTIVATE) uncertain(); else recover();
    }
    if(state==XCP_FWUC_RESET_START) {
        ret=xcp_link_soft_reset();
        if(ret==DRV_OK) state=XCP_FWUC_RESET_WAIT;
        else if(ret!=DRV_EBUSY) { state=XCP_FWUC_FAILED; event=XCP_FWUC_EVENT_FAILED; }
    } else if(state==XCP_FWUC_RESET_WAIT && (xcp_link_get_state()==XCP_LINK_RESET_FAILED || xcp_link_get_state()==XCP_LINK_DOWN)) {
        state=XCP_FWUC_FAILED; event=XCP_FWUC_EVENT_FAILED;
    }
    /* STEP 保留一个轮询间隔，允许上层调用 QUERY 或 ABORT。 */
}
/** @brief 在 STEP 状态推动下一条升级命令。
 * @return DRV_OK 已排队；DRV_EBUSY 当前不可推进；其他错误来自链路
 */
drv_err_t xcp_fwuc_next(void)
{
    if(state!=XCP_FWUC_STEP) return DRV_EBUSY;
    return send_request(offset<image_size?XCP_FWU_DATA:(verified?XCP_FWU_ACTIVATE:XCP_FWU_END));
}
/** @brief 获取当前状态。 */
xcp_fwuc_state_t xcp_fwuc_get_state(void) { return state; }
/** @brief 获取当前已确认偏移。 */
uint32_t xcp_fwuc_get_offset(void) { return offset; }
/** @brief 获取最近 FWU 响应状态。 */
uint8_t xcp_fwuc_get_status(void) { return last_status; }
/** @brief 获取并清除升级事件。 */
xcp_fwuc_event_t xcp_fwuc_take_event(void) { xcp_fwuc_event_t value=event; event=XCP_FWUC_EVENT_NONE; return value; }
