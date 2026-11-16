/**
* @file test_util.h
* @brief 宿主机单元测试的极简断言与计数框架（无第三方依赖）
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应实现：无（仅头文件宏）
*
* 内容/覆盖范围：
*   - TEST_GROUP：打印分组标题
*   - TEST_EQ / TEST_TRUE / TEST_FALSE：断言并累加通过/失败计数
*   - test_util_summary()：打印汇总并返回失败数（作为进程退出码）
*
* 使用约定：
*   1. 不使用 assert()：失败不终止，便于一次跑完得到完整失败清单
*   2. 所有断言宏都要求被测值可安全提升为 unsigned long 便于打印
*   3. 退出码 = 失败数（0 = 全绿），便于 ctest 判定
*/
#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include <stdint.h>
#include <stdio.h>

/** @brief 测试全局计数（跨 .c 文件共享） */
extern unsigned int g_test_passed; /**< 通过的断言数 */
extern unsigned int g_test_failed; /**< 失败的断言数 */

/** @brief 打印测试分组标题 */
#define TEST_GROUP(name) printf("-- %s --\n", (name))

/**
 * @brief 断言两个值相等
 * @param what  用例描述
 * @param actual  实测值
 * @param expected  期望值
 */
#define TEST_EQ(what, actual, expected)                                                                                \
    do                                                                                                                 \
    {                                                                                                                  \
        unsigned long test_a = (unsigned long)(actual);                                                                \
        unsigned long test_e = (unsigned long)(expected);                                                              \
        if (test_a == test_e)                                                                                          \
        {                                                                                                              \
            ++g_test_passed;                                                                                           \
        }                                                                                                              \
        else                                                                                                           \
        {                                                                                                              \
            ++g_test_failed;                                                                                           \
            printf("  FAIL %s: actual=%lu expected=%lu (%s:%d)\n", (what), test_a, test_e, __FILE__, __LINE__);        \
        }                                                                                                              \
    } while (0)

/**
 * @brief 断言条件为真
 * @param what  用例描述
 * @param cond  条件表达式（0 = 失败）
 */
#define TEST_TRUE(what, cond) TEST_EQ(what, ((cond) != 0) ? 1UL : 0UL, 1UL)

/**
 * @brief 断言条件为假
 * @param what  用例描述
 * @param cond  条件表达式（非 0 = 失败）
 */
#define TEST_FALSE(what, cond) TEST_EQ(what, ((cond) != 0) ? 1UL : 0UL, 0UL)

/** @brief 打印十六进制字节序列（调试失败用例用） */
#define TEST_DUMP_HEX(label, data, length)                                                                             \
    do                                                                                                                 \
    {                                                                                                                  \
        unsigned long test_i;                                                                                          \
        printf("    %s:", (label));                                                                                    \
        for (test_i = 0UL; test_i < (unsigned long)(length); ++test_i)                                                 \
        {                                                                                                              \
            printf(" %02X", (unsigned)(data)[test_i]);                                                                 \
        }                                                                                                              \
        printf("\n");                                                                                                  \
    } while (0)

/**
 * @brief  打印测试汇总
 * @return 失败断言数（直接作为进程退出码）
 */
int test_util_summary(void);

#endif /* TEST_UTIL_H */
