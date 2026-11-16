/**
* @file modbus_rtu.h
* @brief Modbus RTU 从站的配置、状态与对外接口
*
* 所属模块：Modbus RTU 从站驱动（公共接口层）
* 对应实现：modbus_rtu.c
* 依赖：modbus_rtu_def.h / modbus_rtu_port.h / modbus_rtu_user.h
*
* 内容/覆盖范围：
*   - modbus_rtu_config_t：单元地址、波特率、广播、地址过滤模式、设备标识
*   - modbus_rtu_slave_t：静态持有的运行时上下文（收帧缓冲 + 状态位域）
*   - 对外接口：init / poll / busy / state
*
* 使用约定：
*   1. 本驱动不做任何阻塞等待：poll 内部最多完成"取字节、校验、组帧、
*      把响应交给 port"，发送与完成判定分别由 port 与后续 poll 承担
*   2. 单元上下文必须由应用静态分配（不使用动态内存），且只允许初始化一次
*   3. poll 的调用间隔必须 ≤ MODBUS_RTU_CFG_T35_IDLE_US，否则会把多帧
*      读成一批导致 CRC 失败；port 侧接收环形缓冲需 ≥ RX_BUF_MIN
*   4. 所有对外接口都可在主循环上下文调用；port_rx/tx 由驱动串行调用，
*      应用只需保证自身环形缓冲的读写原子性
*/
#ifndef MODBUS_RTU_H
#define MODBUS_RTU_H

#include "modbus_rtu_def.h"
#include "modbus_rtu_port.h"
#include "modbus_rtu_user.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 地址过滤模式 */
enum
{
    MODBUS_RTU_LISTEN_OWN = 0, /**< 只接收本机地址 + 广播（默认） */
    MODBUS_RTU_LISTEN_ANY = 1, /**< 接收任意单元地址（用于调试/透传） */
};

/* ===== 配置 ===== */

/** @brief 从站初始化配置（只在 init 时读取一次，不保留指针） */
typedef struct
{
    uint16_t unit_addr;             /**< 从站地址（1..247；0 与 248..255 非法） */
    uint32_t baud;                  /**< 线路波特率（用于估算发送时间窗；8N1 假定 11 位/字节） */
    uint16_t listen_mode;           /**< 地址过滤模式（见上：LISTEN_OWN / LISTEN_ANY） */
    uint16_t broadcast_enable;      /**< 1 = 接受广播帧（地址 0）；0 = 忽略广播 */
    uint16_t diag_enable;           /**< 1 = 允许 0x07 / 0x08 / 0x11；0 = 回复非法功能码 */
    uint16_t report_server_id;      /**< 0x11 回复的字节值（驱动会跳过 0x00，故用 0xFF 表示未设置） */
} modbus_rtu_config_t;

/* ===== 运行时上下文 ===== */

/**
 * @brief 单帧 ADU 缓冲（请求/响应复用）
 *
 * 用联合体提供 16 位视图：寄存器读取直接把大端数据交给应用侧钩子写入
 * 16 位槽位，省掉"先写字节数组再逐字节重排"的一趟搬移；字节视图用于
 * 线路收发与 CRC。
 */
typedef union
{
    uint8_t bytes[MODBUS_RTU_CFG_ADU_CAPACITY]; /**< 线路字节视图 */
    uint16_t words[MODBUS_RTU_CFG_ADU_CAPACITY / 2U]; /**< 16 位视图（地址 + 功能码之后的偶偏移对齐） */
} modbus_rtu_frame_t;

/**
 * @brief 从站运行时上下文（由应用静态分配并传给所有接口）
 *
 * frame 缓冲同时承载请求与响应：Modbus 响应永不长于请求（读响应按数量
 * 计算必然小于等于请求长度 + 数据量，写响应恒为 8 字节），因此就地覆盖
 * 安全，可省去一份等长缓冲。
 */
