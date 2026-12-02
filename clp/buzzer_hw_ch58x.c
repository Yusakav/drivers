/* 蜂鸣器硬件层（CH58X，TMR PWM）。
 * 公共接口在 buzzer.h；本文件只实现 CH58X 的 TMR/GPIO 适配。
 * TMR、GPIO 与重映射沿用 app_buzzer.c 中的 BUZZER_CFG_* 映射。 */
#include "CH58x_common.h"
#include "peripherals_config.h"
#include "buzzer.h"

#if CLP_F_BUZZER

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

#define BUZZER_GPIO_PIN_MASK ((uint32_t)(1u << BUZZER_CFG_GPIO_PIN))

#if (BUZZER_CFG_GPIO_PORT == 1)
#define BUZZER_GPIO_RESET()  GPIOB_ResetBits(BUZZER_GPIO_PIN_MASK)
#define BUZZER_GPIO_MODE()   GPIOB_ModeCfg(BUZZER_GPIO_PIN_MASK, GPIO_ModeOut_PP_5mA)
#else
#define BUZZER_GPIO_RESET()  GPIOA_ResetBits(BUZZER_GPIO_PIN_MASK)
#define BUZZER_GPIO_MODE()   GPIOA_ModeCfg(BUZZER_GPIO_PIN_MASK, GPIO_ModeOut_PP_5mA)
#endif

void buz_hw_init(void)
{
    BUZZER_GPIO_RESET();                    /* 无源蜂鸣器静态必须为低，避免直流电流烧线圈 */
    BUZZER_GPIO_MODE();

#if BUZZER_CFG_PIN_REMAP
    GPIOPinRemap(ENABLE, BUZZER_TMR_REMAP_PIN);
#endif

    BUZZER_TMR_PWMInit(High_Level, PWM_Times_16);
    BUZZER_TMR_PWMDisable();
    BUZZER_TMR_Disable();
}

void buz_hw_tone(uint16_t hz, uint16_t duty_permille)
{
    uint32_t period;
    uint32_t duty;

    if (hz == 0u || duty_permille == 0u) {
        BUZZER_TMR_PWMDisable();
        BUZZER_TMR_Disable();
        BUZZER_GPIO_RESET();
        return;
    }

    period = GetSysClock() / hz;
    if (period < 2u) period = 2u;
    if (period > 0xFFFFu) period = 0xFFFFu; /* 16 位 TMR 周期上限 */

    duty = (period * duty_permille) / 1000u;
    if (duty == 0u) duty = 1u;
    if (duty >= period) duty = period - 1u;

    BUZZER_TMR_Disable();
    BUZZER_TMR_PWMCycleCfg(period);
    BUZZER_TMR_PWMActDataWidth(duty);
    BUZZER_TMR_Enable();
    BUZZER_TMR_PWMEnable();
}

#endif
