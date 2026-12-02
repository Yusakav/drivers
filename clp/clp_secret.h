/**
 * @file    clp_secret.h
 * @brief   CLP 认证密钥
 *
 */
#ifndef CLP_SECRET_H
#define CLP_SECRET_H
#include <stdint.h>

#ifdef CLP_PRODUCTION
#error "量产构建不能使用测试密钥：请替换 clp_secret.h 中的 CLP_SECRET_KEY"
#endif

static const uint8_t CLP_SECRET_KEY[32] = "CLP_SECRET_KEY_1234567890ABCDEF!";   /* 32 字节，无结尾 NUL */

#endif
