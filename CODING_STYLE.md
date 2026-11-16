# C 编码与注释规范（CODING_STYLE.md）

> 依据 `ina226.h` / `ina226.c` 的代码表现形式提炼；**只参考命名、分组、注释和排版，不采用其回调 I2C、`ops`、`user`、`handle` 或设备管理设计**。
> 适用于仓库所有 `xxx.h/.c`、`port/xxx_phy.h/.c`、`example/xxx_app_example.h/.c`。C99，简洁优先。

## 1. 文件头与头文件保护

每个文件使用精简 Doxygen 文件头，明确文件和职责，不复制长篇芯片数据手册；日期、作者不明确时不要编造。

```c
/**
 * @file sht30.h
 * @brief SHT30 设备协议接口
 * @note 硬件读写由 port/sht30_phy.c 实现，应用负责测量时机。
 */
#ifndef SHT30_H
#define SHT30_H

#include <stdint.h>
#include "../common/drv_errno.h"

/* 声明放在此处 */

#endif /* SHT30_H */
```

`.c` 文件先包含对应的 `.h`，再包含依赖的 PHY / 标准头文件；不要包含具体 MCU SDK 头文件（PHY `.c` 除外）。

## 2. 宏定义规则

- 名称大写，下划线分隔：`<DEVICE>_<类别>_<名称>`，如 `INA226_REG_CONFIG`、`WS2812_BYTES_PER_LED`。
- 按「芯片常量 / 寄存器地址 / 位掩码 / 换算常量」等实际内容分组；**不为了分组而增加空宏**。
- 对齐宏名称、数值、注释（同一分组内即可）；数值常量按类型使用 `U`、`UL`、`f` 等后缀。
- 寄存器常量若其他文件需要则放 `xxx.h`；只供 `.c` 内使用的位掩码、换算系数应放在 `xxx.c`。
- 不使用无括号的复杂表达式宏；简单数值常量优先 `#define`，不要把普通函数写成宏。

```c
/* ==================== 寄存器地址 ==================== */
#define INA226_REG_CONFIG         0x00U   /**< 配置寄存器 */
#define INA226_REG_BUS_VOLTAGE    0x02U   /**< 总线电压寄存器 */

/* ==================== 位域与换算常量 ==================== */
#define INA226_CONFIG_RESET_BIT   0x8000U /**< 软件复位位 */
#define INA226_BUS_LSB_V          0.00125f /**< 总线电压 LSB，单位 V */
```

## 头文件路径格式（强制）

项目内部头文件始终以**当前 `.c/.h` 文件所在目录**为起点写相对路径，避免依赖工程全局 include 目录。禁止跨目录只写 `#include "drv_errno.h"`、`#include "xxx_phy.h"`、`#include "logger.h"` 等裸文件名。

- 同级：`#include "ws2812.h"`
- 下级：`#include "port/ws2812_phy.h"`
- 上一级：`#include "../ws2812.h"`
- 上两级：`#include "../../common/logger.h"`
- 标准头文件：`#include <stdint.h>`

不要使用从仓库根目录起算的 `#include "common/..."`，除非当前源码文件确实就在根目录。新增文件应通过无需工程特定 `-I` 参数的编译检查。

## 3. 枚举、结构体与类型

- 枚举类型命名 `<device>_<purpose>_t`，枚举成员命名 `<DEVICE>_<PURPOSE>_<VALUE>`。
- 结构体类型命名 `<device>_<purpose>_t`；字段采用 `snake_case`，注明单位（例如 `_ms`、`_mv`、`_raw`）。
- 字段后可使用 `/**< ... */` 简短解释；结构体前用 `/** @brief ... */` 说明用途。
- 只有协议确需保存配置或结果时才定义结构体。**不为统一而创造 `ctx`、`handle`、`ops` 或通用设备对象**。
- 若设备确有初始化参数，配置由应用提供，必要时复制到驱动自己的简单静态变量或公开结构体；不做动态分配。

```c
/** @brief SHT30 单次测量数据 */
typedef struct {
    float temperature_c;    /**< 温度，单位 ℃ */
    float humidity_pct;     /**< 相对湿度，单位 %RH */
} sht30_measurement_t;

/** @brief 测量精度选择 */
typedef enum {
    SHT30_REPEATABILITY_HIGH = 0, /**< 高精度 */
    SHT30_REPEATABILITY_MEDIUM,   /**< 中精度 */
    SHT30_REPEATABILITY_LOW       /**< 低精度 */
} sht30_repeatability_t;
```

`drv_err_t` 只定义在 `common/drv_errno.h`，各驱动不要重复定义新的通用错误类型。

## 4. 函数命名、声明和排版

