/** @file test_extended_v11.c
 * @brief Assert V1.1 pushes the next chunk only after GoodCRC.
 */
#define main v10_baseline_main
#include "test_extended.c"
#undef main
int main(void)
{
    uint8_t tx[27]={0},rx[27],f[30]; uint16_t n; const uint8_t *p; xcp_pdu_view_t v;
    assert(xcp_link_init(1U,100U,2U)==DRV_OK);
    assert(module_link_init(0U,100U,2U)==DRV_OK);
    assert(module_link_ext_set_rx(rx,sizeof rx)==DRV_OK);
    assert(xcp_link_ext_send(10U,tx,sizeof tx)==DRV_OK);
    assert(pump(1,0)); assert(pump(0,0));
    if (module_link_next_tx(&p,&n)==DRV_OK) {
        assert(xcp_parse(p,n,&v)==DRV_OK);
        fprintf(stderr,"FAIL: receiver emitted type=%u request=%u chunk=%u (V1.0 pull)\n",v.type,v.request_chunk,v.chunk_number);
        return 1;
    }
    if (xcp_link_next_tx(&p,&n)!=DRV_OK) { fprintf(stderr,"FAIL: sender did not queue chunk 1 after GoodCRC\n"); return 1; }
    assert(xcp_parse(p,n,&v)==DRV_OK && v.extended && !v.request_chunk && v.chunk_number==1);
    memcpy(f,p,n); puts("PASS V1.1 sequential push"); return 0;
}
