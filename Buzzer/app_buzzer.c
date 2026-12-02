/**
 * @file app_buzzer.c
 * @author Yusakav (YusakaVivy@gmail.com)
 * @brief 无源蜂鸣器驱动（TMR 输出 PWM 方波）
 * @version 0.1
 * @date 2026-11-19
 *
 * @copyright Copyright (c) 2026
 *
 */

#include "app_buzzer.h"
#include "peripherals_config.h"
#ifdef CH58xBLE_ROM
#include "CH58xBLE_ROM.h"
#else
#include "CH58xBLE_LIB.h"
#endif

#include "app_buzzer_sounds.h"

/* 音符切换事件 */
#define APP_BUZZER_EVT_STEP            0x0001

/* ==================== TMR 硬件映射 ==================== */

#if (BUZZER_CFG_TMR == 0)

#define BUZZER_TMR_PWMInit(pr, ts)     TMR0_PWMInit(pr, ts)
#define BUZZER_TMR_PWMCycleCfg(cyc)    TMR0_PWMCycleCfg(cyc)
#define BUZZER_TMR_PWMActDataWidth(d)  TMR0_PWMActDataWidth(d)
#define BUZZER_TMR_PWMEnable()         TMR0_PWMEnable()
#define BUZZER_TMR_PWMDisable()        TMR0_PWMDisable()
#define BUZZER_TMR_Enable()            TMR0_Enable()
#define BUZZER_TMR_Disable()           TMR0_Disable()
#define BUZZER_TMR_REMAP_PIN           RB_PIN_TMR0

#elif (BUZZER_CFG_TMR == 1)

#define BUZZER_TMR_PWMInit(pr, ts)     TMR1_PWMInit(pr, ts)
#define BUZZER_TMR_PWMCycleCfg(cyc)    TMR1_PWMCycleCfg(cyc)
#define BUZZER_TMR_PWMActDataWidth(d)  TMR1_PWMActDataWidth(d)
#define BUZZER_TMR_PWMEnable()         TMR1_PWMEnable()
#define BUZZER_TMR_PWMDisable()        TMR1_PWMDisable()
#define BUZZER_TMR_Enable()            TMR1_Enable()
#define BUZZER_TMR_Disable()           TMR1_Disable()
#define BUZZER_TMR_REMAP_PIN           RB_PIN_TMR1

#elif (BUZZER_CFG_TMR == 2)

#define BUZZER_TMR_PWMInit(pr, ts)     TMR2_PWMInit(pr, ts)
#define BUZZER_TMR_PWMCycleCfg(cyc)    TMR2_PWMCycleCfg(cyc)
#define BUZZER_TMR_PWMActDataWidth(d)  TMR2_PWMActDataWidth(d)
#define BUZZER_TMR_PWMEnable()         TMR2_PWMEnable()
#define BUZZER_TMR_PWMDisable()        TMR2_PWMDisable()
#define BUZZER_TMR_Enable()            TMR2_Enable()
#define BUZZER_TMR_Disable()           TMR2_Disable()
#define BUZZER_TMR_REMAP_PIN           RB_PIN_TMR2

#elif (BUZZER_CFG_TMR == 3)

#define BUZZER_TMR_PWMInit(pr, ts)     TMR3_PWMInit(pr, ts)
#define BUZZER_TMR_PWMCycleCfg(cyc)    TMR3_PWMCycleCfg(cyc)
#define BUZZER_TMR_PWMActDataWidth(d)  TMR3_PWMActDataWidth(d)
#define BUZZER_TMR_PWMEnable()         TMR3_PWMEnable()
#define BUZZER_TMR_PWMDisable()        TMR3_PWMDisable()
#define BUZZER_TMR_Enable()            TMR3_Enable()
#define BUZZER_TMR_Disable()           TMR3_Disable()
#define BUZZER_TMR_REMAP_PIN           RB_PIN_TMR3

#else

#error "BUZZER_CFG_TMR must be 0, 1, 2 or 3"

