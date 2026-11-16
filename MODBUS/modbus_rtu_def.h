/**
* @file modbus_rtu_def.h
* @brief Modbus RTU 从站的位域类型、返回码、异常码与线路视图定义
*
* 所属模块：Modbus RTU 从站驱动（协议定义层）
* 对应实现：modbus_rtu.c / modbus_rtu_crc.c
* 依赖：modbus_rtu_config.h
*
* 内容/覆盖范围：
*   - 返回码 modbus_rtu_status_t 与异常码 modbus_rtu_exception_t 枚举
*   - 线路视图位域：8 字节请求前缀（modbus_rtu_head_t）
*   - 从站过滤位域：地址 + 功能码打包前缀（modbus_rtu_unit_wire_t）
*   - 运行时位域：状态位图、事件位图、诊断计数器位域
*   - 资源表征位域：modbus_rtu_lines_t（编译期占用上界，供空间审计）
*   - 寄存器/位映射位域：modbus_rtu_bit_t / modbus_rtu_reg_t
*
* 使用约定：
*   1. 全部位域使用固定宽度成员，位序在 GCC/Clang 下可预测
*   2. 位图类型的意义是"一次清零 + 一次判空"，不参与协议计算
*   3. modbus_rtu_lines_t 只描述协议栈自身的编译期资源上界，与硬件无关
*/
#ifndef MODBUS_RTU_DEF_H
#define MODBUS_RTU_DEF_H

#include "modbus_rtu_config.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 线路视图与资源表征的位宽（编译期常量，便于上界断言） */
#define MODBUS_RTU_LINES_FRAME_BITS 9U  /**< frame_buf：ADU 字节数上界 511 */
#define MODBUS_RTU_LINES_HEAD_BITS 2U   /**< head_bytes：线路头字节数 0..3 */
#define MODBUS_RTU_LINES_TAIL_BITS 2U   /**< tail_bytes：CRC 字节数 0..3 */
#define MODBUS_RTU_LINES_PDU_BITS 11U   /**< pdu_max：PDU 字节数上界 2047 */
#define MODBUS_RTU_LINES_DRAIN_BITS 20U /**< drain_us：单帧传输时间上界 ≈1s（µs） */
#define MODBUS_RTU_LINES_UNIT_BITS 5U   /**< 快路径：地址低 5 位 */
#define MODBUS_RTU_LINES_MASK_BITS 1U   /**< 快路径：地址高 3 位是否全为 0 */
#define MODBUS_RTU_LINES_FULL_BITS 10U  /**< 快路径：地址高 3 位（0..7） */
#define MODBUS_RTU_LINES_FLAGS_BITS 4U  /**< port 能力标志位宽 */

/* ===== 返回码 ===== */

/** @brief 驱动公共返回码（负值为错误） */
typedef enum
{
    MODBUS_RTU_OK = 0,            /**< 成功 */
    MODBUS_RTU_ERR_NULL = -1,     /**< 入参指针为 NULL */
    MODBUS_RTU_ERR_PARAM = -2,    /**< 入参超出合法范围（地址/数量/波特率） */
    MODBUS_RTU_ERR_NOT_INIT = -3, /**< 未调用 modbus_rtu_init */
    MODBUS_RTU_ERR_BUFFER = -4,   /**< 单元缓冲不足（ADU_CAPACITY 太小） */
} modbus_rtu_status_t;

/** @brief 应用侧读写弱函数返回值：0 = 已受理；正数 = 需要回复的 Modbus 异常码 */
#define MODBUS_RTU_EXC_OK 0

/* ===== 异常码 ===== */

