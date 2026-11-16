cmake_minimum_required(VERSION 3.16)
project(ws2812_host_tests C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Werror -Wpedantic)
endif()

enable_testing()

add_executable(test_ws2812_spi
    ws2812.c
    SPI/ws2812_spi.c
    PWM/ws2812_pwm.c
    tests/test_ws2812.c)
target_include_directories(test_ws2812_spi PRIVATE . SPI PWM)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(test_ws2812_spi PRIVATE -Wno-unused-function)
endif()
add_test(NAME ws2812_spi COMMAND test_ws2812_spi)

add_executable(test_ws2812_pwm
    ws2812.c
    SPI/ws2812_spi.c
    PWM/ws2812_pwm.c
    tests/test_ws2812.c)
target_compile_definitions(test_ws2812_pwm PRIVATE
    WS2812_USE_PWM=1U
    WS2812_PWM_CONFIG_RESET_SLOTS=3U)
target_include_directories(test_ws2812_pwm PRIVATE . SPI PWM)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(test_ws2812_pwm PRIVATE -Wno-unused-function)
endif()
add_test(NAME ws2812_pwm COMMAND test_ws2812_pwm)

add_executable(test_ch582m_phy
    SPI/ws2812_phy_ch582m.c
    tests/test_ch582m_phy.c)
target_include_directories(test_ch582m_phy PRIVATE
    . SPI tests/include)
add_test(NAME ch582m_phy COMMAND test_ch582m_phy)

# Compile the board example against the small host SDK shim to catch API drift.
add_library(ch582m_example_compile OBJECT example/ws2812_app.c)
target_include_directories(ch582m_example_compile PRIVATE
    . SPI example tests/include)

add_library(ch582m_example_compile_pwm OBJECT example/ws2812_app.c)
target_compile_definitions(ch582m_example_compile_pwm PRIVATE WS2812_USE_PWM=1U)
target_include_directories(ch582m_example_compile_pwm PRIVATE
    . PWM example tests/include)
