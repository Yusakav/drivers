# 轻量级嵌入式驱动开发规范（V1）

> 用途：作为今后使用 Codex 编写 WS2812、SHT30、W25Qxx、OLED 等芯片驱动时的统一需求模板。  
> 目标：**简单、直接、可移植；只实现必要的设备协议与 PHY 数据收发。**

**代码排版、宏/枚举/结构体命名与 Doxygen 注释统一遵循 [`CODING_STYLE.md`](CODING_STYLE.md)。**

## 目录间头文件引用规则（必须遵守）

所有项目内部 `#include "..."` **统一使用相对当前源文件所在目录的路径**；不依赖编译器设置额外的项目 `-I` 搜索路径。系统库仍采用 `#include <stdint.h>` 等尖括号形式。

```c
/* ws2812/ws2812.c */
#include "ws2812.h"
#include "port/ws2812_phy.h"

/* ws2812/ws2812.h */
#include "../common/drv_errno.h"

/* ws2812/port/ws2812_phy.h */
#include "../../common/drv_errno.h"

/* ws2812/example/ws2812_app_example.c */
#include "ws2812_app_example.h"
#include "../ws2812.h"
#include "../../common/logger.h"
```

`../` 表示上一级目录，`../../` 表示上两级目录。每次添加新驱动时，按实际位置计算，不直接复制其他目录的路径。`port/*.c` 依旧只包含同目录 PHY 头文件，底层 MCU 头文件由用户按真实项目路径自行适配。

## 1. 已确定的原则

1. 使用 **C99**，兼容裸机环境；不依赖 RTOS，应用自行处理并发和调用时机。
2. 每个芯片一个独立目录，只分 **Driver 协议层** 和 **PHY 硬件层**。
3. **Driver** 只负责设备命令、协议数据组织、必要的编码/解码、校验和数据转换；调用 PHY 的普通 C 函数进行收发。
4. **PHY** 只负责硬件层数据收发或波形输出，用户根据所用 MCU 自行实现。可提供接口声明及待填充的 `.c` 模板，但不得假装已完成硬件实现。
5. **APP** 决定何时调用、等待多久、何时读取、如何调度；Driver **不加入 `delay`、tick、定时等待、轮询状态机等应用时序管理**，除非某个芯片的具体需求另有明确约定。
6. **不使用** `handle`、`void *` 硬件上下文参数、回调函数、函数指针、设备注册机制、通用设备管理器或动态内存分配（`malloc/calloc/realloc/free`）。
7. 不为了“统一”而强迫不同芯片拥有相同函数；**每个驱动只暴露必要的 API**，不强制 `init()`、`deinit()`。
8. 公共错误码统一，尽量少；所有接口的成功/失败含义必须明确。
9. 不依赖具体 MCU HAL/SDK：`xxx.c` / `xxx.h` 不包含 STM32 HAL、ESP-IDF 等平台头文件；相关代码仅存在于用户实现的 `port/xxx_phy.c`。
10. **不提前设计未来功能**。覆盖数据手册中实际适用的功能与方案，不添加芯片不存在的接口或无意义抽象。

## 2. 文件目录

```text
Drivers/
├── common/
├── sm_template/
└── xxx/
    ├── xxx.h
    ├── xxx.c
    ├── xxx_opts.h
    ├── port/
    │   ├── xxx_phy.h           # 单方案时的示例
    │   └── xxx_phy.c
    └── example/
        ├── xxx_app_example.h
        └── xxx_app_example.c
```

多方案时根据实际协议或硬件实现拆分，如 `xxx_pwm_phy.h/.c` 和 `xxx_spi_phy.h/.c`；单方案不强制增加无意义的选择。只编译选中的 PHY 实现，不复制公共文件。上述结构是新驱动规范，不代表现有驱动已迁移。

## 3. 文件职责与依赖

| 文件 | 负责 | 不负责 |
| --- | --- | --- |
| `xxx.h` | 对 APP 提供必要的协议操作 API | 暴露 MCU HAL 细节 |
| `xxx_opts.h` | 编译期选择功能、引脚和硬件方案 | 硬件操作和运行时状态 |
| `xxx.c` | 命令组织、协议格式、编码解码、校验、调用 PHY | GPIO/I2C/SPI/DMA 的硬件实现、应用调度 |
| `port/xxx_phy.h` | 声明当前芯片确实需要的底层收发函数 | 回调注册、通用总线对象 |
| `port/xxx_phy.c` | 用户自己实现实际硬件传输 | 设备上层业务逻辑 |
| `common/drv_errno.h` | 少量统一错误码 | 硬件适配 |

