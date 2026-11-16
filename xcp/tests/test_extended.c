/** @file test_extended.c
 * @brief 扩展消息双端模拟测试。
 */
#include "../xcp_link.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
drv_err_t module_link_init(uint8_t, uint32_t, uint8_t);
drv_err_t module_link_next_tx(const uint8_t **, uint16_t *);
drv_err_t module_link_tx_done(uint8_t, uint32_t);
drv_err_t module_link_receive_at(const uint8_t *, uint16_t, uint32_t);
drv_err_t module_link_ext_set_rx(uint8_t *, uint16_t);
drv_err_t module_link_ext_send(uint8_t, const uint8_t *, uint16_t);
drv_err_t module_link_ext_take(uint8_t *, uint16_t *);
int8_t module_link_ext_event(void);
void module_link_poll(uint32_t);
drv_err_t module_link_ext_timeouts(uint32_t, uint32_t);
drv_err_t module_link_take(uint8_t *, uint16_t, uint16_t *);
xcp_link_state_t module_link_get_state(void);
drv_err_t module_link_soft_reset(void);
drv_err_t xcp_link_ext_timeouts(uint32_t, uint32_t);
/** @brief 转发一帧。
 * @param side 1 主控发送，0 模块发送
 * @param now 当前毫秒
 * @return 1 已发送，0 无可发帧
 */
static int pump(int side, uint32_t now)
{
    const uint8_t *ptr; uint8_t copy[XCP_MAX_PDU]; uint16_t len; drv_err_t r;
    r = side ? xcp_link_next_tx(&ptr, &len) : module_link_next_tx(&ptr, &len);
    if (r == DRV_EBUSY) return 0;
    assert(r == DRV_OK); memcpy(copy,ptr,len);
    r = side ? xcp_link_tx_done(1U,now) : module_link_tx_done(1U,now); assert(r == DRV_OK);
    r = side ? module_link_receive_at(copy,len,now) : xcp_link_receive_at(copy,len,now); assert(r == DRV_OK);
    return 1;
}
/** @brief 验证不同长度的完整传输。
 * @param size 消息字节数
 */
static void test_size(uint16_t size)
{
    uint8_t tx[416], rx[416], type; uint16_t len, i; unsigned step;
    for (i=0;i<size;++i) tx[i]=(uint8_t)i;
    memset(rx,0,sizeof(rx)); assert(xcp_link_init(1U,100U,2U)==DRV_OK); assert(module_link_init(0U,100U,2U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof(rx))==DRV_OK);
    assert(xcp_link_ext_send(10U,tx,size)==DRV_OK);
    for (step=0;step<300U;++step) { int count=pump(1,step); count += pump(0,step); if (!count) break; }
    assert(step<300U); assert(xcp_link_ext_event()==1); assert(module_link_ext_event()==2);
    assert(module_link_ext_take(&type,&len)==DRV_OK && type==10U && len==size);
    assert(memcmp(tx,rx,size)==0);
    assert(xcp_link_send(2U, NULL, 0U)==DRV_OK); assert(pump(1,400U));
    assert(module_link_take(rx,sizeof(rx),&len)==DRV_OK); assert(pump(0,400U));
}
/** @brief 取帧并通知发送完成，供丢包测试使用。
 * @param side 主控为 1
 * @param frame 输出帧
 * @param len 输出帧长
 * @param now 当前毫秒数
 */