typedef struct
{
    modbus_rtu_frame_t frame;                   /**< 单帧 ADU 缓冲（请求/响应复用） */
    uint16_t frame_len;                         /**< 当前已收字节数 */
    uint16_t adu_capacity;                      /**< 实际缓冲容量（针对旧版头文件兼容） */
    uint32_t now_us;                            /**< 最近一次 poll 的时基快照 */
    uint32_t last_byte_us;                      /**< 最近一次收到字节的时基 */
    uint32_t tx_start_us;                       /**< 响应交给 port 的时基 */
    uint32_t drain_us;                          /**< 单帧发送保守时间窗（按波特率估算） */
    uint32_t gap_us;                            /**< 帧间静默阈值（默认 T35_IDLE_US） */
    uint16_t resp_len;                          /**< 待发送响应的 ADU 字节数 */
    uint32_t baud;                              /**< 线路波特率快照（用于重算发送时间窗） */
    struct modbus_rtu_state_bitmap_t state;     /**< 运行状态位图 */
    struct modbus_rtu_counters_bitmap_t counters; /**< 诊断计数器 */
    struct modbus_rtu_unit_wire_t unit_filter;  /**< 地址过滤视图（init 时算好） */
    struct modbus_rtu_lines_t lines;            /**< 资源表征（init 时算好，供审计） */
    uint8_t unit_addr;                          /**< 本机地址快照 */
    uint8_t report_server_id;                   /**< 0x11 回复值快照 */
} modbus_rtu_slave_t;

/* ===== 对外接口 ===== */

/**
 * @brief  初始化从站上下文
 *
 * 只做参数校验、位域快照与缓冲清零；不调用任何 port 函数，因此可以在
 * 外设（UART）就绪之前调用。
 *
 * @param slave  已由应用静态分配的上下文
 * @param config  初始化配置（函数内拷贝字段，不保留指针）
 * @return MODBUS_RTU_OK 成功；ERR_NULL / ERR_PARAM（地址或波特率非法）
 *         / ERR_BUFFER（ADU 缓冲容量小于 ADU_MAX）
 */
int modbus_rtu_init(modbus_rtu_slave_t *slave, const modbus_rtu_config_t *config);

/**
 * @brief  非阻塞轮询（主循环周期调用）
 *
 * 单次调用完成的工作量与波特率无关：取字节 → 判帧（T3.5 静默）→ 校验
 * → 执行 → 就地组响应 → 交给 port 入队。发送未完成不会阻塞本函数，
 * 但期间不会解析新帧（半双工总线上的自回显会被丢弃）。
 *
 * @param slave  已初始化的上下文
 * @param now_us  当前微秒时基（通常直接传 modbus_rtu_port_now_us()）
 * @return MODBUS_RTU_OK 正常；ERR_NULL / ERR_NOT_INIT
 */
int modbus_rtu_poll(modbus_rtu_slave_t *slave, uint32_t now_us);

/**
 * @brief  查询是否仍在发送上一条响应
 * @param slave  已初始化的上下文
 * @return 1 = 发送中；0 = 空闲（未初始化或已发送完毕）
 */
uint8_t modbus_rtu_busy(const modbus_rtu_slave_t *slave);

/**
 * @brief  读取运行状态位图
 * @param slave  已初始化的上下文
 * @param state  输出状态（可为 NULL）
 * @return MODBUS_RTU_OK / ERR_NULL
 */
int modbus_rtu_state(const modbus_rtu_slave_t *slave, struct modbus_rtu_state_bitmap_t *state);

/**
 * @brief  读取诊断计数器
 * @param slave  已初始化的上下文
 * @param counters  输出计数器（可为 NULL）
 * @return MODBUS_RTU_OK / ERR_NULL
 */
int modbus_rtu_counters(const modbus_rtu_slave_t *slave, struct modbus_rtu_counters_bitmap_t *counters);

#ifdef __cplusplus
}
#endif

#endif /* MODBUS_RTU_H */
