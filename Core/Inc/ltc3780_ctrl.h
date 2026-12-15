#ifndef LTC3780_CTRL_H
#define LTC3780_CTRL_H

#include "charger_config.h"

void  LtcCtrl_Init(TIM_HandleTypeDef *htim_pwm, uint32_t tim_channel);
void  LtcCtrl_Disable(void);
void  LtcCtrl_Enable(void);
bool  LtcCtrl_IsEnabled(void);

/* Acik cevrim PWM ayari (0.0% = 29.2V, 100.0% = 8.4V) */
void  LtcCtrl_SetPwmPercent(float duty_pct);
float LtcCtrl_GetPwmPercent(void);

/* Hedef voltaja gore ileri besleme (Soft-start oncesi RC filtreyi hazirlar) */
void  LtcCtrl_PresetVoltage(float v_preset, float v_min_clamp, float v_max_clamp);

/* 50 Hz kapali cevrim CC/CV kontrol adimi */
void  LtcCtrl_RegulateStep(float v_bat, float i_bat,
                           float v_target, float i_target,
                           float v_min_clamp, float v_max_clamp);

float LtcCtrl_GetCmdVoltage(void);

#endif /* LTC3780_CTRL_H */
