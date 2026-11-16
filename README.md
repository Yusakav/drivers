# 嵌入式驱动仓库（Driver + PHY + APP 示例）

本仓库是**单一根目录**。公共规范、状态机参考模板和公共头文件只保留一份；新增芯片直接在根目录创建 `<device>/`。

```text
.
├── README.md
├── DRIVER_TEMPLATE.md
├── CODING_STYLE.md       # 统一 C 命名、宏、结构体及注释风格
├── AGENTS.md
├── sm_template/
│   ├── device_app.h
│   └── device_app.c
├── common/
│   ├── drv_errno.h
│   └── logger.h
└── <device>/                  # 新驱动的结构示例
    ├── <device>.h/.c
    ├── <device>_opts.h        # 编译期功能及方案配置
    ├── port/                  # 按实际方案提供一个或多个 PHY
    └── example/
        └── <device>_app_example.h/.c
```

## 分工

- `<device>/<device>.h/.c`：设备协议和数据处理，不涉及具体 MCU。
- `<device>/<device>_opts.h`：新驱动的编译期功能、可选引脚和硬件方案配置，不是运行时层。
- `<device>/port/`：仅 PHY 接口和由用户自行完成的硬件收发实现；不返回伪造的成功状态。
- `<device>/example/`：参考 `sm_template/` 编写该设备的 APP 状态机示例；定时与业务流程属于 APP。
- `sm_template/`：**供复制和改名参考**，不是必须加入工程的运行时库。
- `common/`：共享错误码和可选日志宏。

## 接入

1. 阅读 `AGENTS.md`、`DRIVER_TEMPLATE.md` 和 `CODING_STYLE.md`，核对目标芯片官方资料。
2. 在新驱动的 `<device>_opts.h` 中选择支持的通信/硬件方案，并将需要的功能和引脚开关设为 `1U`，不用的设为 `0U`。互斥方案必须恰选一个；非法配置在编译期报错。
3. 按数据手册确定引脚方向与电平，在选中 PHY 中实现对应的 MCU 外设操作及实际引脚映射；关闭的可选引脚不需要实现其 PHY 函数。芯片内部告警等协议功能与引脚开关可独立存在。
4. APP/BSP 提供 `uint32_t app_get_tick_ms(void)`；编译驱动、选中的 PHY 和 APP 示例，所有翻译单元使用相同 OPTS；不必编译 `sm_template/device_app.c`。
5. APP 初始化后周期调用 `<device>_app_proc()`。具体接口和等待时间以芯片示例为准。

已有驱动不一定已提供 OPTS；本次规范适用于后续新增驱动，不自动更改已有实现。
PHY 模板不包含实际硬件实现。单纯编译源文件可以检查 C99 语法，但要完整链接和在板上执行，必须补齐用户 PHY 和 Tick。

## 后续新增驱动

用户仅输入芯片型号即可启动开发：查官方资料、覆盖适用功能与方案，新增 `xxx/xxx.h/.c`、`xxx/xxx_opts.h`、适用的一个或多个 PHY 和 `xxx/example/xxx_app_example.h/.c`，并检查配置组合与 C99 编译。公共文件不复制、不改名。

## 哪里修改规范？

- **C 代码风格和注释**：修改 `CODING_STYLE.md`。
- **驱动/PHY 分工和 API 规则**：修改 `DRIVER_TEMPLATE.md`。
- **Codex 工作要求/禁止事项**：修改 `AGENTS.md`。
- **APP 状态机参考实现**：修改 `sm_template/device_app.h/.c`。
- **所有驱动共用的错误码和日志**：修改 `common/drv_errno.h`、`common/logger.h`。
- **某个芯片的协议与演示**：只改 `<device>/<device>.h/.c`、`port/`、`example/`。

新芯片只新增 `<device>/`，不复制公共文件。

## 头文件引用约定

项目内部跨目录头文件统一使用**相对当前 `.c/.h` 文件**的路径，如 `#include "../common/drv_errno.h"`、`#include "port/ws2812_phy.h"`、`#include "../../common/logger.h"`。详见 [`CODING_STYLE.md`](CODING_STYLE.md)。

## 日志约定

公共日志接口：`common/logger.h`，每个需要日志的 `.c` 按实际相对路径引用，并在引用前设置 `LOG_LEVEL`、`LOG_TAG`。`LOG_D/I/W/E` 已自动换行。示例详见 `CODING_STYLE.md`。仓库内为 `printf` 演示实现，目标 MCU 上可替换输出后端。


### V5 注释修订

已在所有现有 C/H 文件补充文件头、对外 API 的 Doxygen 注释、状态枚举及关键内部函数说明；以后生成驱动必须同时完成实际源码注释。


> V6：增强逐函数 Doxygen 注释验收。新驱动及已有驱动修订时均须检查 `.h/.c` 函数声明和定义，具体规则见 `CODING_STYLE.md` 第 9 节。
