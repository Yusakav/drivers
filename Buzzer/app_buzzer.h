/**
 * @file app_buzzer.h
 * @author Yusakav (YusakaVivy@gmail.com)
 * @brief 无源蜂鸣器驱动（TMR 输出 PWM 方波）
 * @version 0.1
 * @date 2026-11-19
 *
 * @copyright Copyright (c) 2026
 *
 * TMR 与引脚由 config/peripherals_config.h 中的 BUZZER_CFG_* 配置。
 */

#ifndef APP_BUZZER_H
#define APP_BUZZER_H

#include "CH58x_common.h"

#ifdef __cplusplus
extern "C" {
#endif

// #include "app_buzzer_sounds.h"

/* ==================== 蜂鸣器状态 ==================== */

/**
 * @brief 蜂鸣器操作状态
 */
typedef enum
{
    APP_BUZZER_OK = 0,                  /* 操作成功 */
    APP_BUZZER_ERROR_ARGUMENT,          /* 参数错误 */
    APP_BUZZER_ERROR_RANGE,             /* 参数超出范围 */
    APP_BUZZER_ERROR_NOT_INITIALIZED    /* 蜂鸣器未初始化 */
} app_buzzer_status_t;


/* ==================== 蜂鸣器接口 ==================== */

/**
 * @brief 初始化蜂鸣器
 *
 * 按 config/peripherals_config.h 中的 BUZZER_CFG_* 配置
 * 初始化 TMR PWM 输出与对应 GPIO，初始化完成后保持关闭。
 */
void app_buzzer_init(void);


/**
 * @brief 设置蜂鸣器驱动频率
 *
 * 蜂鸣器正在发声时会立即切换到新频率，占空比由
 * BUZZER_CFG_DUTY_PERCENT 决定。
 *
 * @param freq_hz 驱动频率，单位 Hz
 * @return app_buzzer_status_t 状态码
 */
app_buzzer_status_t app_buzzer_set_frequency(uint32_t freq_hz);


/**
 * @brief 启动持续发声
 *
 * 会先终止正在播放的音效序列，再按指定频率持续输出。
 *
 * @param freq_hz 驱动频率，单位 Hz
 * @return app_buzzer_status_t 状态码
 */
app_buzzer_status_t app_buzzer_on(uint32_t freq_hz);


/**
 * @brief 关闭蜂鸣器并终止音效播放
 */
void app_buzzer_off(void);


/**
 * @brief 鸣叫指定时长（非阻塞）
 *
 * 会先终止正在播放的音效序列，时长为 0 时直接关闭输出。
 *
 * @param freq_hz 驱动频率，单位 Hz
 * @param duration_ms 鸣叫时长，单位 ms
 * @return app_buzzer_status_t 状态码
 */
app_buzzer_status_t app_buzzer_beep(uint32_t freq_hz, uint16_t duration_ms);


/**
 * @brief 播放内置提示音（非阻塞）
 *
 * @param sound 提示音类型
 * @return app_buzzer_status_t 状态码
 */
app_buzzer_status_t app_buzzer_play(app_buzzer_sound_id_t sound);


/**
 * @brief 播放自定义音符序列（非阻塞）
 *
 * 播放期间调用 app_buzzer_off() 可立即停止。
 *
 * @param notes 音符数组
 * @param count 音符数量
 * @param loop 非 0 表示循环播放，直到调用 app_buzzer_off()
 * @return app_buzzer_status_t 状态码
 */
app_buzzer_status_t app_buzzer_play_notes(const app_buzzer_note_t *notes,
                                          uint8_t count,
                                          uint8_t loop);


/**
 * @brief 获取蜂鸣器当前发声状态
 *
 * @return uint8_t 1 表示正在发声，0 表示已关闭
 */
uint8_t app_buzzer_is_on(void);


/**
 * @brief 设置输出占空比（音量）
 *
 * 运行时改变 PWM 占空比，0~100%。正在发声时立即生效。
 *
 * @param percent 占空比百分比 0 ~ 100
 */
void app_buzzer_set_volume(uint8_t percent);


/**
 * @brief 查询是否正在播放音符序列
 *
 * 与 app_buzzer_is_on() 不同：静音间隔（freq=0）期间序列仍在进行，
 * 本函数返回 1，用于判断序列是否真正结束。
 *
 * @return uint8_t 1 表示序列未结束，0 表示空闲
 */
uint8_t app_buzzer_is_playing(void);


#ifdef __cplusplus
}
#endif

#endif /* APP_BUZZER_H */
