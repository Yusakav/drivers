/**
 * @file    clp_secret.h
 * @brief   CLP 认证密钥（测试用）
 *
 * @warning 本文件含敏感凭据，禁止提交到公开仓库！
 *          生产环境请替换为真实随机 32 字节密钥，并加入 .gitignore。
 *
 * 提供：const uint8_t CLP_SECRET_KEY[32]
 * 供 clp_hal.c 的 clp_hal_auth_key() 返回，用于 HMAC-SHA256 认证。
 */
#ifndef CLP_SECRET_H
#define CLP_SECRET_H

#include <stdint.h>

/* 测试密钥：与 test_host.c 中的 KEY 一致，便于主机侧自测。
 * 生产环境务必替换为真实随机值（如 openssl rand -hex 32 生成后填入）。 */
static const uint8_t CLP_SECRET_KEY[32] = {
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37,
    0x38, 0x39, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37,
    0x38, 0x39, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66
};

#endif /* CLP_SECRET_H */