调用方向：`APP → xxx.c → 选定的 PHY → MCU 外设`；OPTS 为各文件提供统一的编译期配置，本身不增加运行时层。PHY 文件名和数量按实际方案确定。

## 4. 接口与编码规则

- 使用 `snake_case`：公共协议函数用 `xxx_操作()`，PHY 函数用 `xxx_phy_操作()`。
- 直接使用普通函数，**不传 `handle`**；PHY 自行选定具体外设。
- 使用 `<stdint.h>`、`<stddef.h>` 等 C 标准头文件；有指针参数时做必要的空指针检查。
- 传入只读数据使用 `const`；长度单位要明确，例如 `len` 为**字节数**。
- 简单功能优先采用独立函数和调用者提供的数组。若某个设备确实需要保存配置或状态，才使用**公开的简单结构体**，配置字段可在必要的初始化函数中复制进去；不强制每个驱动都要有结构体。
- 内存完全由调用者提供，Driver 不分配也不释放。
- 避免在公共头文件里加入平台特定类型。
- 错误码可采用以下最小集合；如确实需要新的错误种类，再经讨论增加：

```c
#ifndef DRV_ERRNO_H
#define DRV_ERRNO_H

typedef enum {
    DRV_OK       =  0,
    DRV_ERROR    = -1,
    DRV_EINVAL   = -2,
    DRV_ETIMEOUT = -3,
    DRV_EBUSY    = -4,
    DRV_ECRC     = -5
} drv_err_t;

#endif
```

## 5. WS2812 协议片段参考

以下片段仅说明数据和传输契约，并非包含 OPTS、多 PHY 和状态机的完整新驱动；新驱动必须遵循第 2、8 节。

### 5.1 协议边界

- Driver 接收用户提供的颜色数据缓冲区，按常见 WS2812 的 **GRB、每颗 3 字节、MSB first** 组织数据。
- PHY 接收**原始 GRB 字节流**，转换并输出符合芯片规格的物理时序，可在用户实现中选择 PWM、SPI 编码、RMT 等方式。
- APP 决定何时修改像素、何时发送；不在 Driver 中写 `delay()`。
- 如采用异步 DMA，PHY 必须明确何时允许再次发送，以及源缓冲区的有效期。**本样例默认 `ws2812_phy_send()` 在完整发送结束后才返回 `DRV_OK`**，避免异步语义不清；若项目明确要求异步，先单独确定接口契约，不擅自添加回调或状态机。
- WS2812 所需的复位/锁存低电平属于 PHY 的波形发送约定，而不是 APP 的固定 `delay()`。

### 5.2 `ws2812_phy.h`

```c
#ifndef WS2812_PHY_H
#define WS2812_PHY_H

#include <stdint.h>
#include "../../common/drv_errno.h"

/* len 是原始 GRB 数据的字节数；返回 DRV_OK 表示本次波形发送完成。 */
drv_err_t ws2812_phy_send(const uint8_t *data, uint16_t len);

#endif
```

### 5.3 `ws2812.h`

```c
#ifndef WS2812_H
#define WS2812_H

#include <stdint.h>
#include "../common/drv_errno.h"

drv_err_t ws2812_set_pixel(
    uint8_t *buffer,
    uint16_t led_count,
    uint16_t index,
    uint8_t red,
    uint8_t green,
    uint8_t blue
);

drv_err_t ws2812_show(const uint8_t *buffer, uint16_t led_count);

#endif
```

### 5.4 `ws2812.c`

```c
#include "ws2812.h"
#include "port/ws2812_phy.h"
#include <stddef.h>

/* 调用者保证 buffer 容量至少为 led_count * 3 字节。 */
drv_err_t ws2812_set_pixel(
    uint8_t *buffer, uint16_t led_count, uint16_t index,
    uint8_t red, uint8_t green, uint8_t blue
)
{
    if (buffer == NULL || index >= led_count) {
        return DRV_EINVAL;
    }

    uint32_t offset = (uint32_t)index * 3U;
    buffer[offset]      = green;
    buffer[offset + 1U] = red;
    buffer[offset + 2U] = blue;
    return DRV_OK;
}

drv_err_t ws2812_show(const uint8_t *buffer, uint16_t led_count)
{
    if (buffer == NULL || led_count == 0U || led_count > UINT16_MAX / 3U) {
        return DRV_EINVAL;
    }

    return ws2812_phy_send(buffer, (uint16_t)(led_count * 3U));
}
```