/** @brief Modbus 异常码（0 表示不产生异常响应） */
typedef enum
{
    MODBUS_RTU_EXC_NONE = 0x00,             /**< 无异常 */
    MODBUS_RTU_EXC_ILLEGAL_FUNCTION = 0x01, /**< 非法功能码 */
    MODBUS_RTU_EXC_ILLEGAL_ADDRESS = 0x02,  /**< 非法数据地址（应用未实现该地址） */
    MODBUS_RTU_EXC_ILLEGAL_VALUE = 0x03,    /**< 非法数据值（数量/掩码/量值越界） */
    MODBUS_RTU_EXC_SERVER_FAILURE = 0x04,   /**< 服务器设备故障（应用拒绝执行） */
    MODBUS_RTU_EXC_ACKNOWLEDGE = 0x05,      /**< 已确认，需长时间处理 */
    MODBUS_RTU_EXC_SERVER_BUSY = 0x06,      /**< 服务器忙 */
    MODBUS_RTU_EXC_MEMORY_PARITY = 0x08,    /**< 存储奇偶校验错 */
    MODBUS_RTU_EXC_GATEWAY_PATH = 0x0A,     /**< 网关路径不可用 */
    MODBUS_RTU_EXC_GATEWAY_TARGET = 0x0B,   /**< 网关目标设备无响应 */
} modbus_rtu_exception_t;

/* ===== 功能码 ===== */

/** @brief 支持的功能码 */
enum
{
    MODBUS_RTU_FC_READ_COILS = 0x01,          /**< 读线圈 */
    MODBUS_RTU_FC_READ_DISCRETE = 0x02,       /**< 读离散输入 */
    MODBUS_RTU_FC_READ_HOLDING = 0x03,        /**< 读保持寄存器 */
    MODBUS_RTU_FC_READ_INPUT = 0x04,          /**< 读输入寄存器 */
    MODBUS_RTU_FC_WRITE_COIL = 0x05,          /**< 写单个线圈 */
    MODBUS_RTU_FC_WRITE_REGISTER = 0x06,      /**< 写单个寄存器 */
    MODBUS_RTU_FC_READ_EXCEPTION = 0x07,      /**< 读异常状态（仅串行链路） */
    MODBUS_RTU_FC_DIAGNOSTICS = 0x08,         /**< 诊断（仅串行链路） */
    MODBUS_RTU_FC_WRITE_COILS = 0x0F,         /**< 写多个线圈 */
    MODBUS_RTU_FC_WRITE_REGISTERS = 0x10,     /**< 写多个寄存器 */
    MODBUS_RTU_FC_REPORT_SERVER_ID = 0x11,    /**< 报告服务器 ID */
    MODBUS_RTU_FC_MASK_WRITE_REGISTER = 0x16, /**< 掩码写寄存器 */
};

/** @brief 规范硬约束的数量上限 */
#define MODBUS_RTU_MAX_READ_COILS 0x07D0U  /**< 0x01/0x02 单次最大位数（2000） */
#define MODBUS_RTU_MAX_READ_REGS 0x007DU   /**< 0x03/0x04 单次最大寄存器数（125） */
#define MODBUS_RTU_MAX_WRITE_COILS 0x07B0U /**< 0x0F 单次最大位数（1968） */
#define MODBUS_RTU_MAX_WRITE_REGS 0x007BU  /**< 0x10 单次最大寄存器数（123） */

/** @brief 合法的线圈量值（0x05 请求数据域） */
#define MODBUS_RTU_COIL_OFF 0x0000U /**< 线圈断开 */
#define MODBUS_RTU_COIL_ON 0xFF00U  /**< 线圈闭合 */

/** @brief 诊断子功能码 */
#define MODBUS_RTU_DIAG_RETURN_QUERY_DATA 0x0000U  /**< 回送查询数据 */
#define MODBUS_RTU_DIAG_CLEAR_COUNTERS 0x000AU     /**< 清空计数器 */
#define MODBUS_RTU_DIAG_BUS_MESSAGE 0x000BU        /**< 返回总线消息计数 */
#define MODBUS_RTU_DIAG_BUS_CRC 0x000CU            /**< 返回总线 CRC 错计数 */
#define MODBUS_RTU_DIAG_SERVER_MSG 0x000DU         /**< 返回服务器消息计数 */
#define MODBUS_RTU_DIAG_SERVER_NO_RESPONSE 0x000EU /**< 返回服务器无响应计数 */

/* ===== 线路视图位域 ===== */

