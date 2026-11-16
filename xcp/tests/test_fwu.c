/** @file test_fwu.c
 * @brief FWU 模块及模拟持久存储测试。
 */
#include "../xcp_fwu.h"
#include "../xcp_fwu_storage.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t flash[512];
static unsigned writes, invalidations, marks, activated, fail_op;
/** @brief 模拟目标支持检查。 */
drv_err_t xcp_fwu_storage_check_target(uint16_t id) { return id == 1U ? DRV_OK : DRV_EINVAL; }
/** @brief 模拟存储准备。 */
drv_err_t xcp_fwu_storage_prepare(uint16_t id,uint32_t size,uint32_t version)
{
    (void)version; if (fail_op==1U) return DRV_ERROR;
    if (id!=1U || size>sizeof(flash)) return DRV_EINVAL;
    memset(flash,0xff,sizeof(flash)); return DRV_OK;
}
/** @brief 模拟持久写入。 */
drv_err_t xcp_fwu_storage_write(uint32_t offset,const uint8_t *data,uint16_t length)
{
    if (fail_op==2U) return DRV_ERROR;
    assert(offset+length<=sizeof(flash)); memcpy(flash+offset,data,length); ++writes; return DRV_OK;
}
/** @brief 模拟存储读取。 */
drv_err_t xcp_fwu_storage_read(uint32_t offset,uint8_t *data,uint16_t length)
{
    if (fail_op==3U) return DRV_ERROR;
    assert(offset+length<=sizeof(flash)); memcpy(data,flash+offset,length); return DRV_OK;
}
/** @brief 模拟镜像检查。 */
drv_err_t xcp_fwu_storage_validate(uint16_t id,uint32_t size,uint32_t version)
{
    (void)id;(void)size;(void)version;return fail_op==4U?DRV_ERROR:DRV_OK;
}
/** @brief 模拟标记镜像已验证。 */
drv_err_t xcp_fwu_storage_mark_verified(void) { if(fail_op==5U)return DRV_ERROR;++marks;return DRV_OK; }
/** @brief 模拟记录激活意图。 */
drv_err_t xcp_fwu_storage_mark_activate(void) { if(fail_op==6U)return DRV_ERROR;++activated;return DRV_OK; }
/** @brief 模拟失效候选镜像。 */
drv_err_t xcp_fwu_storage_invalidate(void) { if(fail_op==7U)return DRV_ERROR;++invalidations;return DRV_OK; }
/** @brief 写入小端 32 位字段。 */
static void put32(uint8_t *p,uint32_t v) { p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24); }
/** @brief 构造 BEGIN 请求。 */
static void begin(uint8_t *b,uint32_t size,uint32_t crc)
{
    memset(b,0,16);b[0]=XCP_FWU_BEGIN;b[2]=1;put32(b+4,size);put32(b+8,crc);
}
/** @brief 调用业务并验证响应。
 * @param req 输入请求
 * @param len 输入长度
 * @param expected 期望状态
 * @param ack 是否确认响应
 */
