/** @file test_controller.c
 * @brief XCP-FWU 主控与模块双端模拟。
 */
#include "../xcp_link.h"
#include "../xcp_fwu.h"
#include "../xcp_fwu_controller.h"
#include "../xcp_fwu_storage.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
drv_err_t module_link_init(uint8_t,uint32_t,uint8_t);
drv_err_t module_link_next_tx(const uint8_t **,uint16_t *);
drv_err_t module_link_tx_done(uint8_t,uint32_t);
drv_err_t module_link_receive_at(const uint8_t *,uint16_t,uint32_t);
void module_link_poll(uint32_t);
drv_err_t module_fwu_link_init(uint8_t *,uint16_t);
drv_err_t module_fwu_link_proc(void);
static uint8_t memory[600], request[264], response[12], module_rx[264], image[257], last_data_response[30];
static uint16_t last_data_response_len;
static const uint32_t timeouts[6]={30U,30U,30U,30U,30U,30U};
static uint32_t tick; static unsigned write_count, invalidate_count, active_count, failure;
static uint8_t drop_response_opcode, corrupt_response, drop_activate_ack, ack_due, corrupt_offset, drop_reset;
/** @brief 检查目标模拟。 */
drv_err_t xcp_fwu_storage_check_target(uint16_t id) { return id==1U?DRV_OK:DRV_EINVAL; }
/** @brief 准备模拟。 */
drv_err_t xcp_fwu_storage_prepare(uint16_t id,uint32_t size,uint32_t version) { (void)version;return id==1U&&size<=sizeof memory?DRV_OK:DRV_EINVAL; }
/** @brief 写入模拟。 */
drv_err_t xcp_fwu_storage_write(uint32_t off,const uint8_t *data,uint16_t n) { if(failure==1U)return DRV_ERROR;memcpy(memory+off,data,n);++write_count;return DRV_OK; }
/** @brief 读取模拟。 */
drv_err_t xcp_fwu_storage_read(uint32_t off,uint8_t *data,uint16_t n) { memcpy(data,memory+off,n);return DRV_OK; }
/** @brief 结构验证模拟。 */
drv_err_t xcp_fwu_storage_validate(uint16_t id,uint32_t n,uint32_t v) { (void)id;(void)n;(void)v;return DRV_OK; }
/** @brief 验证标志模拟。 */
drv_err_t xcp_fwu_storage_mark_verified(void) { return DRV_OK; }
/** @brief 激活标志模拟。 */
drv_err_t xcp_fwu_storage_mark_activate(void) { ++active_count;return DRV_OK; }
/** @brief 候选失效模拟。 */
drv_err_t xcp_fwu_storage_invalidate(void) { ++invalidate_count;return DRV_OK; }
/** @brief 双端链路和存储初始化。 */
static void setup(void)
{
    unsigned i; tick=0; write_count=invalidate_count=active_count=failure=0U;
    drop_response_opcode=corrupt_response=drop_activate_ack=ack_due=corrupt_offset=drop_reset=0U; last_data_response_len=0U;
    for(i=0;i<sizeof image;++i) image[i]=(uint8_t)i;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK);assert(module_link_init(0U,10U,2U)==DRV_OK);
    assert(xcp_fwuc_init(request,sizeof request,response,sizeof response,timeouts)==DRV_OK);
    assert(module_fwu_link_init(module_rx,sizeof module_rx)==DRV_OK);
}
/** @brief 传递一个帧并调度主控和模块。
 * @param host 发送端为主控时为 1
 * @return 1 已传输，0 无可发送帧
 */