/**
 * @brief 8 字节请求前缀的线路视图
 *
 * Modbus 请求的固定前缀为 8 字节（地址 + 功能码 + 两个 16 位参数 + CRC16）。
 * 本类型的字段一律用 MODBUS_RTU_HEAD_* 宏按**字节显式移位**解码：线路是
 * 字节序敏感的，若把 uint16_t 叠到字节数组上，在宿主机（小端）会得到
 * 错误的参数值，因此这里刻意只用字节数组 + 宏，不暴露多字节字段。
 *
 * 位域只用于打包运行时状态（见下方状态位图），不用于线路解码。
 */
typedef union
{
    uint8_t bytes[8]; /**< 原始字节视图（与 ADU 前 8 字节对齐） */
    uint16_t words[4]; /**< 16 位视图（仅用于对齐/尺寸断言） */
} modbus_rtu_head_t;

/** @brief 从线路字节取单元地址 */
#define MODBUS_RTU_HEAD_UNIT_ID(head_) ((uint8_t)((head_)->bytes[0]))

/** @brief 从线路字节取完整功能码 */
#define MODBUS_RTU_HEAD_FUNCTION(head_) ((uint8_t)((head_)->bytes[1]))

/** @brief 从线路字节取 16 位参数（大端） */
#define MODBUS_RTU_HEAD_U16(head_, index_)                                                                             \
    ((uint16_t)(((uint16_t)((head_)->bytes[(index_)]) << 8U) | (uint16_t)((head_)->bytes[(index_) + 1U])))

/** @brief 从线路字节取起始地址（大端，字节 2..3） */
#define MODBUS_RTU_HEAD_START(head_) MODBUS_RTU_HEAD_U16((head_), 2U)

/** @brief 从线路字节取第二参数（大端，字节 4..5） */
#define MODBUS_RTU_HEAD_SECOND(head_) MODBUS_RTU_HEAD_U16((head_), 4U)

/**
 * @brief 从站地址过滤视图（2 字节）
 *
 * 把"地址低 5 位 + 高 3 位"打包：一次 16 位比较即可过滤掉大部分无关帧
 * （地址 0..31 落在快路径），高地址或广播走 unit_full/unit_mask 回退比较。
 * 该值在 init 时算好并被复用为响应头两字节（地址 + 功能码），
 * 因此响应组帧不必重新写头部。
 */
struct modbus_rtu_unit_wire_t
{
    uint16_t unit_id : MODBUS_RTU_LINES_UNIT_BITS;   /**< Bit 0..4：地址低 5 位 */
    uint16_t unit_mask : MODBUS_RTU_LINES_MASK_BITS; /**< Bit 5：1 = 高 3 位非 0，需回退比较 */
    uint16_t unit_full : MODBUS_RTU_LINES_FULL_BITS; /**< Bit 6..15：地址高 3 位（0..7） */
};

/* ===== 运行时位域 ===== */

/** @brief 从站状态位图（16 位；一次清零 + 一次判空） */
struct modbus_rtu_state_bitmap_t
{
    uint16_t busy : 1;            /**< Bit 0：poll 正在处理事务 */
    uint16_t tx_active : 1;       /**< Bit 1：一帧响应已交给 port，等待发送完成 */
    uint16_t tx_pending : 1;      /**< Bit 2：响应已组好，尚未交给 port */
    uint16_t tx_dropped : 1;      /**< Bit 3：port 拒绝受理响应，已丢弃且不重试 */
    uint16_t crc_error : 1;       /**< Bit 4：至少一帧因 CRC 校验失败被丢弃 */
    uint16_t rx_dropped : 1;      /**< Bit 5：至少一帧因超长/缺口被丢弃 */
    uint16_t frame_ok : 1;        /**< Bit 6：【粘滞】曾成功处理过一帧合法请求 */
    uint16_t exception_sent : 1;  /**< Bit 7：【粘滞】曾回复过异常响应 */
    uint16_t broadcast : 1;       /**< Bit 8：当前/最近一帧为广播帧 */
    uint16_t listen_any : 1;      /**< Bit 9：配置为接收任意地址 */
    uint16_t diag_enabled : 1;    /**< Bit 10：诊断与计数器已启用 */
    uint16_t drop_until_gap : 1;  /**< Bit 11：溢帧后丢弃剩余字节，直到出现静默间隔 */
    uint16_t last_exception : 4;  /**< Bit 12..15：最近一次异常码（见 modbus_rtu_exception_t） */
};

