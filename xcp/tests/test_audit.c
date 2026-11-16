/** @file test_audit.c
 * @brief 链路事件与发送缓冲生命周期回归测试。
 */
#include "../xcp_link.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
/** @brief 消息队列中不能覆盖尚未消费的发送完成事件。 */
static void event_not_coalesced(void)
{
    uint8_t b=1,ack[2]; uint16_t n; const uint8_t *p;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK);
    assert(xcp_link_ext_send(10U,&b,1U)==DRV_OK);
    assert(xcp_link_next_tx(&p,&n)==DRV_OK);assert(xcp_link_tx_done(1U,0U)==DRV_OK);
    assert(xcp_build_standard_into(ack,2U,XCP_TYPE_GOODCRC,0U,0U,NULL,0U,&n)==DRV_OK);
    assert(xcp_link_receive_at(ack,n,1U)==DRV_OK);
    assert(xcp_link_ext_send(10U,&b,1U)==DRV_EBUSY);
    assert(xcp_link_ext_event()==1);
    assert(xcp_link_ext_send(10U,&b,1U)==DRV_OK);
}
/** @brief 复位必须丢弃已完成但未交付的旧接收消息。 */
static void reset_discards_old_rx(void)
{
    uint8_t b[30],rx[8],v=5,type;uint16_t n;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK);assert(xcp_link_ext_set_rx(rx,sizeof(rx))==DRV_OK);
    assert(xcp_build_chunk(b,10U,0U,0U,1U,0U,0U,&v,1U,&n)==DRV_OK);
    assert(xcp_link_receive_at(b,n,1U)==DRV_OK);
    {const uint8_t *p;assert(xcp_link_next_tx(&p,&n)==DRV_OK);assert(xcp_link_tx_done(1U,2U)==DRV_OK);}
    assert(xcp_link_soft_reset()==DRV_OK);
    assert(xcp_link_ext_take(&type,&n)==DRV_EBUSY);
}
/** @brief 断线后不能覆盖底层尚持有的发送帧。 */
static void disconnect_retains_inflight(void)
{
    const uint8_t *p;uint16_t n;uint8_t bytes[30],payload[4]={1,2,3,4};
    assert(xcp_link_init(1U,10U,2U)==DRV_OK);
    assert(xcp_link_send(2U,payload,4U)==DRV_OK);assert(xcp_link_next_tx(&p,&n)==DRV_OK);
    {unsigned i;for(i=0;i<n;i++)bytes[i]=p[i];}
    xcp_link_disconnect();
    assert(xcp_link_init(0U,10U,2U)==DRV_EBUSY);
    {unsigned i;for(i=0;i<n;i++)assert(bytes[i]==p[i]);}
    assert(xcp_link_tx_done(0U,1U)==DRV_OK);
    assert(xcp_link_get_state()==XCP_LINK_DOWN);
    assert(xcp_link_init(0U,10U,2U)==DRV_OK);
}
/** @brief 回绕时优先处理同刻确认，再判断超时。 */
static void tick_wrap(void)
{
    const uint8_t *p; uint16_t n; uint8_t ack[2], data[4]={0};
    assert(xcp_link_init(1U,10U,0U)==DRV_OK);
    assert(xcp_link_send(2U,data,4U)==DRV_OK); assert(xcp_link_next_tx(&p,&n)==DRV_OK);
    assert(xcp_link_tx_done(1U,0xfffffffaUL)==DRV_OK);
    assert(xcp_build_standard_into(ack,2U,XCP_TYPE_GOODCRC,0U,0U,NULL,0U,&n)==DRV_OK);
    assert(xcp_link_receive_at(ack,n,4U)==DRV_OK); xcp_link_poll(4U);
    assert(xcp_link_get_state()==XCP_LINK_READY);
    assert(xcp_link_send(2U,data,4U)==DRV_OK); assert(xcp_link_next_tx(&p,&n)==DRV_OK);
    assert(xcp_link_tx_done(1U,0xfffffffaUL)==DRV_OK);
    xcp_link_poll(3U); assert(xcp_link_get_state()==XCP_LINK_READY);
    xcp_link_poll(4U); assert(xcp_link_get_state()==XCP_LINK_RECOVERY);
}
/** @brief PDU 视图引用源缓冲，重用源缓冲会改变视图数据。 */
static void view_lifetime(void)
{
    uint8_t b[30], d[4]={1,2,3,4};uint16_t n;xcp_pdu_view_t v;
    assert(xcp_build_standard(b,2U,0U,0U,d,4U,&n)==DRV_OK);
    assert(xcp_parse(b,n,&v)==DRV_OK && v.data[0]==1U);
    b[2]=9U;assert(v.data[0]==9U);
}
/** @brief 连续完成事件必须逐个消费，覆盖序号回绕。 */
static void event_pressure(void)
{
    uint8_t b=1, ack[2];const uint8_t *p;uint16_t n;unsigned i;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK);
    for(i=0;i<24U;i++) {
        assert(xcp_link_ext_send(10U,&b,1U)==DRV_OK);
        assert(xcp_link_next_tx(&p,&n)==DRV_OK);assert(xcp_link_tx_done(1U,i)==DRV_OK);
        assert(xcp_build_standard_into(ack,2U,XCP_TYPE_GOODCRC,0U,(uint8_t)(i&7U),NULL,0U,&n)==DRV_OK);
        assert(xcp_link_receive_at(ack,n,i)==DRV_OK);
        assert(xcp_link_ext_send(10U,&b,1U)==DRV_EBUSY);
        assert(xcp_link_ext_event()==1 && xcp_link_ext_event()==0);
    }
}
/** @brief 重建后同 ID 的旧帧不可凭现有字段识别。 */
static void replay_ambiguity(void)
{
    uint8_t frame[30], payload[4]={1,2,3,4}, out[30]; uint16_t n;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK);
    assert(xcp_build_standard(frame,2U,0U,0U,payload,4U,&n)==DRV_OK);
    assert(xcp_link_receive_at(frame,n,0U)==DRV_OK);
    xcp_link_disconnect(); assert(xcp_link_init(1U,10U,2U)==DRV_OK);
    /* 证明接收器无法区分旧帧，物理层必须在重建时排空。 */
    assert(xcp_link_receive_at(frame,n,1U)==DRV_OK);
    assert(xcp_link_take(out,sizeof(out),&n)==DRV_OK);
}
/** @brief 复位完成事件未消费时禁止开始下一轮，避免事件合并。 */
static void reset_event_pressure(void)
{
    const uint8_t *p;uint8_t frame[2];uint16_t n;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK);assert(xcp_link_soft_reset()==DRV_OK);
    assert(xcp_link_next_tx(&p,&n)==DRV_OK);assert(xcp_link_tx_done(1U,0U)==DRV_OK);
    assert(xcp_build_standard_into(frame,2U,XCP_TYPE_GOODCRC,0U,0U,NULL,0U,&n)==DRV_OK);
    assert(xcp_link_receive_at(frame,n,0U)==DRV_OK);
    assert(xcp_build_standard_into(frame,2U,XCP_TYPE_ACCEPT,0U,0U,NULL,0U,&n)==DRV_OK);
    assert(xcp_link_receive_at(frame,n,1U)==DRV_OK);
    assert(xcp_link_next_tx(&p,&n)==DRV_OK);assert(xcp_link_tx_done(1U,1U)==DRV_OK);
    assert(xcp_link_soft_reset()==DRV_EBUSY);
    assert(xcp_link_take_reset_started()==1U && xcp_link_take_reset_event()==1);
    assert(xcp_link_soft_reset()==DRV_OK);
}
/** @brief 运行审查回归。
 * @return 0 成功
 */
int main(int argc, char **argv) {
    if (argc == 1 || strcmp(argv[1], "event") == 0) event_not_coalesced();
    if (argc == 1 || strcmp(argv[1], "reset") == 0) reset_discards_old_rx();
    if (argc == 1 || strcmp(argv[1], "dma") == 0) disconnect_retains_inflight();
    if (argc == 1 || strcmp(argv[1], "time") == 0) tick_wrap();
    if (argc == 1 || strcmp(argv[1], "view") == 0) view_lifetime();
    if (argc == 1 || strcmp(argv[1], "pressure") == 0) event_pressure();
    if (argc == 1 || strcmp(argv[1], "replay") == 0) replay_ambiguity();
    if (argc == 1 || strcmp(argv[1], "reset_events") == 0) reset_event_pressure();
    puts("audit tests passed"); return 0;
}
