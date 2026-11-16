/** @file test_fwu_integration.c
 * @brief XCP 扩展消息与 FWU 模块端联调测试。
 */
#include "../xcp_link.h"
#include "../xcp_fwu.h"
#include "../xcp_fwu_storage.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
drv_err_t module_link_init(uint8_t,uint32_t,uint8_t);
drv_err_t module_link_next_tx(const uint8_t **,uint16_t *);
drv_err_t module_link_tx_done(uint8_t,uint32_t);
drv_err_t module_link_receive_at(const uint8_t *,uint16_t,uint32_t);
drv_err_t module_fwu_link_init(uint8_t *,uint16_t);
drv_err_t module_fwu_link_proc(void);
static uint8_t storage[264], host_rx[264], module_rx[264];
static unsigned marker, invalidated, activation_response_sent;
/** @brief 模拟目标支持检查。 */
drv_err_t xcp_fwu_storage_check_target(uint16_t id) { return id == 1U ? DRV_OK : DRV_EINVAL; }
/** @brief 存储准备模拟。 */
drv_err_t xcp_fwu_storage_prepare(uint16_t id,uint32_t size,uint32_t version) { (void)version; return id==1U && size==9U?DRV_OK:DRV_EINVAL; }
/** @brief 存储写入模拟。 */
drv_err_t xcp_fwu_storage_write(uint32_t o,const uint8_t *d,uint16_t n) { memcpy(storage+o,d,n);return DRV_OK; }
/** @brief 存储读取模拟。 */
drv_err_t xcp_fwu_storage_read(uint32_t o,uint8_t *d,uint16_t n) { memcpy(d,storage+o,n);return DRV_OK; }
/** @brief 结构验证模拟。 */
drv_err_t xcp_fwu_storage_validate(uint16_t id,uint32_t s,uint32_t v) { (void)v;return id==1U&&s==9U?DRV_OK:DRV_ERROR; }
/** @brief 标记验证模拟。 */
drv_err_t xcp_fwu_storage_mark_verified(void) { return DRV_OK; }
/** @brief 持久标记模拟。 */
drv_err_t xcp_fwu_storage_mark_activate(void) { ++marker;return DRV_OK; }
/** @brief 失效模拟。 */
drv_err_t xcp_fwu_storage_invalidate(void) { ++invalidated; return DRV_OK; }
/** @brief 发送并转发一帧。
 * @param host 1 表示主控发送
 * @param tick 当前时间
 * @return 是否发送
 */
static int pump(int host,uint32_t tick)
{
    const uint8_t *p;uint8_t frame[30];uint16_t n;drv_err_t r;xcp_pdu_view_t v;
    r=host?xcp_link_next_tx(&p,&n):module_link_next_tx(&p,&n);if(r==DRV_EBUSY)return 0;assert(r==DRV_OK);
    memcpy(frame,p,n);assert(xcp_parse(frame,n,&v)==DRV_OK);
    r=host?xcp_link_tx_done(1,tick):module_link_tx_done(1,tick);assert(r==DRV_OK);
    assert(module_fwu_link_proc()==DRV_OK);
    r=host?module_link_receive_at(frame,n,tick):xcp_link_receive_at(frame,n,tick);assert(r==DRV_OK);
    if(!host && v.extended && !v.request_chunk && v.type==XCP_TYPE_FW_RESPONSE && v.chunk_number==0U && v.data[0]==XCP_FWU_ACTIVATE)
        { assert(marker==0U && xcp_fwu_take_activation()==0U); activation_response_sent=1U; }
    assert(module_fwu_link_proc()==DRV_OK);return 1;
}
/** @brief 发送一条请求并等待完整业务响应。
 * @param req 请求字节
 * @param n 请求字节数
 * @param expected 期望状态
 */