static void capture(int side, uint8_t *frame, uint16_t *len, uint32_t now)
{
    const uint8_t *ptr; drv_err_t r = side ? xcp_link_next_tx(&ptr,len) : module_link_next_tx(&ptr,len);
    assert(r==DRV_OK); memcpy(frame,ptr,*len);
    r = side ? xcp_link_tx_done(1U,now) : module_link_tx_done(1U,now); assert(r==DRV_OK);
}
/** @brief 模拟分块 GoodCRC 丢失及重复块。 */
static void lost_chunk_ack(void)
{
    uint8_t tx[27]={0}, rx[27]={0}, frame[30], saved[30]; uint16_t len, saved_len; unsigned step;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK); assert(module_link_init(0U,10U,2U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,27U)==DRV_OK); assert(xcp_link_ext_send(10U,tx,27U)==DRV_OK);
    capture(1,saved,&saved_len,0); assert(module_link_receive_at(saved,saved_len,0)==DRV_OK);
    capture(0,frame,&len,0); /* 丢弃 chunk0 的 GoodCRC。 */
    xcp_link_poll(10U); capture(1,frame,&len,10);
    assert(len==saved_len && memcmp(frame,saved,len)==0); assert(module_link_receive_at(frame,len,10)==DRV_OK);
    capture(0,frame,&len,10); assert(xcp_link_receive_at(frame,len,10)==DRV_OK);
    for (step=12;step<40;++step) { int count=pump(1,step); count += pump(0,step); if (!count) break; }
    assert(xcp_link_ext_event()==1 && module_link_ext_event()==2);
    assert(memcmp(tx,rx,27U)==0);
}
/** @brief 接收方等待下一顺序块超时进入恢复。 */
static void request_timeout(void)
{
    uint8_t tx[27]={0}, rx[27], f[30]; uint16_t n;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK); assert(module_link_init(0U,10U,2U)==DRV_OK);
    assert(xcp_link_ext_timeouts(20U,20U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof(rx))==DRV_OK); assert(xcp_link_ext_send(10U,tx,27U)==DRV_OK);
    capture(1,f,&n,0); assert(module_link_receive_at(f,n,0)==DRV_OK);
    capture(0,f,&n,0); assert(xcp_link_receive_at(f,n,0)==DRV_OK);
    module_link_poll(20U); assert(module_link_get_state()==XCP_LINK_RECOVERY); assert(module_link_ext_event()==-1);
}
/** @brief 同时发送首块时主控优先。 */
static void collision(void)
{
    uint8_t a[27]={1}, b[27]={2}, arx[27], brx[27], c[30], m[30]; uint16_t cn,mn; unsigned step;
    assert(xcp_link_init(1U,100U,2U)==DRV_OK); assert(module_link_init(0U,100U,2U)==DRV_OK);
    assert(xcp_link_ext_set_rx(arx,sizeof(arx))==DRV_OK); assert(module_link_ext_set_rx(brx,sizeof(brx))==DRV_OK);
    assert(xcp_link_ext_send(10U,a,sizeof(a))==DRV_OK); assert(module_link_ext_send(11U,b,sizeof(b))==DRV_OK);
    capture(1,c,&cn,0); capture(0,m,&mn,0);
    assert(xcp_link_receive_at(m,mn,0)==DRV_EBUSY); assert(module_link_receive_at(c,cn,0)==DRV_OK);
    assert(module_link_ext_event()==-1);
    for (step=1;step<100;++step) { int count=pump(0,step); count += pump(1,step); if (!count) break; }
    assert(xcp_link_ext_event()==1 && module_link_ext_event()==2); assert(memcmp(a,brx,sizeof(a))==0);
}
/** @brief 中间数据块 GoodCRC 丢失时重传相同数据块。 */
static void lost_request_ack(void)
{
    uint8_t tx[53]={3},rx[53]={0},f[30],saved[30]; uint16_t n,sn; unsigned step;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK); assert(module_link_init(0U,10U,2U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof(rx))==DRV_OK); assert(xcp_link_ext_send(10U,tx,sizeof(tx))==DRV_OK);
    assert(pump(1,0)); assert(pump(0,0));
    capture(1,saved,&sn,1); assert(module_link_receive_at(saved,sn,1)==DRV_OK);
    capture(0,f,&n,1); /* Drop middle-chunk GoodCRC. */
    xcp_link_poll(11);capture(1,f,&n,11);assert(n==sn && !memcmp(f,saved,n));
    assert(module_link_receive_at(f,n,11)==DRV_OK);capture(0,f,&n,11);assert(xcp_link_receive_at(f,n,11)==DRV_OK);
    for(step=12;step<40;++step){int count=pump(1,step);count+=pump(0,step);if(!count)break;}
    assert(xcp_link_ext_event()==1 && module_link_ext_event()==2 && memcmp(tx,rx,sizeof tx)==0);
}
/** @brief 接收缓冲区不足时不应确认；软复位中断扩展发送。 */
static void capacity_and_reset(void)
{
    uint8_t tx[27]={0},rx[2],f[30]; uint16_t n; const uint8_t *ptr;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK); assert(module_link_init(0U,10U,2U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof(rx))==DRV_OK); assert(xcp_link_ext_send(10U,tx,sizeof(tx))==DRV_OK);
    capture(1,f,&n,0); assert(module_link_receive_at(f,n,0)==DRV_EBUSY);
    assert(module_link_next_tx(&ptr,&n)==DRV_EBUSY);
    assert(xcp_link_soft_reset()==DRV_OK); assert(xcp_link_ext_event()==-1);
    capture(1,f,&n,1); assert(module_link_receive_at(f,n,1)==DRV_OK);
}
/** @brief 下一数据块未到达时接收方超时进入恢复。 */
static void response_timeout(void)
{
    uint8_t tx[27]={0},rx[27],f[30]; uint16_t n;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK); assert(module_link_init(0U,10U,2U)==DRV_OK);
    assert(module_link_ext_timeouts(20U,20U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof(rx))==DRV_OK); assert(xcp_link_ext_send(10U,tx,sizeof(tx))==DRV_OK);
    assert(pump(1,0)); assert(pump(0,0));
    capture(1,f,&n,2); /* 丢弃下一数据块。 */
    module_link_poll(21U); assert(module_link_get_state()==XCP_LINK_RECOVERY); assert(module_link_ext_event()==-1);
}
/** @brief 同一事务的长度不一致及块号跳跃均触发恢复。
 * @param bad_number 为 1 时测试跳号，否则测试总长度不一致
 */
