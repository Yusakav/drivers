/**
* @file test_util.c
* @brief 宿主机单元测试框架的计数与汇总实现
*
* 所属模块：Modbus RTU 从站驱动单元测试
* 对应头文件：test_util.h
*
* 本文件实现：
*   - 全局通过/失败计数定义
*   - test_util_summary() 汇总输出与退出码约定
*/
#include "test_util.h"

unsigned int g_test_passed = 0U;
unsigned int g_test_failed = 0U;

/**
 * @brief  打印测试汇总
 * @return 失败断言数（0 = 全绿）
 */
int test_util_summary(void)
{
    printf("== passed=%u failed=%u ==\n", g_test_passed, g_test_failed);
    return (int)g_test_failed;
}