#endif

#define BUZZER_GPIO_PIN_MASK           ((uint32_t)(1u << BUZZER_CFG_GPIO_PIN))


/* ==================== 驱动状态 ==================== */

static tmosTaskID app_buzzer_task_id = INVALID_TASK_ID;

static uint8_t app_buzzer_initialized;
static uint8_t app_buzzer_running;
static uint32_t app_buzzer_frequency;
static uint8_t app_buzzer_duty_percent = BUZZER_CFG_DUTY_PERCENT;

static const app_buzzer_note_t *app_buzzer_notes;
static uint8_t app_buzzer_note_count;
static uint8_t app_buzzer_note_index;
static uint8_t app_buzzer_note_loop;


/* ==================== 内部函数 ==================== */

static uint8_t app_buzzer_frequency_is_valid(uint32_t freq_hz)
{
    return ((freq_hz >= BUZZER_CFG_FREQ_MIN) &&
            (freq_hz <= BUZZER_CFG_FREQ_MAX))
               ? 1u
               : 0u;
}


static void app_buzzer_load_pwm(uint32_t freq_hz)
{
    uint32_t period = GetSysClock() / freq_hz;
    uint32_t duty;

    if (period < 2u)
    {
        period = 2u;
    }

    duty = (period * app_buzzer_duty_percent) / 100u;
    if (duty == 0u)
    {
        duty = 1u;
    }
    if (duty >= period)
    {
        duty = period - 1u;
    }

    /* 修改周期与占空比前需停止计数 */
    BUZZER_TMR_Disable();
    BUZZER_TMR_PWMCycleCfg(period);
    BUZZER_TMR_PWMActDataWidth(duty);
}


static void app_buzzer_output_start(void)
{
    BUZZER_TMR_Enable();
    BUZZER_TMR_PWMEnable();
    app_buzzer_running = 1u;
}


static void app_buzzer_output_stop(void)
{
    BUZZER_TMR_PWMDisable();
    BUZZER_TMR_Disable();
    app_buzzer_running = 0u;
}


static void app_buzzer_cancel_sequence(void)
{
    if (app_buzzer_task_id != INVALID_TASK_ID)
    {
        tmos_stop_task(app_buzzer_task_id, APP_BUZZER_EVT_STEP);
    }

    app_buzzer_notes = 0;
    app_buzzer_note_count = 0u;
    app_buzzer_note_index = 0u;
    app_buzzer_note_loop = 0u;
}


/**
 * @brief 播放序列中的下一个音符
 *
 * 序列为空时关闭输出；循环序列播放结束后回到首音符。
 */
static void app_buzzer_play_next(void)
{
    const app_buzzer_note_t *note;

    if ((app_buzzer_notes == 0) || (app_buzzer_note_count == 0u))
    {
        app_buzzer_output_stop();
        return;
    }

    if (app_buzzer_note_index >= app_buzzer_note_count)
    {
        if (!app_buzzer_note_loop)
        {
            app_buzzer_notes = 0;
            app_buzzer_note_count = 0u;
            app_buzzer_note_index = 0u;
            app_buzzer_output_stop();
            return;
        }

        app_buzzer_note_index = 0u;
    }

    note = &app_buzzer_notes[app_buzzer_note_index];
    app_buzzer_note_index++;

    if ((note->freq_hz != 0u) &&
        app_buzzer_frequency_is_valid(note->freq_hz))
    {
        app_buzzer_output_stop();
        app_buzzer_frequency = note->freq_hz;
        app_buzzer_load_pwm(note->freq_hz);
        app_buzzer_output_start();
    }
    else
    {
        /* 0 或非法频率表示静音间隔 */
        app_buzzer_output_stop();
    }

    if ((note->duration_ms > 0u) &&
        (app_buzzer_task_id != INVALID_TASK_ID))
    {
        tmos_start_task(app_buzzer_task_id,
                        APP_BUZZER_EVT_STEP,
                        MS1_TO_SYSTEM_TIME(note->duration_ms));
    }
}