- 公共协议函数：`<device>_<verb>[_object]()`，例如 `sht30_read_data()`。
- PHY 函数：`<device>_phy_<verb>()`，如 `sht30_phy_read()`。
- APP 函数：`<device>_app_<verb>()`，如 `sht30_app_proc()`。
- 只在本文件使用的辅助函数标记 `static`，函数名用 `snake_case`。
- 四空格缩进；大括号独占函数/控制语句的下一行还是同行？**统一为 K&R 风格：函数起始大括号另起一行，`if/for/switch` 起始大括号同行**。
- 避免无必要的长参数表；太长则逐参数换行并缩进对齐。
- 检查指针与输入范围；失败立即返回，避免过深嵌套。

```c
static uint8_t sht30_crc8(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0xFFU;

    if (data == NULL) {
        return 0U;
    }

    /* 仅做协议计算，不包含硬件收发和时间管理 */
    return crc;
}
```

上面的 CRC 函数只是**排版示例，不是可用的 CRC 实现**。

## 5. Doxygen 注释格式

对外 API 使用 `/** ... */`，至少包含 `@brief`、重要 `@param`、`@return`；必要时增加 `@note`（缓冲区大小、调用时机、数据单位、阻塞语义）。内部简单函数使用一行说明即可，不逐行重复代码含义。

```c
/**
 * @brief 读取 SHT30 测量结果
 * @param temperature_c 输出温度，单位 ℃，不可为 NULL
 * @param humidity_pct 输出相对湿度，单位 %RH，不可为 NULL
 * @return DRV_OK 成功；DRV_EINVAL 参数错误；DRV_ECRC 数据校验失败；其他错误来自 PHY
 * @note 本函数不等待转换完成；读取时机由 APP 负责。
 */
drv_err_t sht30_read_data(float *temperature_c, float *humidity_pct);
```

- `@brief` 用中文概括“做什么”，不需要写具体实现细节。
- `@param` 用参数实际名字，注明输入/输出、单位、空值规则。
- `@return` 说明成功及可发生的错误，不写没有实现的返回码。
- 复杂协议位域、公式或特殊时序的注释写在相关位置，不能把过期注释保留在修改后的代码里。
- 行尾 `/**< ... */` 用于枚举项、结构体字段、寄存器常量；普通语句后尽量用 `/* ... */`，**不要将 `/**<` 用作任意代码行注释**。
- 注释风格可参照 INA226 文件，但不要求无意义的大段分割线、逐句重复代码或错误的“自动支持”描述。

## 6. 分区顺序

`xxx.h` 建议：文件头 → include guard → 标准/公共头文件 → 宏定义 → 枚举 → 数据结构 → API 声明 → guard 结束。

`xxx.c` 建议：文件头 → include → `.c` 内部宏 → `static` 变量（确实需要时）→ 内部辅助函数 → 对外 API 实现。

`example/xxx_app_example.c` 建议：include → 状态枚举/静态变量 → `set_state_timeout()` → `set_state()` → `process_state_xxx()` → `xxx_app_init()` → `xxx_app_proc()`。统一在 `proc()` 检查超时，必要时各状态用 `sub_step`。

## 7. 不允许从 INA226 参考源码继承的实现

上传的 INA226 使用 `ina226_i2c_ops_t`、`ina226_read_reg16_t`/`write_reg16_t` 回调、`void *user`、多实例 `ina226_t`；这些是**源文件现有结构**，不是本仓库的接口规范。Codex 写新驱动时应直接调用 `xxx_phy_read()` / `xxx_phy_write()` 等普通函数。也不要照搬它的专用 `INA226_RET_*` 错误码（用公共 `drv_err_t`）。

## 8. 最小代码检查清单

- [ ] 宏和枚举均有设备名前缀，数值后缀/单位正确
- [ ] 结构体仅含实际必要字段，字段类型、注释和单位一致
- [ ] `xxx.h` 无 MCU SDK 依赖，`xxx.c` 只调用 PHY 普通函数
- [ ] 对外函数有 `@brief`、`@param`、`@return`（适用时）
- [ ] 没有 `handle` / `ctx` / 回调 / 动态内存 / 驱动内 `delay` 或 `tick`
- [ ] 状态机仅在 `example/`，超时统一由 `xxx_app_proc()` 检查
- [ ] PHY 模板未伪造成功结果，函数语义与实现一致
- [ ] 所有内部 `#include` 都以当前文件目录为起点使用相对路径，无需项目专属 `-I`
- [ ] 不影响其他芯片目录，至少完成 C99 语法编译检查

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

## 8. 源码注释验收要求（必须检查实际文件）