static void request(uint8_t *req,uint16_t len,uint8_t expected,uint8_t ack)
{
    uint8_t out[12];uint16_t n;
    assert(xcp_fwu_handle(req,len,out,sizeof(out),&n)==DRV_OK);
    assert(out[0]==req[0] && out[1]==expected && n==(req[0]==XCP_FWU_BEGIN?12U:8U));
    assert(xcp_fwu_response_done(ack)==DRV_OK);
}
/** @brief 检验完整 257 字节升级和激活确认。 */
static void full(void)
{
    uint8_t b[264],out[12];uint16_t n,i;
    xcp_fwu_init();begin(b,257U,0x1b27ca87UL);request(b,16,XCP_FWU_OK,1);
    begin(b,257U,0x1b27ca87UL);request(b,16,XCP_FWU_INVALID_STATE,1);
    memset(b,0,sizeof b);b[0]=XCP_FWU_DATA;b[2]=1;for(i=0;i<256;i++)b[8+i]=(uint8_t)i;
    request(b,264,XCP_FWU_OK,1);assert(writes==1);
    request(b,264,XCP_FWU_OFFSET_ERROR,1);assert(writes==1);
    put32(b+4,256);b[8]=0;request(b,9,XCP_FWU_OK,1);assert(writes==2);
    memset(b,0,8);b[0]=XCP_FWU_END;b[2]=1;put32(b+4,0x1b27ca87UL);request(b,8,XCP_FWU_VERIFIED_STATUS,1);
    assert(xcp_fwu_get_state()==XCP_FWU_VERIFIED && marks==1);
    memset(b,0,4);b[0]=XCP_FWU_ACTIVATE;b[2]=1;
    assert(xcp_fwu_handle(b,4,out,sizeof out,&n)==DRV_OK && out[1]==XCP_FWU_OK);
    assert(activated==0 && xcp_fwu_take_activation()==0);
    assert(xcp_fwu_response_done(1)==DRV_OK && activated==1);
    assert(xcp_fwu_response_done(1)==DRV_EINVAL && activated==1);
    assert(xcp_fwu_interrupt()==DRV_OK); /* 已确认激活不能被随后复位吞掉 */
    assert(xcp_fwu_take_activation()==1 && xcp_fwu_take_activation()==0);
}
/** @brief 测试失败、非法字段、取消和断链。 */
static void failures(void)
{
    uint8_t b[264]; unsigned old;
    xcp_fwu_init();begin(b,257U,0U);b[2]=2;request(b,16,XCP_FWU_IMAGE_INVALID,1);
    begin(b,257U,0U);b[1]=1;request(b,16,XCP_FWU_INVALID_PARAM,1);
    b[1]=0;put32(b+4,0);request(b,16,XCP_FWU_INVALID_PARAM,1);
    begin(b,257U,0U);request(b,16,XCP_FWU_OK,1);
    memset(b,0,sizeof b);b[0]=XCP_FWU_DATA;b[2]=2;request(b,9,XCP_FWU_INVALID_PARAM,1);
    b[2]=1;request(b,9,XCP_FWU_INVALID_PARAM,1); /* 非末包不足 256 */
    fail_op=2;request(b,264,XCP_FWU_WRITE_ERROR,1);fail_op=0;
    assert(xcp_fwu_get_state()==XCP_FWU_ERROR);assert(xcp_fwu_interrupt()==DRV_OK);
    begin(b,9U,0U);request(b,16,XCP_FWU_OK,1);
    memset(b,0,sizeof b);b[0]=XCP_FWU_DATA;b[2]=1;request(b,17,XCP_FWU_OK,1);
    memset(b,0,8);b[0]=XCP_FWU_END;b[2]=1;request(b,8,XCP_FWU_CRC_ERROR,1);
    assert(xcp_fwu_interrupt()==DRV_OK);
    begin(b,9U,0U);request(b,16,XCP_FWU_OK,1);old=invalidations;
    memset(b,0,4);b[0]=XCP_FWU_ABORT;b[2]=1;request(b,4,XCP_FWU_OK,1);assert(invalidations==old+1U && xcp_fwu_get_state()==XCP_FWU_IDLE);
    memset(b,0,4);b[0]=XCP_FWU_ACTIVATE;b[2]=1;request(b,4,XCP_FWU_INVALID_STATE,1);
    begin(b,9U,0U);request(b,16,XCP_FWU_OK,0);assert(xcp_fwu_get_state()==XCP_FWU_IDLE);
    begin(b,9U,0U);request(b,16,XCP_FWU_OK,1);assert(xcp_fwu_interrupt()==DRV_OK);
    begin(b,9U,0U);request(b,16,XCP_FWU_OK,1);assert(xcp_fwu_interrupt()==DRV_OK);
}
/** @brief 检查响应丢失和各存储错误分支。 */
static void response_and_storage_failures(void)
{
    uint8_t b[264],out[12]; uint16_t n;
    xcp_fwu_init();fail_op=1;begin(b,9,0);request(b,16,XCP_FWU_WRITE_ERROR,1);fail_op=0;assert(xcp_fwu_interrupt()==DRV_OK);
    fail_op=7;begin(b,9,0);request(b,16,XCP_FWU_WRITE_ERROR,1);fail_op=0;assert(xcp_fwu_interrupt()==DRV_OK);
    begin(b,9,0);request(b,16,XCP_FWU_OK,1);
    memset(b,0,sizeof b);b[0]=XCP_FWU_DATA;b[2]=1;request(b,17,XCP_FWU_OK,0);assert(xcp_fwu_get_state()==XCP_FWU_IDLE);
    begin(b,9,0);request(b,16,XCP_FWU_OK,1);
    memset(b,0,sizeof b);b[0]=XCP_FWU_DATA;b[2]=1;request(b,17,XCP_FWU_OK,1);
    memset(b,0,8);b[0]=XCP_FWU_END;b[2]=1;fail_op=3;request(b,8,XCP_FWU_WRITE_ERROR,0);fail_op=0;
    assert(xcp_fwu_interrupt()==DRV_OK);
    begin(b,257,0x1b27ca87UL);request(b,16,XCP_FWU_OK,1);
    memset(b,0,sizeof b);b[0]=XCP_FWU_DATA;b[2]=1;
    {unsigned i;for(i=0;i<256;i++)b[8+i]=(uint8_t)i;}
    request(b,264,XCP_FWU_OK,1);put32(b+4,256);b[8]=0;request(b,9,XCP_FWU_OK,1);
    memset(b,0,8);b[0]=XCP_FWU_END;b[2]=1;put32(b+4,0x1b27ca87UL);request(b,8,XCP_FWU_VERIFIED_STATUS,1);
    memset(b,0,4);b[0]=XCP_FWU_ACTIVATE;b[2]=1;
    assert(xcp_fwu_handle(b,4,out,sizeof out,&n)==DRV_OK && out[1]==XCP_FWU_OK);
    assert(xcp_fwu_response_done(0)==DRV_OK && xcp_fwu_take_activation()==0 && xcp_fwu_get_state()==XCP_FWU_IDLE);
}
/** @brief 准备 9 字节标准 CRC 镜像并进入验证阶段。
 * @param failure 指定验证或标记失败分支，0 表示成功
 */