### 5.5 `ws2812_phy.c` 用户实现模板

```c
#include "ws2812_phy.h"

/*
 * 用户在此文件内实现具体 MCU 的波形输出。
 * 必须按 ws2812_phy.h 约定处理 GRB 输入和完成语义。
 * 下方故意不提供可链接的假实现：未适配时应出现链接错误。
 */
```

### 5.6 APP 示例（文件位于 `ws2812/example/`）

```c
#include "../ws2812.h"

#define LED_COUNT 8U
static uint8_t led_buffer[LED_COUNT * 3U];

void app_led_update(void)
{
    (void)ws2812_set_pixel(led_buffer, LED_COUNT, 0U, 255U, 0U, 0U);
    (void)ws2812_set_pixel(led_buffer, LED_COUNT, 1U, 0U, 255U, 0U);
    (void)ws2812_show(led_buffer, LED_COUNT);
}
```

实际项目应检查返回码；以上仅展示调用关系。`ws2812_show()` 不会为调用者创建像素缓冲区。

## 6. 其他芯片如何套用

| 芯片 | Driver 只处理 | PHY 由用户实现 |
| --- | --- | --- |
| SHT30 | 发送测量命令、读取结果、CRC、换算 | I2C 发送/接收 |
| WS2812 | 像素数据、GRB 排列 | WS2812 时序输出 |
| W25Qxx | 读写/擦除指令、地址和协议数据 | SPI 收发、CS 控制 |
| SSD1306 | 命令和显示数据组织 | I2C 或 SPI 收发 |

以 SHT30 为例，Driver 可分别提供 `sht30_start_measurement()` 和 `sht30_read_data()`；**发送后何时读取由 APP 决定**。不要为了等待测量结束而擅自加入 `delay_ms()`、tick 或状态机。

## 7. 芯片型号驱动开发输入

用户只需提供芯片型号。按 `AGENTS.md` 查找官方资料，覆盖适用的软件功能、通信方式和硬件方案，生成 Driver、OPTS、PHY 模板和 APP 示例；不要求用户重复填写通信方式或寄存器表。资料不足的项目明确列出，不得猜测。

## 8. OPTS、可选功能与多 PHY

`xxx_opts.h` 是每个新驱动的统一编译期配置入口，需有文件头和 include guard；选择宏使用芯片前缀与 `0U` / `1U`，注明默认值、作用、依赖及硬件含义。每个翻译单元必须使用同一份配置。单一通信方案也保留 OPTS，但不虚构不存在的选项。

Driver、PHY 和 APP 在声明、定义及调用处一致包含对应 OPTS（跨目录用 `../xxx_opts.h`），使用数值 `#if`；宏为 0 时相应代码不参与编译，且对象文件不引用对应 PHY。区分芯片内部报警协议与外部 ALERT 引脚：关闭引脚不应自动关闭可独立使用的内部状态或阈值操作。硬件引脚的输入、输出、初始化仅在数据手册及应用确需时声明；具体 GPIO 映射与实现归 PHY 用户。

对于互斥方案，各选项分别限制为 0 或 1，且总和必须为 1；非法值、零选和多选均以 `#error` 拒绝。驱动只包含被选 PHY 的声明并直接调用普通函数，不使用函数指针。各 PHY 可使用共同函数契约，但工程只能链接选中实现，避免重复定义；若使用不同名称则条件编译选择对应调用。非互斥特性只验证值和真实依赖，不强制恰选一种。

以下为结构示意，PWM 与 SPI 是同一波形协议的两种 MCU 实现，不表示芯片具备两种原生协议：

