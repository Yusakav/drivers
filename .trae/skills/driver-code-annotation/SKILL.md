---
name: driver-code-annotation
description: Annotate C embedded driver source and header files with Doxygen comments and line-end field annotations. Use when the user asks to add comments to .c or .h driver files, or to apply this project's code annotation style.
---

# Driver Code Annotation

为 C 语言嵌入式驱动的 .c 和 .h 文件添加规范注释。**仅新增注释，不修改任何代码逻辑**。

## 触发条件

当用户说"给 XXX.c/XXX.h 添加注释"、"标注这个文件"、"apply the comment style" 等请求时启用。

## 核心约束

1. **零逻辑改动**：只写注释，不删不挪不改任何代码
2. **函数内部不写注释**：不解释 if/for/while 的逐行逻辑（用户没问就不加）
3. **保留原有注释**：文件中已有的行内注释或块注释，除非格式需要统一否则原样保留
4. **中文注释**：所有注释用中文，变量名/类型名/宏名保持英文

## 注释格式规范

### 1. 文件头（.c 和 .h 都要写）

```c
/**
* @file xxx.h
* @brief 一句话说明文件职责（≤ 25 字）
*
* 所属模块：XXX 驱动（I2C/SPI/UART/协议栈）
* 对应实现：xxx.c（.h 写 .c 名，.c 写 .h 名）
* 依赖：xxx.h / xxx.c / soft_i2c.h（列关键头文件）
*
* 内容/覆盖范围：
*   - 要点 1（如：寄存器读写封装）
*   - 要点 2（如：CONFIG 寄存器位域编码）
*   - 要点 3（如：校准公式 + 范围校验）
*
* 使用约定（可选，.c 实现文件可省）：
*   1. step 1
*   2. step 2
*   3. step 3
*/
```

### 2. 宏定义（行尾注释）

```c
#define INA226_CONFIG_RESET_BIT      0x8000U   /**< CONFIG 寄存器 bit15=RESET */
#define USBPD_SPI_DEFAULT_HZ 2400000UL         /**< 默认 SPI 时钟（Hz）—— 2.4MHz */
#define EXAMPLE_STEPS 200U                     /**< 每对颜色插值步数（0..200） */
```

- 用 `/**< */` （doxygen 行尾注释）
- 说明含义 + 单位（Hz / ms / mV / mA / mW）
- 关键约束要写（如"必须 ≥ 8"、"默认 250U"）

### 3. 枚举值（每个值单独行尾注释）

```c
typedef enum {
    INA226_OK = 0,                    /**< 成功 */
    INA226_RET_NULL = -1,             /**< 参数指针为 NULL */
    INA226_RET_IO = -2,               /**< I2C 读写失败 */
    INA226_RET_PARAM = -3,            /**< 参数超出合法范围 */
} ina226_ret_t;

typedef enum {
    INA226_AVG_1 = 0,     /**< 1 次（默认） */
    INA226_AVG_4,         /**< 4 次 */
    INA226_AVG_16,        /**< 16 次 */
} ina226_avg_t;

typedef enum {
    USBPD_SOP =              0U, /* 端口到端口（Port-to-Port） */
    USBPD_SOP_PRIME,             /* SOP'：端口到线缆（Cable） */
    USBPD_SOP_DPRIME,            /* SOP''：端口到线缆插头（Plug） */
    USBPD_SOP_HARD_RESET,        /* Hard Reset 信号 */
    USBPD_SOP_CABLE_RESET,       /* Cable Reset 信号 */
} usbpd_sop_e;
```

- 返回码枚举：`/**< */` 风格
- 硬件寄存器位域枚举：`/* ... */` 风格（无 doxygen 标签，避免污染符号索引）
- 说明"默认"值、约束范围

### 4. 结构体字段（行尾注释，位域标注 Bit 偏移）

```c
typedef struct {
    float r_shunt_ohm;                  /**< 分流电阻值（Ω，必须 > 0） */
    uint8_t sink_pdo_count;             /**< sink_pdo 有效数量（1..USBPD_MAX_DATA_OBJ） */
    uint8_t epr_sink_pdo_count;         /**< EPR 模式 ≥ 8 才合法 */
    uint8_t initialized;                /**< init 完成标志 */
    uint8_t calibrated;                 /**< calibrate 完成标志 */
} ina226_t;

struct pd_sink_status_t {
    uint8_t state : 4;               /**< 当前状态机状态（见 pd_sink_state_e） */
    uint8_t contract_valid : 1;      /**< 合约有效标志 */
    uint8_t fallback_active : 1;     /**< 5V 兜底合约标志 */
    uint8_t epr_active : 1;          /**< EPR 模式活跃 */
    uint8_t reserved : 1;            /**< 保留位 */
};
```