static void verify_fixture(unsigned failure)
{
    uint8_t b[264];
    xcp_fwu_init();begin(b,9U,0xcbf43926UL);request(b,16,XCP_FWU_OK,1);
    memset(b,0,sizeof b);b[0]=XCP_FWU_DATA;b[2]=1;memcpy(b+8,"123456789",9);request(b,17,XCP_FWU_OK,1);
    memset(b,0,8);b[0]=XCP_FWU_END;b[2]=1;put32(b+4,0xcbf43926UL);fail_op=failure;
    request(b,8,failure==4U?XCP_FWU_IMAGE_INVALID:(failure==5U?XCP_FWU_WRITE_ERROR:XCP_FWU_VERIFIED_STATUS),1);
    fail_op=0;
}
/** @brief 验证存储检查、候选标记、激活标记和已验证状态取消。 */
static void validation_failures(void)
{
    uint8_t b[4]={XCP_FWU_ACTIVATE,0,1,0};
    verify_fixture(4);assert(xcp_fwu_interrupt()==DRV_OK);
    verify_fixture(5);assert(xcp_fwu_interrupt()==DRV_OK);
    verify_fixture(0);fail_op=6; { uint8_t out[12]; uint16_t n; assert(xcp_fwu_handle(b,4,out,sizeof out,&n)==DRV_OK && out[1]==XCP_FWU_OK); assert(xcp_fwu_response_done(1)==DRV_ERROR); assert(xcp_fwu_take_activation()==0U); } fail_op=0;assert(xcp_fwu_interrupt()==DRV_OK);
    verify_fixture(0);b[0]=XCP_FWU_ABORT;request(b,4,XCP_FWU_OK,1);assert(xcp_fwu_get_state()==XCP_FWU_IDLE);
}
/** @brief 检查 1、256 和超过存储容量的镜像边界。 */
static void size_boundaries(void)
{
    uint8_t b[264];
    xcp_fwu_init();begin(b,1U,0U);request(b,16,XCP_FWU_OK,1);
    memset(b,0,sizeof b);b[0]=XCP_FWU_DATA;b[2]=1;request(b,9,XCP_FWU_OK,1);
    assert(xcp_fwu_interrupt()==DRV_OK);
    begin(b,256U,0U);request(b,16,XCP_FWU_OK,1);
    memset(b,0,sizeof b);b[0]=XCP_FWU_DATA;b[2]=1;request(b,264,XCP_FWU_OK,1);
    assert(xcp_fwu_interrupt()==DRV_OK);
    begin(b,0xffffffffUL,0U);request(b,16,XCP_FWU_INVALID_PARAM,1);
    assert(xcp_fwu_interrupt()==DRV_OK);
}
/** @brief 执行 FWU 测试。
 * @return 成功返回 0
 */
int main(void) { full();failures();response_and_storage_failures();validation_failures();size_boundaries();puts("FWU tests passed");return 0; }