/** @brief 事件位图（作为 modbus_rtu_user_event 入参，允许一次多个事件） */
struct modbus_rtu_event_bitmap_t
{
    uint16_t frame_ok : 1;         /**< Bit 0：合法请求已受理并答复 */
    uint16_t crc_error : 1;        /**< Bit 1：CRC 校验失败 */
    uint16_t rx_dropped : 1;       /**< Bit 2：帧超长/收帧缺口，已丢弃 */
    uint16_t tx_dropped : 1;       /**< Bit 3：port 拒绝受理响应 */
    uint16_t broadcast : 1;        /**< Bit 4：广播帧（已执行、不响应） */
    uint16_t unsupported_fc : 1;   /**< Bit 5：收到不支持的功能码 */
    uint16_t exception : 1;        /**< Bit 6：已生成异常响应 */
    uint16_t counters_cleared : 1; /**< Bit 7：诊断计数器被清空 */
    uint16_t reserved : 8;         /**< Bit 8..15：保留 */
};

/** @brief 诊断计数器（存放进位域状态；由 0x08 子功能读取/清空） */
struct modbus_rtu_counters_bitmap_t
{
    uint16_t bus_message : 16;        /**< Bit 0..15：总线消息计数（收到的帧数） */
    uint16_t bus_crc_error : 16;      /**< Bit 16..31：CRC 错帧计数 */
    uint16_t server_message : 16;     /**< Bit 32..47：正确答复的帧计数 */
    uint16_t server_no_response : 16; /**< Bit 48..63：服务器无响应计数 */
};

/**
 * @brief 协议栈资源表征位域（编译期固定值）
 *
 * 把协议栈自身的缓冲与速率假设集中在一个位域结构里：一次赋值即完成
 * "占用报告"，测试据此断言各字段上界，无需读取分散的宏。
 */
struct modbus_rtu_lines_t
{
    uint16_t frame_buf : MODBUS_RTU_LINES_FRAME_BITS;   /**< 单帧缓冲字节数上界 */
    uint16_t head_bytes : MODBUS_RTU_LINES_HEAD_BITS;   /**< 线路头字节数（地址 + 功能码 = 2） */
    uint16_t tail_bytes : MODBUS_RTU_LINES_TAIL_BITS;   /**< 尾部字节数（CRC16 = 2） */
    uint16_t pdu_max : MODBUS_RTU_LINES_PDU_BITS;       /**< PDU 字节数上界 */
    uint32_t drain_us : MODBUS_RTU_LINES_DRAIN_BITS;    /**< 单帧在线上占用的时间（µs） */
    uint16_t unit_bits : MODBUS_RTU_LINES_UNIT_BITS;    /**< 地址快路径位宽 */
    uint16_t port_flags : MODBUS_RTU_LINES_FLAGS_BITS;  /**< port 能力标志（保留） */
};

/* ===== 寄存器 / 位映射 ===== */

/** @brief 位映射（线圈 / 离散输入） */
typedef struct
{
    uint8_t *tx;      /**< 回读位缓冲（主机读取时发送）；每条目 1 位 */
    uint8_t *rx;      /**< 可写位缓冲（线圈写入目标；NULL = 未实现写入） */
    uint16_t tx_bits; /**< tx 缓冲可容纳的位数 */
    uint16_t rx_bits; /**< rx 缓冲可容纳的位数（rx 为 NULL 时忽略） */
} modbus_rtu_bit_t;

/** @brief 寄存器映射（保持 / 输入寄存器） */
typedef struct
{
    uint16_t *tx;      /**< 回读寄存器缓冲（主机读取时发送） */
    uint16_t *rx;      /**< 可写寄存器缓冲（写入目标；NULL = 未实现写入） */
    uint16_t tx_regs;  /**< tx 缓冲可容纳的寄存器数 */
    uint16_t rx_regs;  /**< rx 缓冲可容纳的寄存器数（rx 为 NULL 时忽略） */
} modbus_rtu_reg_t;

#ifdef __cplusplus
}
#endif

#endif /* MODBUS_RTU_DEF_H */
