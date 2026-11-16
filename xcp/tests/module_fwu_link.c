/** @file module_fwu_link.c
 * @brief 测试中将 FWU 桥接至模块端链路。
 */
#define xcp_link_init module_link_init
#define xcp_link_send module_link_send
#define xcp_link_next_tx module_link_next_tx
#define xcp_link_tx_done module_link_tx_done
#define xcp_link_receive module_link_receive
#define xcp_link_receive_at module_link_receive_at
#define xcp_link_take module_link_take
#define xcp_link_poll module_link_poll
#define xcp_link_disconnect module_link_disconnect
#define xcp_link_get_state module_link_get_state
#define xcp_link_soft_reset module_link_soft_reset
#define xcp_link_take_reset_event module_link_take_reset_event
#define xcp_link_ext_timeouts module_link_ext_timeouts
#define xcp_link_ext_set_rx module_link_ext_set_rx
#define xcp_link_ext_send module_link_ext_send
#define xcp_link_ext_take module_link_ext_take
#define xcp_link_ext_event module_link_ext_event
#define xcp_link_take_reset_started module_link_take_reset_started
#define xcp_fwu_link_init module_fwu_link_init
#define xcp_fwu_link_proc module_fwu_link_proc
#include "../xcp_fwu_link.c"
