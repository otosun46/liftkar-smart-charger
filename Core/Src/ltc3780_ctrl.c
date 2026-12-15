#include "ltc3780_ctrl.h"

static TIM_HandleTypeDef *s_htim = NULL;
static uint32_t s_channel = TIM_CHANNEL_1;
static bool     s_enabled = false;
static float    s_duty_pct = 100.0f;   /* Guvenli baslangic: %100 = 8.4V */
static float    s_v_cmd = LTC_VOUT_AT_PWM_100;

static float clampf(float x, float lo, float hi)
{
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static void apply_vcmd_to_pwm(float v_cmd)
{
    float span = LTC_VOUT_AT_PWM_0 - LTC_VOUT_AT_PWM_100; /* 29.20 - 8.40 = 20.80V */
    float duty = (LTC_VOUT_AT_PWM_0 - v_cmd) / span;
    duty = clampf(duty, 0.0f, 1.0f);
    LtcCtrl_SetPwmPercent(duty * 100.0f);
}

void LtcCtrl_Init(TIM_HandleTypeDef *htim_pwm, uint32_t tim_channel)
{
    s_htim = htim_pwm;
    s_channel = tim_channel;
    LtcCtrl_Disable();
    LtcCtrl_SetPwmPercent(100.0f);
    if (s_htim != NULL) {
        HAL_TIM_PWM_Start(s_htim, s_channel);
    }
}

void LtcCtrl_Disable(void)
{
    HAL_GPIO_WritePin(CHG_LTC_EN_PORT, CHG_LTC_EN_PIN, GPIO_PIN_RESET);
    s_enabled = false;
    LtcCtrl_SetPwmPercent(100.0f);
    s_v_cmd = LTC_VOUT_AT_PWM_100;
}

void LtcCtrl_Enable(void)
{
    HAL_GPIO_WritePin(CHG_LTC_EN_PORT, CHG_LTC_EN_PIN, GPIO_PIN_SET);
    s_enabled = true;
}

bool LtcCtrl_IsEnabled(void)
{
    return s_enabled;
}

void LtcCtrl_SetPwmPercent(float duty_pct)
{
    s_duty_pct = clampf(duty_pct, 0.0f, 100.0f);
    if (s_htim != NULL) {
        uint32_t ccr = (uint32_t)((s_duty_pct * (float)PWM_TIM_PERIOD) / 100.0f + 0.5f);
        if (ccr > PWM_TIM_PERIOD) {
            ccr = PWM_TIM_PERIOD;
        }
        __HAL_TIM_SET_COMPARE(s_htim, s_channel, ccr);
    }
}

float LtcCtrl_GetPwmPercent(void)
{
    return s_duty_pct;
}

void LtcCtrl_PresetVoltage(float v_preset, float v_min_clamp, float v_max_clamp)
{
    s_v_cmd = clampf(v_preset, v_min_clamp, v_max_clamp);
    apply_vcmd_to_pwm(s_v_cmd);
}

void LtcCtrl_RegulateStep(float v_bat, float i_bat,
                          float v_target, float i_target,
                          float v_min_clamp, float v_max_clamp)
{
    if (!s_enabled) {
        return;
    }

    /* Hata hesabi */
    float err_v = v_target - v_bat;   /* Pozitif = voltaj dusuk, artir */
    float err_i = i_target - i_bat;   /* Pozitif = akim dusuk, artir */

    /* Asimetrik adim kazanci: yukselirken yumusak (+), duserken hizli (-) */
    float dv_v = err_v * 0.14f;
    dv_v = clampf(dv_v, -0.18f, +0.06f);

    float dv_i = err_i * 0.22f;
    dv_i = clampf(dv_i, -0.28f, +0.05f);

    /* Minimum secici (Min-Select): Hem V_target hem I_target asla asilmaz! */
    float dv = (dv_v < dv_i) ? dv_v : dv_i;

    s_v_cmd = clampf(s_v_cmd + dv, v_min_clamp, v_max_clamp);
    apply_vcmd_to_pwm(s_v_cmd);
}

float LtcCtrl_GetCmdVoltage(void)
{
    return s_v_cmd;
}
