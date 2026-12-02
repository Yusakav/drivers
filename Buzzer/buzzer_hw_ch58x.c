/* 蜂鸣器硬件层（CH58X，TMR PWM）。
 * 注意：引脚/定时器通道是按「PA10 = TMR1 PWM」假设的，API 名称按 WCH CH58x SDK 例程写，
 * 未在真机上编译，请对照你的原理图和 SDK 版本核对（改 BUZ_PIN 即可换脚，换定时器需改 TMRx_ 前缀）。 */
#include "CH58x_common.h"
#include "buzzer.h"

#if CLP_F_BUZZER

#ifndef BUZ_PIN
#define BUZ_PIN GPIO_Pin_10                 /* PA10：TMR1 的 PWM 输出脚 */
#endif

void buz_hw_init(void)
{
    GPIOA_ResetBits(BUZ_PIN);               /* 无源蜂鸣器静态必须为低，避免直流电流烧线圈 */
    GPIOA_ModeCfg(BUZ_PIN, GPIO_ModeOut_PP_5mA);
}

void buz_hw_tone(uint16_t hz, uint16_t duty_permille)
{
    if (hz == 0 || duty_permille == 0) {
        TMR1_Disable();
        GPIOA_ResetBits(BUZ_PIN);
        return;
    }
    uint32_t cyc = FREQ_SYS / hz;                                    /* 周期，单位：定时器时钟 */
    uint32_t w   = (uint32_t)(((uint64_t)cyc * duty_permille) / 1000u);
    if (w == 0) w = 1;
    TMR1_PWMCycleCfg(cyc);
    TMR1_PWMInit(High_Level, PWM_Times_1);
    TMR1_PWMActDataWidth(w);
    TMR1_PWMEnable();
    TMR1_Enable();
}

#endif
