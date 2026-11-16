/** @file test_xcp.c
 * @brief XCP PDU 与普通消息可靠传输主机测试。
 */
#include "../xcp.h"
#include "../xcp_link.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
/** @brief 检查编解码与各种块边界。 */
static void test_codec(void)
{
    uint8_t b[30], data[26], chunk; uint16_t n, size, expected; xcp_pdu_view_t v;
    const uint16_t sizes[] = {1U, 26U, 27U, 416U}; unsigned i;
    memset(data, 0xa5, sizeof(data));
    assert(xcp_build_standard_into(b, 1U, 2U, 1U, 0U, NULL, 0U, &n) == DRV_EINVAL);
    assert(xcp_build_standard_into(b, 2U, 2U, 1U, 0U, NULL, 0U, &n) == DRV_OK);
    assert(xcp_parse(b, n, &v) == DRV_OK && v.ndo == 0U && v.direction == 1U);
    for (i = 0; i < sizeof(sizes)/sizeof(sizes[0]); ++i) {
        size = sizes[i];
        for (chunk = 0; chunk < (size + 25U)/26U; ++chunk) {
            expected = (uint16_t)(size - chunk * 26U); if (expected > 26U) expected = 26U;
            assert(xcp_build_chunk_into(b, sizeof(b), 10U, 1U, 7U, size, chunk, 0U, data, (uint8_t)expected, &n) == DRV_OK);
            assert(xcp_parse(b, n, &v) == DRV_OK && v.data_length == expected && v.chunk_number == chunk);
            if ((2U + expected) % 4U != 0U) { b[n-1U] = 1U; assert(xcp_parse(b, n, &v) == DRV_EINVAL); }
        }
    }
    assert(xcp_build_chunk(b, 10U, 1U, 0U, 27U, 1U, 1U, NULL, 0U, &n) == DRV_OK);
    assert(xcp_parse(b, n, &v) == DRV_OK && v.request_chunk && v.data_size == 27U);
    b[n-1U] = 1U; assert(xcp_parse(b, n, &v) == DRV_EINVAL);
    assert(xcp_build_chunk(b, 10U, 1U, 0U, 417U, 0U, 0U, data, 26U, &n) == DRV_EINVAL);
    assert(xcp_build_chunk(b, 10U, 1U, 0U, 26U, 1U, 0U, data, 1U, &n) == DRV_EINVAL);
    assert(xcp_build_chunk(b, 10U, 1U, 0U, 1U, 0U, 0U, data, 1U, &n) == DRV_OK);
    b[1] = (uint8_t)((b[1] & 0x8fU) | 0x20U); assert(xcp_parse(b, n, &v) == DRV_EINVAL);
}
/** @brief 构造对端控制帧。
 * @param b 输出两字节帧
 * @param type 消息类型
 * @param id 对端消息编号
 */
static void control(uint8_t *b, uint8_t type, uint8_t id)
{
    uint16_t n; assert(xcp_build_standard_into(b, 2U, type, 0U, id, NULL, 0U, &n) == DRV_OK);
}
/** @brief 验证重传、迟到确认、重复接收和序号回绕。 */
static void test_link(void)
{
    const uint8_t *out; uint8_t ack[2], in[30], copy[30], payload[4] = {1,2,3,4};
    uint16_t n, len; unsigned i;
    assert(xcp_link_init(1U, 10U, 2U) == DRV_OK);
    for (i = 0U; i < 9U; ++i) {
        assert(xcp_link_send(2U, payload, 4U) == DRV_OK);
        assert(xcp_link_next_tx(&out, &n) == DRV_OK); memcpy(copy, out, n);
        assert(xcp_link_tx_done(1U, 0U) == DRV_OK);
        control(ack, XCP_TYPE_GOODCRC, (uint8_t)((i+1U)&7U));
        assert(xcp_link_receive(ack, 2U) == DRV_OK);
        assert(xcp_link_send(2U, payload, 4U) == DRV_EBUSY);
        xcp_link_poll(10U);
        if (i == 0U) {
            assert(xcp_link_next_tx(&out, &len) == DRV_OK && len == n && !memcmp(out, copy, n));
            assert(xcp_link_tx_done(1U, 10U) == DRV_OK);
        }
        control(ack, XCP_TYPE_GOODCRC, (uint8_t)(i&7U));
        assert(xcp_link_receive(ack, 2U) == DRV_OK);
    }
    assert(xcp_build_standard(in, 2U, 0U, 0U, payload, 4U, &len) == DRV_OK);
    assert(xcp_link_receive(in, len) == DRV_OK); assert(xcp_link_next_tx(&out, &n) == DRV_OK);
    assert(xcp_link_tx_done(1U, 0U) == DRV_OK); assert(xcp_link_take(copy, sizeof(copy), &n) == DRV_OK);
    assert(xcp_link_receive(in, len) == DRV_OK); assert(xcp_link_take(copy, sizeof(copy), &n) == DRV_EBUSY);
    assert(xcp_link_next_tx(&out, &n) == DRV_OK); assert(xcp_link_tx_done(1U, 0U) == DRV_OK);
    assert(xcp_link_send(2U, payload, 4U) == DRV_OK); assert(xcp_link_next_tx(&out, &n) == DRV_OK); assert(xcp_link_tx_done(1U, 0U) == DRV_OK);
    for (i = 1U; i <= 2U; ++i) { xcp_link_poll(i*10U); assert(xcp_link_next_tx(&out, &n) == DRV_OK); assert(xcp_link_tx_done(1U, i*10U) == DRV_OK); }
    xcp_link_poll(30U); assert(xcp_link_get_state() == XCP_LINK_RECOVERY);
}
/** @brief 运行测试。
 * @return 0 表示成功
 */
int main(void) { test_codec(); test_link(); puts("XCP tests passed"); return 0; }
