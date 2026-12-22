#ifndef LTC3780_CTRL_H
#define LTC3780_CTRL_H

#include "charger_config.h"

void  LtcCtrl_Init(TIM_HandleTypeDef *htim_pwm, uint32_t tim_channel);
void  LtcCtrl_Disable(void);
void  LtcCtrl_Enable(void);
void  LtcCtrl_Pause(bool pause); /* PWM'i bozmadan sadece PB0'i kisa sure duraklatir */
bool  LtcCtrl_IsEnabled(void);

/* Cift Kademe (PB8): false = Ust (8.4-29.2V), true = Alt (0.0-15.4V) */
void  LtcCtrl_SetRangeLow(bool low_range);
bool  LtcCtrl_IsRangeLow(void);

/* Acik cevrim PWM ayari (0.0% = tavan, 100.0% = taban) */
void  LtcCtrl_SetPwmPercent(float duty_pct);
float LtcCtrl_GetPwmPercent(void);

/* Hedef voltaja gore ileri besleme (kademeyi otomatik secer, RC filtreyi hazirlar) */
void  LtcCtrl_PresetVoltage(float v_preset, float v_min_clamp, float v_max_clamp);

/* 50 Hz kapali cevrim CC/CV kontrol adimi (otomatik sarsintisiz kademe gecisli) */
void  LtcCtrl_RegulateStep(float v_bat, float i_bat,
                           float v_target, float i_target,
                           float v_min_clamp, float v_max_clamp);

float LtcCtrl_GetCmdVoltage(void);

#endif /* LTC3780_CTRL_H */