```c
/* xxx_opts.h 中：选项及编译期检查 */
#define XXX_USE_PWM 1U /**< 使用 PWM PHY */
#define XXX_USE_SPI 0U /**< 使用 SPI PHY */
#define XXX_USE_ALERT_PIN 0U /**< 读取器件输出、MCU 输入的 ALERT 引脚 */
#if ((XXX_USE_PWM != 0U) && (XXX_USE_PWM != 1U)) || \
    ((XXX_USE_SPI != 0U) && (XXX_USE_SPI != 1U)) || \
    ((XXX_USE_ALERT_PIN != 0U) && (XXX_USE_ALERT_PIN != 1U))
#error "OPTS switches must be 0 or 1"
#endif
#if (XXX_USE_PWM + XXX_USE_SPI) != 1U
#error "Select exactly one PHY"
#endif
```

例如，仅在需要外部引脚读取时提供 PHY 声明与 APP 调用：

```c
/* port/xxx_phy.h：相对本头文件路径 */
#include "../xxx_opts.h"
#include "../../common/drv_errno.h"
#include <stdint.h>
#if XXX_USE_ALERT_PIN
/** @brief 读取假设的 ALERT 输入电平。
 * @param level 输出电平，不可为 NULL
 * @return DRV_OK 成功；其他值表示 PHY 错误
 */
drv_err_t xxx_phy_alert_read(uint8_t *level);
#endif /* XXX_USE_ALERT_PIN */
```

```c
/* example/xxx_app_example.c：对应调用也使用相同条件 */
#include "../xxx_opts.h"
#if XXX_USE_ALERT_PIN
#include "../port/xxx_phy.h"
/* 具体状态处理函数内： */
/* uint8_t level; drv_err_t ret = xxx_phy_alert_read(&level); */
#endif /* XXX_USE_ALERT_PIN */
```

PHY 实现及实际 APP 状态代码也必须采用同一开关；以上为片段，非可直接编译的完整 APP。

上述 ALERT 是假设芯片输出、MCU 输入的示例；真实极性、方向及初始化要求必须查手册。告警 GPIO 功能开启时仅声明实际所需接口；关闭时连同 APP 调用一起排除。按 `CODING_STYLE.md` 的条件编译和注释规则实现，并验证各配置的编译及关闭时的链接依赖。

## 代码格式的唯一维护位置

宏定义格式、结构体/枚举排版、注释规范统一维护在根目录 `CODING_STYLE.md`，不要在每个设备目录重复复制，也不要从上传的 INA226 文件复制回调架构。

## 日志规范（必须遵守）

统一使用仓库 `common/logger.h`，在**需要日志的 `.c` 文件**中先定义等级及标签，再按当前目录的相对路径引用：

```c
#define LOG_LEVEL LOG_LVL_DEBUG
#define LOG_TAG "xxx.c"
#include "../common/logger.h"

LOG_D("debug value=%u", value);
LOG_I("initialized");
LOG_W("retry required");
LOG_E("transfer failed: %d", ret);
```

- `LOG_TAG` 使用实际文件名，如 `"ws2812.c"`、`"sht30_app_example.c"`；各 `.c` 独立设置，不要把 `LOG_LEVEL`/`LOG_TAG` 写进公共头文件。
- `LOG_D/LOG_I/LOG_W/LOG_E` **自动添加回车换行**，调用时**不要附加 `\n`**。
- 关键初始化、状态切换、操作失败和超时使用适当等级记录；高频收发、循环、每颗 LED 修改不逐次打印，避免影响实时性。
- PHY 模板属于用户实现部分，不要求打印；可按具体 MCU 工程需要自行接入。
- 本仓库 `common/logger.h` 是可替换的 `printf` 参考实现；MCU 工程可替换其底层输出以接入串口/RTT，但保持上述宏名和自动换行语义。


## 新驱动的源码注释要求

新增 `<device>/` 时应同时完成 `<device>.h/.c`、`<device>_opts.h`、各 PHY 和 APP 示例的注释。
文件头写 `@file`、`@brief`；公开 API 声明写参数/返回值/调用时机；寄存器常量、结构体字段、状态枚举及关键状态处理函数写清楚用途。
不要只修改 `CODING_STYLE.md` 而遗漏实际代码；详见该文件的“源码注释验收要求”。


## 注释验收（V6 补充）

每个新驱动的 `xxx.h/.c`、`port/xxx_phy.h/.c`、`example/xxx_app_example.h/.c` 都按 `CODING_STYLE.md` 第 9 节逐函数检查。**定义和声明都要检查**，不能因 `.h` 已有注释就省略 `.c` 函数定义的 `@brief`。每个参数、非 `void` 返回值以及必要的业务约束应说明；禁止与实现不符的空泛注释。