static tmosEvents app_buzzer_process_event(tmosTaskID task_id,
                                           tmosEvents events)
{
    (void)task_id;

    if (events & APP_BUZZER_EVT_STEP)
    {
        app_buzzer_play_next();
        return (events ^ APP_BUZZER_EVT_STEP);
    }

    return 0;
}


/* ==================== 对外接口 ==================== */

/**
 * @brief 初始化蜂鸣器
 *
 * 按 config/peripherals_config.h 中的 BUZZER_CFG_* 配置
 * 初始化 TMR PWM 输出与对应 GPIO，初始化完成后保持关闭。
 */
void app_buzzer_init(void)
{
    app_buzzer_task_id = TMOS_ProcessEventRegister(app_buzzer_process_event);

    app_buzzer_notes = 0;
    app_buzzer_note_count = 0u;
    app_buzzer_note_index = 0u;
    app_buzzer_note_loop = 0u;
    app_buzzer_running = 0u;
    app_buzzer_frequency = BUZZER_CFG_DEFAULT_FREQ;


#if (BUZZER_CFG_GPIO_PORT == 1)
    GPIOB_ResetBits(BUZZER_GPIO_PIN_MASK);
    GPIOB_ModeCfg(BUZZER_GPIO_PIN_MASK, GPIO_ModeOut_PP_5mA);
#else
    GPIOB_ResetBits(BUZZER_GPIO_PIN_MASK);
    GPIOA_ModeCfg(BUZZER_GPIO_PIN_MASK, GPIO_ModeOut_PP_5mA);
#endif

#if (BUZZER_CFG_PIN_REMAP != 0)
    GPIOPinRemap(ENABLE, BUZZER_TMR_REMAP_PIN);
#endif
    BUZZER_TMR_PWMInit(High_Level, PWM_Times_16);
    BUZZER_TMR_PWMDisable();
    BUZZER_TMR_Disable();

    app_buzzer_load_pwm(BUZZER_CFG_DEFAULT_FREQ);

    app_buzzer_initialized = 1u;
}

/**
 * @brief 设置蜂鸣器驱动频率
 *
 * 蜂鸣器正在发声时会立即切换到新频率，占空比由
 * BUZZER_CFG_DUTY_PERCENT 决定。
 *
 * @param freq_hz 驱动频率，单位 Hz
 * @return app_buzzer_status_t 状态码
 */
app_buzzer_status_t app_buzzer_set_frequency(uint32_t freq_hz)
{
    uint8_t was_running;

    if (!app_buzzer_initialized)
    {
        return APP_BUZZER_ERROR_NOT_INITIALIZED;
    }

    if (!app_buzzer_frequency_is_valid(freq_hz))
    {
        return APP_BUZZER_ERROR_RANGE;
    }

    was_running = app_buzzer_running;

    if (was_running)
    {
        app_buzzer_output_stop();
    }

    app_buzzer_frequency = freq_hz;
    app_buzzer_load_pwm(freq_hz);

    if (was_running)
    {
        app_buzzer_output_start();
    }

    return APP_BUZZER_OK;
}

/**
 * @brief 启动持续发声
 *
 * 会先终止正在播放的音效序列，再按指定频率持续输出。
 *
 * @param freq_hz 驱动频率，单位 Hz
 * @return app_buzzer_status_t 状态码
 */
app_buzzer_status_t app_buzzer_on(uint32_t freq_hz)
{
    if (!app_buzzer_initialized)
    {
        return APP_BUZZER_ERROR_NOT_INITIALIZED;
    }

    if (!app_buzzer_frequency_is_valid(freq_hz))
    {
        return APP_BUZZER_ERROR_RANGE;
    }

    app_buzzer_cancel_sequence();
    app_buzzer_output_stop();

    app_buzzer_frequency = freq_hz;
    app_buzzer_load_pwm(freq_hz);
    app_buzzer_output_start();

    return APP_BUZZER_OK;
}