static int pump(int host)
{
    const uint8_t *p; uint8_t b[30];uint16_t n;drv_err_t r; xcp_pdu_view_t view;
    r=host?xcp_link_next_tx(&p,&n):module_link_next_tx(&p,&n);
    if(r==DRV_EBUSY || r==DRV_ERROR) return 0;
    assert(r==DRV_OK);memcpy(b,p,n);assert(xcp_parse(b,n,&view)==DRV_OK);
    r=host?xcp_link_tx_done(1U,tick):module_link_tx_done(1U,tick);assert(r==DRV_OK);
    xcp_fwuc_proc(tick); assert(module_fwu_link_proc()==DRV_OK);
    if(host && drop_reset && !view.extended && view.ndo==0U && view.type==XCP_TYPE_SOFT_RESET) return 1;
    if(host && corrupt_offset && view.extended && !view.request_chunk && view.type==XCP_TYPE_FW_REQUEST && view.chunk_number==0U && view.data[0]==XCP_FWU_DATA) { b[8]^=1U; corrupt_offset=0U; }
    if (!host && view.extended && !view.request_chunk && view.type==XCP_TYPE_FW_RESPONSE && view.chunk_number==0U) {
        if(view.data[0]==XCP_FWU_DATA) { memcpy(last_data_response,b,n); last_data_response_len=n; }
        if(view.data[0]==drop_response_opcode) return 1;
        if(view.data[0]==XCP_FWU_ACTIVATE && drop_activate_ack) ack_due=1U;
        if(corrupt_response==1U) { b[4]^=1U; corrupt_response=0U; }
        else if(corrupt_response==2U) { b[6]^=1U; corrupt_response=0U; }
    }
    if(host && ack_due && !view.extended && view.ndo==0U && view.type==XCP_TYPE_GOODCRC) { ack_due=drop_activate_ack=0U; return 1; }
    r=host?module_link_receive_at(b,n,tick):xcp_link_receive_at(b,n,tick);assert(r==DRV_OK);
    xcp_fwuc_proc(tick);assert(module_fwu_link_proc()==DRV_OK);return 1;
}
/** @brief 推动链路直到用户控制的 STEP 或终态。 */
static void run_until_step(void)
{
    unsigned i;
    for(i=0;i<10000U;i++){
        xcp_link_poll(tick);module_link_poll(tick);xcp_fwuc_proc(tick);assert(module_fwu_link_proc()==DRV_OK);
        if(xcp_fwuc_get_state()==XCP_FWUC_STEP || xcp_fwuc_get_state()==XCP_FWUC_DONE || xcp_fwuc_get_state()==XCP_FWUC_FAILED || xcp_fwuc_get_state()==XCP_FWUC_ACTIVATION_UNCERTAIN) return;
        (void)pump(1);(void)pump(0);++tick;
    }
    assert(0);
}
/** @brief 完整两包升级及 ACTIVATE。 */
static void full(void)
{
    setup();assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,1)==DRV_OK);
    run_until_step();assert(xcp_fwuc_get_state()==XCP_FWUC_STEP && xcp_fwuc_get_offset()==0);
    assert(xcp_fwuc_query()==DRV_OK);run_until_step();assert(xcp_fwuc_get_offset()==0);
    assert(xcp_fwuc_next()==DRV_OK);run_until_step();assert(xcp_fwuc_get_offset()==256);
    /* 重放上一条已处理响应，只重发 GoodCRC，不改变进度。 */
    assert(last_data_response_len>0U);
    assert(xcp_link_receive_at(last_data_response,last_data_response_len,tick)==DRV_OK);
    xcp_fwuc_proc(tick);assert(xcp_fwuc_get_offset()==256U);assert(pump(1));
    assert(xcp_fwuc_next()==DRV_OK);run_until_step();assert(xcp_fwuc_get_offset()==257 && write_count==2);
    assert(xcp_fwuc_next()==DRV_OK);run_until_step();assert(xcp_fwuc_get_status()==XCP_FWU_VERIFIED_STATUS);
    drop_activate_ack=1U;
    assert(xcp_fwuc_next()==DRV_OK);run_until_step();assert(xcp_fwuc_get_state()==XCP_FWUC_DONE);
    assert(xcp_fwuc_take_event()==XCP_FWUC_EVENT_ACTIVATION_ACCEPTED && active_count==0);
    assert(xcp_fwu_take_activation()==0U);
    tick+=10U; module_link_poll(tick); assert(pump(0)); assert(pump(1));
    assert(xcp_fwu_take_activation()==1U && active_count==1U);assert(memcmp(memory,image,sizeof image)==0);
}
/** @brief Verify BEGIN response is acknowledged before DATA is queued. */
static void begin_to_data_verify_only(void)
{
    unsigned iterations; uint32_t old_offset = 0xffffffffU; int begin_seen = 0;
    setup();
    assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,0)==DRV_OK);
    for(iterations=0;iterations<10000U;iterations++) {
        xcp_fwuc_event_t e;
        xcp_fwuc_proc(tick);
        if(xcp_fwuc_get_state()==XCP_FWUC_STEP) {
            drv_err_t ret;
            if(!begin_seen) { assert(xcp_fwuc_get_status()==XCP_FWU_OK && xcp_fwuc_get_offset()==0U);begin_seen=1;puts("BEGIN response OK -> STEP -> DATA"); }
            ret=xcp_fwuc_next();printf("next status=%d offset=%lu\n",ret,(unsigned long)xcp_fwuc_get_offset());assert(ret==DRV_OK);
        }
        e=xcp_fwuc_take_event();
        if(e==XCP_FWUC_EVENT_VERIFIED) {assert(begin_seen && write_count==2 && !memcmp(memory,image,sizeof image));puts("END VERIFIED");return;}
        assert(e==XCP_FWUC_EVENT_NONE);
        xcp_link_poll(tick);xcp_fwuc_proc(tick);module_link_poll(tick);assert(module_fwu_link_proc()==DRV_OK);
        (void)pump(1);(void)pump(0);
        if(old_offset!=xcp_fwuc_get_offset()) old_offset=xcp_fwuc_get_offset();
        ++tick;
    }
    assert(0 && "host loop did not finish");
}