static void mismatched_chunk(int bad_number)
{
    uint8_t tx[80]={0},rx[80],f[30]; uint16_t n;
    assert(xcp_link_init(1U,100U,2U)==DRV_OK); assert(module_link_init(0U,100U,2U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof(rx))==DRV_OK); assert(xcp_link_ext_send(10U,tx,80U)==DRV_OK);
    assert(pump(1,0)); assert(pump(0,0));
    if (bad_number) assert(xcp_build_chunk(f,10U,1U,1U,80U,2U,0U,tx,26U,&n)==DRV_OK);
    else assert(xcp_build_chunk(f,10U,1U,1U,79U,1U,0U,tx,26U,&n)==DRV_OK);
    assert(module_link_receive_at(f,n,2U)==DRV_ERROR);
    assert(module_link_get_state()==XCP_LINK_RECOVERY && module_link_ext_event()==-1);
}
/** @brief Soft Reset 中止接收方尚未完成的消息。 */
static void reset_interrupts_receiver(void)
{
    uint8_t tx[27]={0},rx[27],f[30],type; uint16_t n;
    assert(xcp_link_init(1U,100U,2U)==DRV_OK); assert(module_link_init(0U,100U,2U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof(rx))==DRV_OK); assert(xcp_link_ext_send(10U,tx,sizeof(tx))==DRV_OK);
    assert(pump(1,0)); assert(pump(0,0));
    assert(xcp_link_soft_reset()==DRV_OK); assert(xcp_link_ext_event()==-1);
    capture(1,f,&n,2); assert(module_link_receive_at(f,n,2)==DRV_OK);
    assert(module_link_ext_event()==-1 && module_link_ext_take(&type,&n)==DRV_EBUSY);
}
/** @brief 事务已建立后，不允许后来的首块抢占。 */
static void ownership(void)
{
    uint8_t tx[27]={0},rx[27],foreign[30]; uint16_t n; unsigned step;
    assert(xcp_link_init(1U,100U,2U)==DRV_OK); assert(module_link_init(0U,100U,2U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof(rx))==DRV_OK); assert(xcp_link_ext_send(10U,tx,sizeof(tx))==DRV_OK);
    assert(pump(1,0)); assert(pump(0,0));
    assert(xcp_build_chunk(foreign,11U,0U,0U,27U,0U,0U,tx,26U,&n)==DRV_OK);
    assert(xcp_link_receive_at(foreign,n,1U)==DRV_EBUSY); assert(xcp_link_get_state()==XCP_LINK_READY);
    for(step=2;step<100;++step){int count=pump(0,step); count += pump(1,step);if(!count)break;}
    assert(xcp_link_ext_event()==1 && module_link_ext_event()==2);
}
/** @brief 最后块 GoodCRC 丢失时只交付一次。 */
static void lost_last_chunk_ack(void)
{
    uint8_t tx[27]={7},rx[27]={0},f[30],saved[30],type;uint16_t n,saved_n;
    assert(xcp_link_init(1U,10U,2U)==DRV_OK);assert(module_link_init(0U,10U,2U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof rx)==DRV_OK);assert(xcp_link_ext_send(10U,tx,sizeof tx)==DRV_OK);
    assert(pump(1,0));assert(pump(0,0));
    capture(1,saved,&saved_n,2);assert(module_link_receive_at(saved,saved_n,2)==DRV_OK);
    capture(0,f,&n,2); /* 丢弃最后一块 GoodCRC。 */
    assert(module_link_ext_event()==2);assert(module_link_ext_take(&type,&n)==DRV_OK);
    xcp_link_poll(12U);capture(1,f,&n,12U);assert(n==saved_n&&memcmp(f,saved,n)==0);
    assert(module_link_receive_at(f,n,12U)==DRV_OK);assert(module_link_ext_event()==0);
    capture(0,f,&n,12U);assert(xcp_link_receive_at(f,n,12U)==DRV_OK);
    assert(xcp_link_ext_event()==1&&memcmp(tx,rx,sizeof tx)==0);
}
/** @brief 同一时刻先交付复位，再执行扩展块超时检查。 */
static void reset_at_chunk_deadline(void)
{
    uint8_t tx[27]={0},rx[27],frame[30];uint16_t n;
    assert(xcp_link_init(1U,100U,2U)==DRV_OK);assert(module_link_init(0U,100U,2U)==DRV_OK);
    assert(module_link_ext_timeouts(20U,20U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof rx)==DRV_OK);assert(xcp_link_ext_send(10U,tx,sizeof tx)==DRV_OK);
    assert(pump(1,0));assert(pump(0,0));
    assert(xcp_link_soft_reset()==DRV_OK);capture(1,frame,&n,21U);
    assert(module_link_receive_at(frame,n,21U)==DRV_OK);module_link_poll(21U);
    assert(module_link_get_state()==XCP_LINK_RESET_WAIT_ACCEPT_ACK && module_link_ext_event()==-1);
}
/** @brief 执行扩展测试。
 * @return 0 成功
 */
int main(void) { test_size(1);test_size(26);test_size(27);test_size(260);test_size(416);lost_chunk_ack();request_timeout();collision();lost_request_ack();capacity_and_reset();response_timeout();mismatched_chunk(0);mismatched_chunk(1);reset_interrupts_receiver();ownership();lost_last_chunk_ack();reset_at_chunk_deadline();puts("extended tests passed");return 0; }