- 新建的 **每个 `.h` 和 `.c`** 必须有 `@file`、`@brief` 文件头，必要时增加 `@note`。
- 每个公开 API 的**声明**必须包含 Doxygen `@brief`、每个参数的 `@param` 和 `@return`（无返回值注明无），实现处可用简短 `@brief` 指向声明。
- 枚举类型、枚举成员、结构体与其字段、关键宏均须有说明；说明实际作用和单位，不写空泛套话。
- 内部辅助函数和应用状态机各状态的处理函数，应说明该函数的职责；协议关键位域、顺序要求和数学公式添加必要注释。
- PHY 模板必须明确用户需填写哪些硬件操作、传输数据格式以及错误返回语义。
- `LOG_D/I/W/E` 宏自带回车换行，日志行**不要**添加 `\n`；状态机日志应有必要内容，不刷屏。
- Codex 完成后检查**所有实际源文件的注释覆盖情况**，不能只写规则文档而让 `.c/.h` 仍然没有注释。


## 9. 强制逐函数注释核查（新增 V6）

**完成每次驱动开发或修改后，必须检查实际交付的全部 `.h/.c` 文件，不允许只依据头文件或只抽查部分函数。**

1. 每个 `.h/.c` 顶部写 `@file`、`@brief`，必要时写 `@note`。
2. **每个函数定义的前面**必须有紧邻的 Doxygen `/** ... */` 注释；不能仅在函数声明处写注释。公开函数应同时在 `.h` 声明位置写完整注释。
3. 有参数的函数，为每个参数写对应的 `@param`；无参数时不添加虚构参数。使用真实参数名，指出输入/输出、单位、NULL 规则（适用时）。
4. **非 `void` 返回类型**必须写 `@return`，列出实际成功/失败语义。`void` 返回类型可写 `@return 无`，也可省略，保持同一模块风格一致。
5. `static` 内部函数至少写 `@brief`；参数或返回值有不直观含义时同样添加 `@param` / `@return`。不要因函数短而漏注释。
6. 状态机 `process_state_xxx()` 需要 `@brief`，复杂的 `sub_step` 可补步骤说明，但不得把每行代码翻译成注释。
7. PHY `.h` 中写清函数所需的硬件行为、传输格式和错误语义；PHY `.c` 中每个模板函数也有 Doxygen 注释，明确需用户实现，不得返回伪成功。
8. 检查宏、枚举、结构体及每个成员注释；对隐藏的硬件约束、边界条件写 `@note`。
9. 注释必须与代码一致：**禁止编造**未实现的检查、错误码、超时、DMA 完成语义及实际硬件验证结论。
10. 所有跨目录 include 继续使用相对于源文件位置的路径；日志继续使用 `LOG_D/I/W/E`，日志自带换行。

### 逐函数验收格式

最终交付说明中应报告：检查文件数、函数总数、缺失注释函数数、已补注释数、剩余未解决项。必要时列出函数名及文件路径；**不得未经检查直接声称全部符合要求**。

```c
/**
 * @brief 读取 INA226 厂商 ID 和芯片 ID
 *
 * @param manufacturer 输出厂商 ID，不可为 NULL
 * @param die          输出芯片 ID，不可为 NULL
 *
 * @return DRV_OK 成功
 * @return DRV_EINVAL 参数非法
 * @return 其他错误码由 PHY 层返回
 */
drv_err_t ina226_read_id(uint16_t *manufacturer, uint16_t *die);
```

**注意：注释只说明真实实现。**如果 PHY 当前统一折叠成 `DRV_ERROR`，就不能在文档中声称会返回详细 I2C 错误码。


## 10. OPTS 命名、注释和条件编译

- 每个新芯片的 `<device>_opts.h` 写文件头及 include guard；宏名使用 `<DEVICE>_USE_<FEATURE>` 或能清楚表达用途的芯片前缀名称，布尔选项仅取 `0U` / `1U`。每个宏注明作用、默认值、方向或约束；非布尔参数注明单位和合法范围。OPTS 只承载编译期配置，不引入运行时对象。
- 各条件使用 `#if DEVICE_USE_FEATURE`，不要用 `#ifdef` 测试可能定义为 0 的开关。预处理指令左对齐，嵌套保持清晰，以 `#endif /* DEVICE_USE_FEATURE */` 标明较长区块；声明、定义、调用及 APP 条件保持一致。需要时在头文件或源文件以相对路径包含同一 OPTS，例如 PHY 中 `#include "../xxx_opts.h"`，Driver 同级 `#include "xxx_opts.h"`。
- 用 `#if`/`#error` 拒绝布尔值不为 0 或 1、互斥方案零选或多选，以及不满足实际依赖的组合。检查放在 OPTS 头中，使任何使用它的翻译单元一致失败；不要用 `#ifdef` 将 0 误判为启用。其他数值选项按数据手册范围检查。
- 编译检查覆盖每个支持的 PHY 和功能开/关；检查关闭功能时预处理结果及链接不需要其 PHY 符号，同时验证无效组合确实报错。不同翻译单元不得使用互相矛盾的配置。Doxygen、日志、相对路径及 C99 既有规则继续适用。
