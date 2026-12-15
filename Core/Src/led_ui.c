#include "led_ui.h"

static bool     s_btn_prev = false;
static uint32_t s_btn_down_ms = 0;
static bool     s_long_handled = false;

static void set_leds(bool red, bool yel, bool grn)
{
    HAL_GPIO_WritePin(CHG_LED_RED_PORT, CHG_LED_RED_PIN, red ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(CHG_LED_YEL_PORT, CHG_LED_YEL_PIN, yel ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(CHG_LED_GRN_PORT, CHG_LED_GRN_PIN, grn ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void LedUi_Init(void)
{
    set_leds(false, false, false);
    /* PC13 Active LOW: acilista sondur */
    HAL_GPIO_WritePin(CHG_LED_SYS_PORT, CHG_LED_SYS_PIN, GPIO_PIN_SET);
}

void LedUi_Update(uint32_t now_ms, const ChargerStatus_t *st)
{
    /* --- 1. Dahili Mavi LED (PC13, Active LOW) Kalp Atisi --- */
    /* CAR modunda yavas (1 sn), BENCH modunda cift kisa yanip sonme */
    bool sys_on = false;
    if (st->mode == CHG_MODE_CAR) {
        sys_on = ((now_ms % 1000U) < 120U);
    } else {
        uint32_t t = now_ms % 1200U;
        sys_on = (t < 80U) || (t >= 180U && t < 260U);
    }
    HAL_GPIO_WritePin(CHG_LED_SYS_PORT, CHG_LED_SYS_PIN,
                      sys_on ? GPIO_PIN_RESET : GPIO_PIN_SET);

    /* --- 2. Harici Kutu Durum LED'leri (PB12 Kirmizi, PB13 Sari, PB14 Yesil) --- */
    bool red = false, yel = false, grn = false;

    switch (st->state) {
    case CHG_STATE_IDLE:
    case CHG_STATE_WAIT_CAR:
        /* Bekleme: Yesil cok kisa nabiz (cihaz hazir) */
        grn = ((now_ms % 2000U) < 100U);
        break;

    case CHG_STATE_DETECT:
    case CHG_STATE_SOFT_START:
    case CHG_STATE_HEALTH_TEST:
        /* Baslatiliyor / R_ic testi: Sari hizli yanip sonme */
        yel = ((now_ms % 250U) < 125U);
        break;

    case CHG_STATE_BULK:
        /* Bulk (CC): Sari 1 Hz yanip sonme */
        yel = ((now_ms % 1000U) < 500U);
        break;

    case CHG_STATE_ABSORPTION:
        /* Absorption (CV): Sari sabit yanar */
        yel = true;
        break;

    case CHG_STATE_FLOAT:
        /* Dolu / Bakim: Yesil sabit yanar */
        grn = true;
        break;

    case CHG_STATE_MANUAL_PWM:
        /* Test modu: Sari + Yesil birlikte yanip soner */
        yel = grn = ((now_ms % 400U) < 200U);
        break;

    case CHG_STATE_FAULT:
        /* Hata: Kirmizi hizli yanip sonme */
        red = ((now_ms % 300U) < 150U);
        break;
    }
    set_leds(red, yel, grn);

    /* --- 3. PA0 KEY Butonu (Kisa bas: Baslat/Durdur/Reset, Uzun bas 2.5sn: CAR/BENCH) --- */
    bool pressed = (HAL_GPIO_ReadPin(CHG_BTN_PORT, CHG_BTN_PIN) == GPIO_PIN_RESET);

    if (pressed && !s_btn_prev) {
        s_btn_down_ms = now_ms;
        s_long_handled = false;
    } else if (pressed && s_btn_prev) {
        if (!s_long_handled && (now_ms - s_btn_down_ms) >= 2500U) {
            s_long_handled = true;
            ChargerFsm_CmdToggleMode();
        }
    } else if (!pressed && s_btn_prev) {
        if (!s_long_handled && (now_ms - s_btn_down_ms) >= 40U) {
            /* Kisa basma: duruma gore Baslat / Durdur / Hata Sifirla */
            if (st->state == CHG_STATE_FAULT) {
                ChargerFsm_CmdResetFault();
            } else if (st->state == CHG_STATE_IDLE || st->state == CHG_STATE_WAIT_CAR) {
                ChargerFsm_CmdStart();
            } else {
                ChargerFsm_CmdStop();
            }
        }
    }
    s_btn_prev = pressed;
}
