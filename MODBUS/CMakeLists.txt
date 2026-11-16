cmake_minimum_required(VERSION 3.16)
project(modbus_rtu_host_tests C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow)
endif()

enable_testing()

# 宿主机测试统一以 MODBUS_RTU_CONFIG_NO_WEAK 编译被测源码：MinGW-w64 的 GNU ld
# 无法跨目标文件解析弱定义，故由 tests/test_port_double.c 提供全部强符号。
add_executable(test_modbus_rtu
    modbus_rtu.c
    modbus_rtu_crc.c
    tests/test_all.c
    tests/test_util.c
    tests/test_harness.c
    tests/test_port_double.c
    tests/test_bitfield.c
    tests/test_crc.c
    tests/test_frame.c
    tests/test_nonblock.c
    tests/test_fc_bits.c
    tests/test_fc_regs.c)

target_compile_definitions(test_modbus_rtu PRIVATE MODBUS_RTU_CONFIG_NO_WEAK)
target_include_directories(test_modbus_rtu PRIVATE . tests)

add_test(NAME modbus_rtu COMMAND test_modbus_rtu)

# 裁剪配置下的编译自检（只编译不运行）：关闭查表、诊断、掩码写并打开自定义功能码，
# 确认所有条件编译分支都能通过 -Werror 编译。
add_library(modbus_rtu_lean_compile OBJECT
    modbus_rtu.c
    modbus_rtu_crc.c)
target_compile_definitions(modbus_rtu_lean_compile PRIVATE
    MODBUS_RTU_CONFIG_NO_WEAK
    MODBUS_RTU_CONFIG_CRC_USE_TABLE=0
    MODBUS_RTU_CFG_DIAG_ENABLE=0
    MODBUS_RTU_CFG_MASK_WRITE_ENABLE=0
    MODBUS_RTU_CFG_CUSTOM_FC=1)
target_include_directories(modbus_rtu_lean_compile PRIVATE . tests)