static void exchange(const uint8_t *req,uint16_t n,uint8_t expected)
{
    unsigned i;int8_t e;uint8_t type;uint16_t len;int got=0;
    assert(xcp_link_ext_send(XCP_TYPE_FW_REQUEST,req,n)==DRV_OK);
    for(i=0;i<200;i++){
        int k=pump(1,i);k+=pump(0,i);
        while((e=xcp_link_ext_event())!=0){assert(e>0);if(e==2){assert(xcp_link_ext_take(&type,&len)==DRV_OK);assert(type==XCP_TYPE_FW_RESPONSE&&host_rx[0]==req[0]&&host_rx[1]==expected);got=1;}}
        if(!k && got)break;
    }
    assert(got);
}
/** @brief 最终确认后、FWU 消费事件前收到 Soft Reset，激活事件仍须交付一次。 */
static void activate_ack_reset_race(const uint8_t *req)
{
    unsigned i; const uint8_t *p; uint16_t n; uint8_t frame[30]; xcp_pdu_view_t v;
    assert(xcp_link_ext_send(XCP_TYPE_FW_REQUEST, req, 4U)==DRV_OK);
    for(i=0U;i<200U;++i) {
        (void)pump(1,(uint32_t)i); (void)pump(0,(uint32_t)i);
        if (activation_response_sent && xcp_link_next_tx(&p,&n)==DRV_OK) {
            memcpy(frame,p,n); assert(xcp_parse(frame,n,&v)==DRV_OK);
            assert(v.type==XCP_TYPE_GOODCRC);
            assert(xcp_link_tx_done(1U,(uint32_t)i)==DRV_OK);
            assert(module_link_receive_at(frame,n,(uint32_t)i)==DRV_OK);
            assert(marker==0U && xcp_fwu_take_activation()==0U);
            assert(xcp_build_standard_into(frame,sizeof frame,XCP_TYPE_SOFT_RESET,1U,0U,NULL,0U,&n)==DRV_OK);
            assert(module_link_receive_at(frame,n,(uint32_t)i)==DRV_OK);
            assert(module_fwu_link_proc()==DRV_OK);
            assert(xcp_fwu_get_state()==XCP_FWU_ACTIVATING && marker==1U);
            assert(xcp_fwu_take_activation()==1U && xcp_fwu_take_activation()==0U);
            return;
        }
    }
    assert(0 && "activation response not sent");
}
/** @brief 在完整链路上测试四种升级命令。
 * @return 成功返回 0
 */
int main(void)
{
    uint8_t req[17]={0};
    assert(xcp_link_init(1,100,2)==DRV_OK);assert(module_link_init(0,100,2)==DRV_OK);
    assert(xcp_link_ext_set_rx(host_rx,sizeof host_rx)==DRV_OK);assert(module_fwu_link_init(module_rx,sizeof module_rx)==DRV_OK);
    req[0]=XCP_FWU_BEGIN;req[2]=1;req[4]=9;req[8]=0x26;req[9]=0x39;req[10]=0xf4;req[11]=0xcb;exchange(req,16,XCP_FWU_OK);
    /* 接收中 Soft Reset 必须立即失效，新的 BEGIN 从零开始。 */
    { unsigned before=invalidated,i; assert(xcp_link_soft_reset()==DRV_OK);
      for(i=0;i<30U;i++){int count=pump(1,i);count+=pump(0,i);if(!count)break;}
      assert(invalidated>before && xcp_fwu_get_state()==XCP_FWU_IDLE); }
    exchange(req,16,XCP_FWU_OK);
    memset(req,0,sizeof req);req[0]=XCP_FWU_DATA;req[2]=1;memcpy(req+8,"123456789",9);exchange(req,17,XCP_FWU_OK);
    memset(req,0,sizeof req);req[0]=XCP_FWU_END;req[2]=1;req[4]=0x26;req[5]=0x39;req[6]=0xf4;req[7]=0xcb;exchange(req,8,XCP_FWU_VERIFIED_STATUS);
    memset(req,0,sizeof req);req[0]=XCP_FWU_ACTIVATE;req[2]=1;activate_ack_reset_race(req);
    puts("FWU integration passed");return 0;
}