/** @brief 正常业务取消。 */
static void abort_test(void)
{
    setup();assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,0)==DRV_OK);run_until_step();
    assert(xcp_fwuc_abort()==DRV_OK);run_until_step();
    assert(xcp_fwuc_get_state()==XCP_FWUC_DONE && xcp_fwuc_take_event()==XCP_FWUC_EVENT_ABORTED && xcp_fwuc_get_offset()==0U);
}
/** @brief 模块写失败触发 Soft Reset，不能推进偏移。 */
static void failed_write(void)
{
    setup();assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,0)==DRV_OK);run_until_step();
    failure=1U;assert(xcp_fwuc_next()==DRV_OK);run_until_step();
    assert(xcp_fwuc_get_state()==XCP_FWUC_FAILED && xcp_fwuc_get_offset()==0U && write_count==0U);
    assert(xcp_fwuc_take_event()==XCP_FWUC_EVENT_TERMINATED);
}
/** @brief 各业务响应超时后应复位或报告激活不确定。
 * @param opcode 被丢弃响应的操作码
 */
static void timeout_case(uint8_t opcode)
{
    setup();if(opcode==XCP_FWU_BEGIN)drop_response_opcode=opcode;
    assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,opcode==XCP_FWU_ACTIVATE)==DRV_OK);run_until_step();
    if(opcode!=XCP_FWU_BEGIN) {
        if(opcode==XCP_FWU_ABORT){drop_response_opcode=opcode;assert(xcp_fwuc_abort()==DRV_OK);run_until_step();}
        else if(opcode==XCP_FWU_QUERY){drop_response_opcode=opcode;assert(xcp_fwuc_query()==DRV_OK);run_until_step();}
        else {
            if(opcode==XCP_FWU_DATA)drop_response_opcode=opcode;
            assert(xcp_fwuc_next()==DRV_OK);run_until_step();
            if(opcode!=XCP_FWU_DATA) {
                assert(xcp_fwuc_next()==DRV_OK);run_until_step();
                if(opcode==XCP_FWU_END)drop_response_opcode=opcode;
                assert(xcp_fwuc_next()==DRV_OK);run_until_step();
                if(opcode==XCP_FWU_ACTIVATE){drop_response_opcode=opcode;assert(xcp_fwuc_next()==DRV_OK);run_until_step();}
            }
        }
    }
    if(opcode==XCP_FWU_ACTIVATE) {
        assert(xcp_fwuc_get_state()==XCP_FWUC_ACTIVATION_UNCERTAIN && xcp_fwuc_take_event()==XCP_FWUC_EVENT_UNCERTAIN);
        assert(active_count==0 && xcp_fwu_take_activation()==0U);
    } else {
        assert(xcp_fwuc_get_state()==XCP_FWUC_FAILED && xcp_fwuc_take_event()==XCP_FWUC_EVENT_TERMINATED && xcp_fwuc_get_offset()==0U);
        drop_response_opcode=0U;
        assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,0)==DRV_OK);run_until_step();assert(xcp_fwuc_get_offset()==0U);
        assert(xcp_fwuc_abort()==DRV_OK);run_until_step();
    }
}
/** @brief 错误 Opcode 或 ImageID 不得推进升级。 */
static void wrong_response(uint8_t mode)
{
    setup();corrupt_response=mode;
    assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,0)==DRV_OK);run_until_step();
    assert(xcp_fwuc_get_state()==XCP_FWUC_FAILED && xcp_fwuc_get_offset()==0U);
    assert(xcp_fwuc_take_event()==XCP_FWUC_EVENT_TERMINATED);
}
/** @brief 验证固件 CRC 错误不会变成 VERIFIED。 */
static void crc_error_test(void)
{
    setup();assert(xcp_fwuc_start(1,image,sizeof image,0,0,0)==DRV_OK);run_until_step();
    assert(xcp_fwuc_next()==DRV_OK);run_until_step();assert(xcp_fwuc_next()==DRV_OK);run_until_step();
    assert(xcp_fwuc_next()==DRV_OK);run_until_step();
    assert(xcp_fwuc_get_state()==XCP_FWUC_FAILED && xcp_fwuc_get_status()==XCP_FWU_CRC_ERROR);
}
/** @brief 处理 OFFSET_ERROR 而不推进固件偏移。 */
static void offset_error_test(void)
{
    setup();assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,0)==DRV_OK);run_until_step();
    corrupt_offset=1U;assert(xcp_fwuc_next()==DRV_OK);run_until_step();
    assert(xcp_fwuc_get_state()==XCP_FWUC_FAILED && xcp_fwuc_get_status()==XCP_FWU_OFFSET_ERROR && write_count==0U && xcp_fwuc_get_offset()==0U);
}
/** @brief 复位握手失败后不能继续发送。 */
static void reset_failure_test(void)
{
    setup();assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,0)==DRV_OK);run_until_step();
    drop_reset=1U;assert(xcp_fwuc_cancel()==DRV_OK);run_until_step();
    assert(xcp_fwuc_get_state()==XCP_FWUC_FAILED && xcp_fwuc_take_event()==XCP_FWUC_EVENT_FAILED);
    assert(xcp_fwuc_start(1,image,sizeof image,0x1b27ca87UL,0,0)==DRV_ERROR);
}
/** @brief 运行主控联调测试。
 * @return 成功返回 0
 */
int main(int argc,char **argv){
    if(argc>1 && strcmp(argv[1],"verify_only")==0) begin_to_data_verify_only();
    else if(argc>1 && strcmp(argv[1],"activate_timeout")==0) timeout_case(XCP_FWU_ACTIVATE);
    else { abort_test();failed_write();timeout_case(XCP_FWU_BEGIN);timeout_case(XCP_FWU_DATA);timeout_case(XCP_FWU_END);timeout_case(XCP_FWU_ABORT);timeout_case(XCP_FWU_QUERY);wrong_response(1);wrong_response(2);crc_error_test();offset_error_test();reset_failure_test();full(); }
    puts("controller tests passed");return 0;
}

