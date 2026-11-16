/** @file test_reset.c
 * @brief XCP 双端软复位握手模拟。
 */
#include "../xcp_link.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
drv_err_t module_link_init(uint8_t, uint32_t, uint8_t);
drv_err_t module_link_send(uint8_t, const uint8_t *, uint8_t);
drv_err_t module_link_next_tx(const uint8_t **, uint16_t *);
drv_err_t module_link_tx_done(uint8_t, uint32_t);
drv_err_t module_link_receive_at(const uint8_t *, uint16_t, uint32_t);
drv_err_t module_link_take(uint8_t *, uint16_t, uint16_t *);
void module_link_poll(uint32_t);
xcp_link_state_t module_link_get_state(void);
drv_err_t module_link_soft_reset(void);
int8_t module_link_take_reset_event(void);
uint8_t module_link_take_reset_started(void);
/** @brief 完成一帧发送并可选择向对端交付。
 * @param from_controller 为 1 时从主控发送
 * @param deliver 为 1 时交付帧
 * @param now 模拟毫秒数
 * @return 被发送的消息类型
 */
static uint8_t transmit(int from_controller, int deliver, uint32_t now)
{
    const uint8_t *ptr; uint8_t frame[XCP_MAX_PDU]; uint16_t len; xcp_pdu_view_t v; drv_err_t ret;
    ret = from_controller ? xcp_link_next_tx(&ptr, &len) : module_link_next_tx(&ptr, &len);
    assert(ret == DRV_OK); memcpy(frame, ptr, len); assert(xcp_parse(frame, len, &v) == DRV_OK);
    ret = from_controller ? xcp_link_tx_done(1U, now) : module_link_tx_done(1U, now); assert(ret == DRV_OK);
    if (deliver) {
        ret = from_controller ? module_link_receive_at(frame, len, now) : xcp_link_receive_at(frame, len, now);
        assert(ret == DRV_OK);
    }
    return v.type;
}
/** @brief 初始化主控和模块。 */
static void setup(void)
{
    assert(xcp_link_init(1U, 10U, 2U) == DRV_OK);
    assert(module_link_init(0U, 10U, 2U) == DRV_OK);
    assert(module_link_soft_reset() == DRV_EINVAL);
}
/** @brief 检查双方最终恢复且事件只报告一次。 */
static void completed(void)
{
    assert(xcp_link_get_state() == XCP_LINK_READY && module_link_get_state() == XCP_LINK_READY);
    assert(xcp_link_take_reset_event() == 1 && xcp_link_take_reset_event() == 0);
    assert(module_link_take_reset_event() == 1 && module_link_take_reset_event() == 0);
}
/** @brief 普通消息往返，用来检查复位后的双向 ID。 */
static void ordinary(void)
{
    uint8_t b[30], d[4] = {1,2,3,4}; uint16_t n; xcp_pdu_view_t view;
    assert(xcp_link_send(2U, d, 4U) == DRV_OK); assert(transmit(1, 1, 40U) == 2U);
    assert(module_link_take(b, sizeof(b), &n) == DRV_OK); assert(xcp_parse(b,n,&view)==DRV_OK && view.message_id==0U);
    assert(transmit(0, 1, 40U) == XCP_TYPE_GOODCRC);
    assert(module_link_send(2U, d, 4U) == DRV_OK); assert(transmit(0, 1, 41U) == 2U);
    assert(xcp_link_take(b, sizeof(b), &n) == DRV_OK); assert(xcp_parse(b,n,&view)==DRV_OK && view.message_id==1U);
    assert(transmit(1, 1, 41U) == XCP_TYPE_GOODCRC);
}
/** @brief 检查基本握手和结束后双向流量。 */
static void normal(void)
{
    setup(); assert(xcp_link_soft_reset() == DRV_OK);
    assert(transmit(1,1,0)==XCP_TYPE_SOFT_RESET); assert(transmit(0,1,0)==XCP_TYPE_GOODCRC);
    assert(transmit(0,1,1)==XCP_TYPE_ACCEPT); assert(transmit(1,1,1)==XCP_TYPE_GOODCRC);
    completed(); ordinary();
}
/** @brief 丢失复位确认并触发同一复位帧重传。 */
static void lost_reset_ack(void)
{
    setup(); assert(xcp_link_soft_reset()==DRV_OK); transmit(1,1,0); transmit(0,0,0);
    xcp_link_poll(10U); assert(transmit(1,1,10)==XCP_TYPE_SOFT_RESET);
    assert(transmit(0,1,10)==XCP_TYPE_GOODCRC); assert(transmit(0,1,11)==XCP_TYPE_ACCEPT);
    assert(transmit(1,1,11)==XCP_TYPE_GOODCRC); completed();
}
/** @brief 分别丢失 Accept 或其 GoodCRC。 */
static void lost_accept(int lose_ack)
{
    setup(); assert(xcp_link_soft_reset()==DRV_OK); transmit(1,1,0); transmit(0,1,0);
    transmit(0,lose_ack,1);
    if (lose_ack) { transmit(1,0,1); assert(xcp_link_take_reset_event()==1); }
    module_link_poll(11U); transmit(0,1,11); transmit(1,1,11);
    if (lose_ack) assert(xcp_link_take_reset_event()==0); else assert(xcp_link_take_reset_event()==1);
    assert(module_link_take_reset_event()==1 && module_link_take_reset_event()==0);
    assert(xcp_link_get_state()==XCP_LINK_READY && module_link_get_state()==XCP_LINK_READY);
}
/** @brief 复位超时、旧流量与丢失复位确认但 Accept 到达。 */
static void extra(void)
{
    uint8_t old[30], d[4]={0}; uint16_t n;
    setup(); assert(xcp_build_standard(old,2U,0U,6U,d,4U,&n)==DRV_OK);
    assert(xcp_link_soft_reset()==DRV_OK); assert(xcp_link_receive_at(old,n,0)==DRV_EBUSY);
    transmit(1,0,0); xcp_link_poll(10); transmit(1,0,10); xcp_link_poll(20); transmit(1,0,20); xcp_link_poll(30);
    assert(xcp_link_get_state()==XCP_LINK_RESET_FAILED && xcp_link_take_reset_event()==-1);
    setup(); assert(xcp_link_soft_reset()==DRV_OK); transmit(1,1,0); transmit(0,0,0);
    transmit(0,1,1); transmit(1,1,1); completed();
}
/** @brief 主控先推进序号，再对序号失步的模块执行复位。 */
static void desynchronized(void)
{
    uint8_t ack[2], copy[30], payload[4] = {0}; const uint8_t *out;
    uint16_t n, len; unsigned i; xcp_pdu_view_t v;
    setup();
    for (i = 0U; i < 3U; ++i) {
        assert(xcp_link_send(2U, payload, 4U) == DRV_OK);
        assert(xcp_link_next_tx(&out, &n) == DRV_OK);
        assert(xcp_link_tx_done(1U, i) == DRV_OK);
        assert(xcp_build_standard_into(ack, sizeof(ack), XCP_TYPE_GOODCRC, 0U, (uint8_t)i, NULL, 0U, &len) == DRV_OK);
        assert(xcp_link_receive_at(ack, len, i) == DRV_OK);
    }
    assert(xcp_link_soft_reset() == DRV_OK);
    assert(xcp_link_next_tx(&out, &n) == DRV_OK); memcpy(copy, out, n);
    assert(xcp_parse(copy,n,&v)==DRV_OK && v.type==XCP_TYPE_SOFT_RESET && v.message_id==3U);
    assert(xcp_link_tx_done(1U, 4U)==DRV_OK); assert(module_link_receive_at(copy,n,4U)==DRV_OK);
    transmit(0,1,4); transmit(0,1,5); transmit(1,1,5); completed(); ordinary();
}
/** @brief 模块 Accept 确认重试耗尽后接受新的复位。 */
static void module_failure(void)
{
    uint8_t frame[2]; uint16_t n;
    setup(); assert(xcp_link_soft_reset() == DRV_OK);
    transmit(1,1,0); transmit(0,1,0);
    transmit(0,0,1); module_link_poll(11); transmit(0,0,11);
    module_link_poll(21); transmit(0,0,21); module_link_poll(31);
    assert(module_link_get_state() == XCP_LINK_RESET_FAILED);
    assert(module_link_take_reset_event() == -1 && module_link_take_reset_event() == 0);
    assert(module_link_take_reset_started() == 1U);
    assert(xcp_build_standard_into(frame, sizeof(frame), XCP_TYPE_SOFT_RESET, 1U, 4U, NULL, 0U, &n) == DRV_OK);
    assert(module_link_receive_at(frame, n, 32U) == DRV_OK);
    assert(module_link_get_state() == XCP_LINK_RESET_WAIT_ACCEPT_ACK);
}
/** @brief 运行双端模拟。
 * @return 成功返回零
 */
int main(void) { normal(); lost_reset_ack(); lost_accept(0); lost_accept(1); extra(); desynchronized(); module_failure(); puts("reset tests passed"); return 0; }
