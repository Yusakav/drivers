# WS2812 驱动省空间优化（激进版）实现计划

## Repository Research

用户要求 SPI/PWM 后端仅留必要逻辑，其余尽量在上层同化。分析两端后端的对称差异后得出：

### 必须保留在后端（无法合并）：
1. **核心编码算法**：
   - SPI：`encode_channel()` 1字节→3字节 SPI位编码（3bit/数据位）[ws2812_spi.c#L111-L124](file:///e:/Yusaka/varch/Embed/drivers/WS2812/SPI/ws2812_spi.c#L111-L124)
   - PWM：逐位写 `t0h_ticks` / `t1h_ticks` 到 uint16_t 数组 [ws2812_pwm.c#L163-L168](file:///e:/Yusaka/varch/Embed/drivers/WS2812/PWM/ws2812_pwm.c#L163-L168)
2. **帧尾 RESET 填充类型**：SPI 填 `uint8_t 0`；PWM 填 `uint16_t 0`
3. **PHY 弱符号**：两套不同的 `phy_init` / `phy_transmit` 函数签名（返回值、参数类型不同）
4. **configure 时特有校验**：PWM 必须检查 `0 < t0h < t1h < period`，SPI 检查 `reset_bytes != 0`
5. **缓冲类型**：SPI `uint8_t *`；PWM `uint16_t *`（内部 `frame_size` vs `frame_count` 单位不同）

### 可在上层同化或删除的冗余（本次重点）：
1. **`ordered_channels()` 颜色顺序 switch（6路case共37行×2=74行完全一致）**：
   [SPI/ws2812_spi.c#L61-L97](file:///e:/Yusaka/varch/Embed/drivers/WS2812/SPI/ws2812_spi.c#L61-L97)
   [PWM/ws2812_pwm.c#L33-L69](file:///e:/Yusaka/varch/Embed/drivers/WS2812/PWM/ws2812_pwm.c#L33-L69)
   → 完全上移到 ws2812.c，后端通过 extern 声明直接调用，**删除后端两份重复代码**

2. **`check_ready()` 中冗余检查**：
   init 成功后 `pixels` 指针绝不会变，因此 `dev->pixels == NULL` 检查是死代码 → 删除

3. **`order_valid()` 独立函数**：
   仅 ws2812_init 调一次，内容是单行比较 → 直接内联，**删除函数**

4. **`*_and_show` 便捷接口双重 `check_ready`**：
   先 `set_pixel_rgb(check_ready)` → 再 `show(check_ready + busy)`，同一 dev 连续两次 full 校验
   → 拆出"内部轻量设置 + 一次 show"，避免重复判定

5. **结构体 3 个独立 uint8_t 状态位**：
   `ws2812_t.busy`、`complete_pending`、`initialized` 可合并为 1 字节位域

6. **后端与 PHY 结构体 `initialized`**：
   都是单独 uint8_t，能位域化则位域化

7. **`ws2812.c` 中重复的 `#ifdef WS2812_USE_PWM` 调用形态**：
   init/show 中两套 backend_init / backend_start 形式完全一致。可在 ws2812.c 内部定义宏统一调用名（如 `#define BACKEND_INIT ws2812_pwm_backend_init` 等）进一步压缩视觉重复，但代码量变化不大，作为可选项

## Files and Modules

- `ws2812.h`：ws2812_t 三个状态位 → 位域；注释同步更新
- `ws2812.c`：
  - 新增非 static 的 `ordered_channels()`（供后端 extern 用），原来两端重复代码**全部删除**
  - 删除 `order_valid()` 函数，逻辑内联到 ws2812_init
  - `check_ready()` 删除 `pixels == NULL` 分支
  - 5 个 `*_and_show` 便捷接口改为轻量模式（一次完整校验 + 像素修改 + 一次 show）
  - （可选）内部宏统一 BACKEND_CONFIGURE / BACKEND_INIT / BACKEND_START 名称
- `SPI/ws2812_spi.h`：ws2812_spi_t `initialized` 位域化
- `SPI/ws2812_spi.c`：
  - **删除本地 `ordered_channels()` 函数**（约 37 行）
  - 文件顶部加 `extern void ordered_channels(...)` 调用 ws2812.c 中的共享版本
- `PWM/ws2812_pwm.h`：ws2812_pwm_t `initialized` 位域化
- `PWM/ws2812_pwm.c`：
  - **删除本地 `ordered_channels()` 函数**（约 37 行）
  - 文件顶部加 `extern void ordered_channels(...)`
- `SPI/ws2812_phy_ch582m.h`：ws2812_phy_ch582m_t `initialized` 位域化（若对齐无收益则不改）
- `tests/test_ws2812.c`：无需逻辑改动（位域访问语法不变），确认 ordered_channels 符号能被链接（测试中 SPI/PWM 都有 mock，ws2812.c 提供的 ordered_channels 会被正确链接）

## Implementation Steps

1. **ws2812.h：位域化 ws2812_t**
   - 原：`volatile uint8_t busy; volatile uint8_t complete_pending; uint8_t initialized;`（3 字节）
   - 新：
     ```c
     volatile unsigned busy : 1;
     volatile unsigned complete_pending : 1;
     unsigned initialized : 1;
     ```
     （打包进 1 字节，省 2 字节/实例）
   - 注释：位域仍保持 volatile，ISR 写入语义不变；若 GCC volatile 位域行为有疑虑，回退 `busy` + `complete_pending` 独立 uint8_t，仅 `initialized` 位域化

2. **ws2812.c：ordered_channels 上移 + 删除重复**
   - 在 ws2812.c 顶部（`backend_configure` 之前）放置共享的 `ordered_channels()` 实现
   - 去掉 `static` 关键字，保持 `void` 返回、签名不变
   - SPI/ws2812_spi.c、PWM/ws2812_pwm.c：分别删除本地 `ordered_channels` 静态函数，各自 .c 顶部写 `extern void ordered_channels(const ws2812_rgb_t *pixel, ws2812_color_order_t order, uint8_t channels[3]);`
   - ordered_channels 在 ws2812.h **不对外暴露**（属于内部实现细节，应用层无需知道）

3. **ws2812.c：删除 order_valid，内联到 init**
   - 原 `!order_valid(config->color_order)` → 直接写 `!(config->color_order <= WS2812_ORDER_BGR)`

4. **ws2812.c：简化 check_ready**
   - 删除 `|| (dev->pixels == NULL)` 分支；保留 `dev == NULL → RET_NULL`、`initialized == 0 → RET_PARAM`
   - 理由：ws2812_init 成功后 `dev->pixels` 永远等于 `config->pixels`（非空，init 已校验），之后代码不修改该字段

5. **ws2812.c：便捷接口去双重校验**
   - 原 `set_pixel_rgb_and_show = set_pixel_rgb(check_ready) → show(check_ready+busy)`（两次 check_ready）
   - 新策略：便捷接口内部直接做一次 `check_ready(dev)` → 修改像素 → 调 `ws2812_show(dev)`；show 内部仍会 check_ready 但那是 show 的独立入口（外部直接调 show 的必要防护）
   - 进一步：将像素修改部分拆成"内联无校验私有函数"（比如 `ws2812_set_pixel_rgb_raw`，仅本文件可见），便捷接口一次 check_ready → raw_set → show，最终比原方案少一次完整 check_ready 调用

6. **后端 initialized 位域化**
   - `ws2812_spi_t.initialized`：`uint8_t initialized;` → `unsigned initialized : 1;`
   - `ws2812_pwm_t.initialized`：同上
   - `ws2812_phy_ch582m_t.initialized`：同上

7. **同步测试断言**
   - 运行 CMake 测试（见 Validation），由于字段访问语法（`dev->busy` / `dev->initialized`）完全相同，测试无需修改即可通过
   - 若链接阶段报 ordered_channels 符号未定义：确认 ws2812.c 中未加 static，并确保 test 目标把 ws2812.c 链接进去（CMakeLists.txt 已包含，无需额外改）

## Dependencies and Considerations

- **ordered_channels 非 static 暴露符号**：不对外暴露头文件，仅后端 .c 通过 extern 声明内部使用；不影响应用层 API（应用只 include ws2812.h）
- **volatile 位域 ISR 安全**：原 `busy = 1U / 0U` 是单字节赋值；位域 `dev->busy = 1` 会被 GCC 编译为读-改-写整个字节。由于 `busy`、`complete_pending`、`initialized` 的写入者互不相同（ISR 写 busy=0 / complete_pending=1；主循环写 busy=1 / complete_pending=0 / initialized=1），单字节内的读改写不会破坏其他 bit（GCC 会用 AND/OR 指令保留其他 bit 原值）
- **PWM/SPI 后端编译隔离**：实际固件中只会用一套后端（编译宏二选一），ordered_channels 只会被链接到被启用的那一个，不会有重复符号

## Validation

1. 构建并跑全部单元测试：
   ```
   cmake -S e:\Yusaka\varch\Embed\drivers\WS2812 -B e:\Yusaka\varch\Embed\drivers\WS2812\build
   cmake --build e:\Yusaka\varch\Embed\drivers\WS2812\build
   ctest --test-dir e:\Yusaka\varch\Embed\drivers\WS2812\build --output-on-failure
   ```
   期望 3 个 test（ws2812_spi / ws2812_pwm / ch582m_phy）+ 2 个 example OBJECT 库编译全部通过

2. 手动检查：
   - test_all_color_orders 通过 → 证明 ordered_channels 上移后 6 种颜色顺序编码不变
   - test_pwm_encoding 通过 → 证明 PWM 后端调用 extern ordered_channels 后比较值不变
   - test_validation_and_io_errors 通过 → 证明 check_ready 简化后 NULL / not_init 仍能正确返回错误

## Risks

- **风险 1：volatile 位域读改写竞争**
  - 如果主循环写 `busy = 1` 与 ISR 写 `complete_pending = 1` 发生在同一指令周期，理论上可能丢失其中一个 bit（实际 RISC-V / 8051 单字节 AND/OR 是单周期不可中断，无此问题）
  - 回退：`busy` 与 `complete_pending` 保持独立 uint8_t volatile，仅 `initialized` 位域化（仍省 1 字节/实例，相对最安全）

- **风险 2：便捷接口内部用 raw_set 跳校验，若未来修改 set_pixel_rgb 校验逻辑忘记同步**
  - 处理：raw_set 仅做实际像素赋值一行；不碰任何校验；所有边界校验在便捷接口入口的一次 check_ready 中完成（和原来两次 check_ready 的并集等价）

- **风险 3：删除 `pixels == NULL` 检查后，用户强制手改 dev 结构体会崩**
  - 处理：这属于破坏封装的未定义行为；原设计已通过 "ws2812_t 字段应视为私有，只能通过 API 访问" 约定规避；仍提供 NULL + initialized 两道防火墙