- 用 `/**< */` 风格
- 标注约束范围（如"必须 > 0"、"1..7"）
- bitfield 字段额外标注 Bit 位置（见 usbpd_def.h 风格）
- 标注单位（Ω / mV / mA / ms）

### 5. 分组分隔线（.c 文件和 .h 文件都要）

```c
/* ===== 对外接口 ===== */
/* ===== 内部辅助函数 ===== */
/* ===== CONFIG 寄存器位域 ===== */
/* ===== SPI 后端 ===== */
/* ===== PHY 层 ===== */
/* ===== DPM 回调 ===== */
```

- 放在宏定义区、结构体区、函数区之间
- 用 `/* ===== ... ===== */` 格式，两侧 `=====` 对齐

### 6. 函数声明（.h 文件 Doxygen 块）

```c
/**
 * @brief  一句话描述函数做什么
 *
 * 详细说明（可选，写关键行为、约束、调用时机）。
 *
 * @param dev  已初始化的设备实例
 * @param voltage_mv  目标电压（mV）
 * @param current_ma  目标电流（mA）
 * @return USBPD_OK 成功；USBPD_ERR_PARAM 参数越界；USBPD_ERR 其他错误
 */
int pd_sink_request(uint32_t voltage_mv, uint32_t current_ma);
```

- `@brief` 必须写，≤ 30 字
- `@param` 每个参数一行，标注类型 + 含义 + 单位
- `@return` 写清楚所有可能返回值的含义
- 多个返回码用分号分隔

### 7. 函数实现（.c 文件 Doxygen 块，与 .h 保持一致）

```c
/**
 * @brief  发起功率请求（仅登记目标，实际发送由状态机在下一机会触发）
 *
 * @param voltage_mv  目标电压（mV）
 * @param current_ma  目标电流（mA）
 * @return USBPD_OK 请求已登记；USBPD_ERR_PARAM 参数越界（超出本 Sink 能力范围）
 */
int pd_sink_request(uint32_t voltage_mv, uint32_t current_ma)
{
    /* 函数内部不写注释 */
    ...
}
```

- Doxygen 块与 .h 中的声明**完全一致**
- 函数体内部不加任何新注释
- 保留原有行内注释（如果有）

### 8. 静态函数（同样要写 Doxygen）

```c
/**
 * @brief  检查设备实例是否就绪（已初始化 + ops 非 NULL）
 * @param dev  设备实例
 * @return INA226_OK / RET_NULL / RET_PARAM
 */
static ina226_ret_t check_ready(const ina226_t *dev)
```

### 9. 全局静态变量（行尾注释）

```c
static ws2812_t g_strip;              /**< WS2812 管理层句柄 */
static ina226_t g_ina226;             /**< INA226 设备实例 */
static uint16_t g_step;               /**< 当前插值步（0..EXAMPLE_STEPS） */
```

### 10. 平台特定标注

- **DMA 对齐**：`/**< DMA 源地址必须 4 字节对齐 */`
- **弱符号**：`/**< 弱符号：平台层提供强符号覆盖 */`
- **volatile 位域**：`/**< ISR 异步写入 */`
- **校准必填**：`/**< 未校准读 current/power 返回 RET_CALIBRATION */`

## .h vs .c 注释差异

| 元素 | .h | .c |
|------|-----|-----|
| 文件头 | @brief + 模块 + 依赖 + 使用约定 | @brief + 模块 + 实现范围 + 关键公式/约束 |
| 宏 | 要写 | 要写 |
| 枚举 | 要写 | 要写 |
| 结构体 | 要写 | 要写 |
| 函数 Doxygen | 要写（对外） | 要写（含静态） |
| 函数内部注释 | — | **不写** |

## 工作流程

1. 先完整 Read 目标文件（.c + 配套 .h）
2. 确认已有注释，标记要保留的
3. 先写文件头（两边）
4. 按宏 → 枚举 → 结构体 → 全局变量 → 函数声明/实现 顺序添加
5. 最后统一检查：零逻辑改动、Doxygen 与声明一致、行尾注释风格统一