/**
 * @brief 关闭蜂鸣器并终止音效播放
 */
void app_buzzer_off(void)
{
    if (!app_buzzer_initialized)
    {
        return;
    }

    app_buzzer_cancel_sequence();
    app_buzzer_output_stop();
}

/**
 * @brief 鸣叫指定时长（非阻塞）
 *
 * 会先终止正在播放的音效序列，时长为 0 时直接关闭输出。
 *
 * @param freq_hz 驱动频率，单位 Hz
 * @param duration_ms 鸣叫时长，单位 ms
 * @return app_buzzer_status_t 状态码
 */
app_buzzer_status_t app_buzzer_beep(uint32_t freq_hz,
                                    uint16_t duration_ms)
{
    app_buzzer_status_t status = app_buzzer_on(freq_hz);

    if (status != APP_BUZZER_OK)
    {
        return status;
    }

    if (duration_ms == 0u)
    {
        app_buzzer_off();
        return APP_BUZZER_OK;
    }

    if (app_buzzer_task_id == INVALID_TASK_ID)
    {
        return APP_BUZZER_ERROR_NOT_INITIALIZED;
    }

    tmos_start_task(app_buzzer_task_id,
                    APP_BUZZER_EVT_STEP,
                    MS1_TO_SYSTEM_TIME(duration_ms));

    return APP_BUZZER_OK;
}


/**
 * @brief 播放内置提示音（非阻塞）
 *
 * @param sound 提示音类型
 * @return app_buzzer_status_t 状态码
 */
app_buzzer_status_t app_buzzer_play(app_buzzer_sound_id_t sound)
{
    const app_buzzer_sound_cfg_t *cfg;

    if (!app_buzzer_initialized)
    {
        return APP_BUZZER_ERROR_NOT_INITIALIZED;
    }

    if ((uint8_t)sound >= (uint8_t)APP_BUZZER_SOUND_COUNT)
    {
        return APP_BUZZER_ERROR_ARGUMENT;
    }

    cfg = &g_app_buzzer_sound_table[(uint8_t)sound];

    return app_buzzer_play_notes(cfg->notes, cfg->note_count, cfg->loop);
}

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
                                          uint8_t loop)
{
    if (!app_buzzer_initialized)
    {
        return APP_BUZZER_ERROR_NOT_INITIALIZED;
    }

    if ((notes == 0) || (count == 0u))
    {
        return APP_BUZZER_ERROR_ARGUMENT;
    }

    if (app_buzzer_task_id == INVALID_TASK_ID)
    {
        return APP_BUZZER_ERROR_NOT_INITIALIZED;
    }

    app_buzzer_cancel_sequence();
    app_buzzer_output_stop();

    app_buzzer_notes = notes;
    app_buzzer_note_count = count;
    app_buzzer_note_index = 0u;
    app_buzzer_note_loop = loop ? 1u : 0u;

    app_buzzer_play_next();

    return APP_BUZZER_OK;
}

/**
 * @brief 获取蜂鸣器当前发声状态
 *
 * @return uint8_t 1 表示正在发声，0 表示已关闭
 */
uint8_t app_buzzer_is_on(void)
{
    return app_buzzer_running;
}

/**
 * @brief 设置输出占空比（音量）
 */
void app_buzzer_set_volume(uint8_t percent)
{
    if (percent > 100u)
    {
        percent = 100u;
    }

    app_buzzer_duty_percent = percent;

    if (!app_buzzer_initialized)
    {
        return;
    }

    if (app_buzzer_running)
    {
        app_buzzer_output_stop();
        app_buzzer_load_pwm(app_buzzer_frequency);
        app_buzzer_output_start();
    }
    else
    {
        app_buzzer_load_pwm(app_buzzer_frequency);
    }
}

/**
 * @brief 查询是否正在播放音符序列
 */
uint8_t app_buzzer_is_playing(void)
{
    return (app_buzzer_notes != 0) ? 1u : 0u;
}