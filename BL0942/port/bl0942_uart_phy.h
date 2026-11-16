/** @file bl0942_uart_phy.h
 * @brief BL0942 UART 传输接口。
 */
#ifndef BL0942_UART_PHY_H
#define BL0942_UART_PHY_H
#include <stdint.h>
#include "../../common/drv_errno.h"
/** @brief 执行一次传输。
 * @param tx 发送缓冲，不可为 NULL
 * @param tx_len 发送字节数
 * @param rx 接收缓冲；rx_len 为 0 时可为 NULL
 * @param rx_len 接收字节数
 * @return DRV_OK 完成；DRV_ETIMEOUT 或其他硬件错误
 * @note 发送后接收完整响应，PHY 负责 UART 波特率、收发和有界硬件超时；命令帧相邻字节间隔符合手册。
 */
drv_err_t bl0942_uart_phy_transfer(const uint8_t *tx, uint16_t tx_len, uint8_t *rx, uint16_t rx_len);
#endif /* BL0942_UART_PHY_H */
