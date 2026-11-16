/** @file test_chunk2_fault.c
 * @brief Deterministic loss injection around Request Chunk 2.
 */
#define main extended_baseline_main
#include "test_extended.c"
drv_err_t module_link_send(uint8_t,const uint8_t *,uint8_t);
#undef main
static void scenario(unsigned drops)
{
 uint8_t tx[80],rx[80]={0},f[30],req[30],data[30],type;uint16_t n,rn,dn,i;unsigned step;
 xcp_pdu_view_t v;
 for(i=0;i<80;i++)tx[i]=(uint8_t)i;
 assert(xcp_link_init(1,10,2)==DRV_OK);assert(module_link_init(0,10,2)==DRV_OK);
 assert(module_link_ext_set_rx(rx,sizeof rx)==DRV_OK);assert(xcp_link_ext_send(10,tx,sizeof tx)==DRV_OK);
 assert(pump(1,0));assert(pump(0,0));assert(pump(0,1));assert(pump(1,1));
 assert(pump(1,2));assert(pump(0,2));capture(0,req,&rn,3);assert(xcp_parse(req,rn,&v)==DRV_OK&&v.request_chunk&&v.chunk_number==2);
 assert(xcp_link_receive_at(req,rn,3)==DRV_OK);capture(1,f,&n,3); /* first request GoodCRC lost */
 capture(1,data,&dn,4);assert(xcp_parse(data,dn,&v)==DRV_OK&&v.chunk_number==2);assert(module_link_receive_at(data,dn,4)==DRV_EBUSY);
 for(i=0;i<drops;i++){
   uint32_t now=13U+(uint32_t)i*10U;module_link_poll(now);capture(0,f,&n,now);assert(n==rn&&!memcmp(f,req,n));
   assert(xcp_link_receive_at(f,n,now)==DRV_OK);capture(1,f,&n,now);
   if(i+1U==drops)assert(module_link_receive_at(f,n,now)==DRV_OK);
 }
 xcp_link_poll(3U+(uint32_t)drops*10U+1U);capture(1,f,&n,3U+(uint32_t)drops*10U+1U);assert(n==dn&&!memcmp(f,data,n));
 assert(module_link_receive_at(f,n,3U+(uint32_t)drops*10U+1U)==DRV_OK);
 for(step=35;step<70;step++){int count=pump(0,step);count+=pump(1,step);if(!count)break;}
 assert(xcp_link_ext_event()==1);assert(module_link_ext_event()==2);assert(module_link_ext_take(&type,&n)==DRV_OK&&n==80&&!memcmp(rx,tx,80));
 printf("PASS chunk2 request ACK lost %u time(s)\n",drops);
}
/** @brief Replay Chunk 5 request ID 3, including duplicate and early data. */
static void chunk5_request_duplicate(void)
{
 uint8_t tx[157],rx[157]={0},f[30],req[30],data[30],scratch[30],type;uint16_t n,rn,dn,i;unsigned chunk,step;xcp_pdu_view_t v;
 for(i=0;i<sizeof tx;i++)tx[i]=(uint8_t)i;
 assert(xcp_link_init(1,10,2)==DRV_OK);assert(module_link_init(0,10,2)==DRV_OK);
 /* Advance module TX ID to seven; five request chunks then reach ID three. */
 for(i=0;i<7;i++){assert(module_link_send(2,NULL,0)==DRV_OK);assert(pump(0,i));assert(xcp_link_take(scratch,sizeof scratch,&n)==DRV_OK);assert(pump(1,i));}
 for(i=0;i<6;i++){assert(xcp_link_send(2,NULL,0)==DRV_OK);assert(pump(1,i));assert(module_link_take(scratch,sizeof scratch,&n)==DRV_OK);assert(pump(0,i));}
 assert(module_link_ext_set_rx(rx,sizeof rx)==DRV_OK);assert(xcp_link_ext_send(10,tx,sizeof tx)==DRV_OK);
 assert(pump(1,10));assert(pump(0,10));
 for(chunk=1;chunk<5;chunk++){assert(pump(0,10+chunk));assert(pump(1,10+chunk));assert(pump(1,10+chunk));assert(pump(0,10+chunk));}
 capture(0,req,&rn,20);assert(xcp_parse(req,rn,&v)==DRV_OK&&v.request_chunk&&v.chunk_number==5&&v.message_id==3);
 assert(xcp_link_receive_at(req,rn,20)==DRV_OK);capture(1,f,&n,20); /* lose first ACK */
 capture(1,data,&dn,21);assert(xcp_parse(data,dn,&v)==DRV_OK&&v.chunk_number==5&&v.message_id==3);
 assert(module_link_receive_at(data,dn,21)==DRV_EBUSY);
 module_link_poll(30);capture(0,f,&n,30);assert(n==rn&&!memcmp(f,req,n));assert(xcp_link_receive_at(f,n,30)==DRV_OK);
 capture(1,f,&n,30);assert(module_link_receive_at(f,n,30)==DRV_OK);
 xcp_link_poll(31);capture(1,f,&n,31);assert(n==dn&&!memcmp(f,data,n));assert(module_link_receive_at(f,n,31)==DRV_OK);
 for(step=32;step<50;step++){int count=pump(0,step);count+=pump(1,step);if(!count)break;}
 assert(xcp_link_ext_event()==1&&module_link_ext_event()==2);assert(module_link_ext_take(&type,&n)==DRV_OK&&n==sizeof tx&&!memcmp(rx,tx,n));
 puts("PASS chunk5 duplicate request id=3, early data busy, identical retry accepted");
}
/** @brief PHY keeps ownership until delayed completion is reported. */
static void delayed_completion(void)
{
 uint8_t tx[27]={0},rx[27]={0},copy[30];const uint8_t *p,*q;uint16_t n,m;
 assert(xcp_link_init(1,10,2)==DRV_OK);assert(module_link_init(0,10,2)==DRV_OK);
 assert(module_link_ext_set_rx(rx,sizeof rx)==DRV_OK);assert(xcp_link_ext_send(10,tx,sizeof tx)==DRV_OK);
 assert(xcp_link_next_tx(&p,&n)==DRV_OK);memcpy(copy,p,n);
 assert(xcp_link_next_tx(&q,&m)==DRV_EBUSY);xcp_link_poll(100);
 assert(xcp_link_next_tx(&q,&m)==DRV_EBUSY && memcmp(p,copy,n)==0);
 assert(xcp_link_tx_done(1,100)==DRV_OK);assert(module_link_receive_at(copy,n,100)==DRV_OK);
 assert(pump(0,100));assert(pump(0,101));assert(pump(1,101));assert(pump(1,102));assert(pump(0,102));
 assert(xcp_link_ext_event()==1 && module_link_ext_event()==2 && memcmp(tx,rx,sizeof tx)==0);
 puts("PASS delayed TX completion and busy");
}
/** @brief Exhausted retries must enter recovery rather than send indefinitely. */
static void retries_exhausted(void)
{
 uint8_t tx[27]={0},frame[30];uint16_t n;const uint8_t *p;
 assert(xcp_link_init(1,10,2)==DRV_OK);assert(xcp_link_ext_send(10,tx,sizeof tx)==DRV_OK);
 capture(1,frame,&n,0);xcp_link_poll(10);capture(1,frame,&n,10);
 xcp_link_poll(20);capture(1,frame,&n,20);xcp_link_poll(30);
 assert(xcp_link_get_state()==XCP_LINK_RECOVERY);assert(xcp_link_next_tx(&p,&n)==DRV_ERROR);
 assert(xcp_link_ext_event()==-1);assert(xcp_link_soft_reset()==DRV_OK);puts("PASS retry exhaustion and soft reset");
}
int main(void){scenario(1);scenario(2);chunk5_request_duplicate();delayed_completion();retries_exhausted();return 0;}
