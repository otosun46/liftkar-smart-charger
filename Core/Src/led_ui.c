#include "led_ui.h"

static bool     s_btn_prev = false;
static uint32_t s_btn_down_ms = 0;
static bool     s_long_handled = false;
static bool     s_pin_reset_handled = false;

/* Non-blocking buzzer durum degiskenleri */
static BuzzerEvent_t s_buzz_ev = BUZZ_NONE;
static uint32_t      s_buzz_start_ms = 0U;

static void set_leds(bool red, bool yel, bool grn)
{
    HAL_GPIO_WritePin(CHG_LED_RED_PORT, CHG_LED_RED_PIN, red ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(CHG_LED_YEL_PORT, CHG_LED_YEL_PIN, yel ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(CHG_LED_GRN_PORT, CHG_LED_GRN_PIN, grn ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void set_buzzer(bool on)
{
    HAL_GPIO_WritePin(CHG_BUZZER_PORT, CHG_BUZZER_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void LedUi_Init(void)
{
    /* PB9 (Buzzer) ve PB15 (LED Ortak Katot GND) CubeMX .ioc degistirmeden garantili yapilandir */
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOB_CLK_ENABLE();
    gpio.Pin   = CHG_BUZZER_PIN | CHG_LED_GND_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* PB15 kalici LOW: PB12-15 uzerine 4'lu LED soketi dogrudan takilabilir */
    HAL_GPIO_WritePin(CHG_LED_GND_PORT, CHG_LED_GND_PIN, GPIO_PIN_RESET);

    set_leds(false, false, false);
    set_buzzer(false);
    /* PC13 Active LOW: acilista sondur */
    HAL_GPIO_WritePin(CHG_LED_SYS_PORT, CHG_LED_SYS_PIN, GPIO_PIN_SET);
    s_buzz_ev = BUZZ_NONE;
}

void LedUi_Beep(BuzzerEvent_t ev)
{
    if (ev == BUZZ_NONE) {
        return;
    }
    s_buzz_ev = ev;
    s_buzz_start_ms = HAL_GetTick();
}

static void update_buzzer(uint32_t now_ms, bool muted)
{
    if (muted || s_buzz_ev == BUZZ_NONE) {
        set_buzzer(false);
        if (muted) {
            s_buzz_ev = BUZZ_NONE;
        }
        return;
    }

    uint32_t dt = now_ms - s_buzz_start_ms;
    bool on = false;

    switch (s_buzz_ev) {
    case BUZZ_BOOT:
        if (dt < 70U) on = true;
        else s_buzz_ev = BUZZ_NONE;
        break;

    case BUZZ_OK:
        if (dt < 90U) on = true;
        else s_buzz_ev = BUZZ_NONE;
        break;

    case BUZZ_DONE:
        if (dt < 100U) on = true;
        else if (dt < 200U) on = false;
        else if (dt < 360U) on = true;
        else s_buzz_ev = BUZZ_NONE;
        break;

    case BUZZ_FAULT:
        if (dt < 180U) on = true;
        else if (dt < 300U) on = false;
        else if (dt < 480U) on = true;
        else if (dt < 600U) on = false;
        else if (dt < 800U) on = true;
        else s_buzz_ev = BUZZ_NONE;
        break;

    default:
        s_buzz_ev = BUZZ_NONE;
        break;
    }

    set_buzzer(on);
}

void LedUi_Update(uint32_t now_ms, const ChargerStatus_t *st)
{
    /* --- 1. Buzzer Guncelleme (PB15) --- */
    update_buzzer(now_ms, st->buzzer_mute);

    /* --- 2. Dahili Mavi LED (PC13, Active LOW) Kalp Atisi --- */
    /* CAR: 1 nabiz, BENCH: 2 nabiz, TRANSIT: 3 nabiz */
    bool sys_on = false;
    uint32_t t = now_ms % 1400U;
    if (st->mode == CHG_MODE_CAR) {
        sys_on = (t < 110U);
    } else if (st->mode == CHG_MODE_TRANSIT) {
        sys_on = (t < 75U) || (t >= 165U && t < 240U) || (t >= 330U && t < 405U);
    } else {
        sys_on = (t < 80U) || (t >= 180U && t < 260U);
    }
    HAL_GPIO_WritePin(CHG_LED_SYS_PORT, CHG_LED_SYS_PIN,
                      sys_on ? GPIO_PIN_RESET : GPIO_PIN_SET);

    /* --- 3. Harici Kutu Durum LED'leri (PB12 Kirmizi, PB13 Sari, PB14 Yesil) --- */
    bool red = false, yel = false, grn = false;

    switch (st->state) {
    case CHG_STATE_IDLE:
    case CHG_STATE_WAIT_CAR:
        /* Bekleme: Yesil tek kisa nabiz (cihaz hazir) */
        grn = ((now_ms % 2000U) < 100U);
        break;

    case CHG_STATE_WAIT_BAT:
        /* Arac enerjili, fis 0V guvenli, aku bekleniyor: Yesil cift kisa nabiz */
        {
            uint32_t bt = now_ms % 2000U;
            grn = (bt < 90U) || (bt >= 200U && bt < 290U);
        }
        break;

    case CHG_STATE_DETECT:
    case CHG_STATE_SOFT_START:
    case CHG_STATE_HEALTH_TEST:
    case CHG_STATE_CAL_CABLE:
        /* Baslatiliyor / R_ic / Kablo kalibrasyonu: Sari hizli */
        yel = ((now_ms % 250U) < 125U);
        break;

    case CHG_STATE_WAKEUP:
        /* Aku uyandirma: Kirmizi/Sari sirali yavas */
        if ((now_ms % 800U) < 400U) yel = true;
        else red = true;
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
        /* Dolu / Tampon (AGM): Yesil sabit yanar */
        grn = true;
        break;

    case CHG_STATE_DONE:
        /* Tam Dolu / Kesildi (Lityum): Yesil uzun yanip kisa soner */
        grn = ((now_ms % 2000U) < 1600U);
        break;

    case CHG_STATE_PSU:
        /* Laboratuvar Guc Kaynagi: Sari + Yesil sabit */
        yel = true;
        grn = true;
        break;

    case CHG_STATE_MANUAL_PWM:
        /* Test modu: Sari + Yesil hizli yanip soner */
        yel = grn = ((now_ms % 400U) < 200U);
        break;

    case CHG_STATE_FAULT:
        /* Hata: Kirmizi hizli yanip sonme */
        red = ((now_ms % 300U) < 150U);
        break;
    }
    set_leds(red, yel, grn);

    /* --- 4. PA0 KEY Butonu (Kisa: Baslat/Durdur/Reset, 2.5sn: Mod, 8sn: PIN -> 2424) --- */
    bool pressed = (HAL_GPIO_ReadPin(CHG_BTN_PORT, CHG_BTN_PIN) == GPIO_PIN_RESET);

    if (pressed && !s_btn_prev) {
        s_btn_down_ms = now_ms;
        s_long_handled = false;
        s_pin_reset_handled = false;
    } else if (pressed && s_btn_prev) {
        if (!s_long_handled && (now_ms - s_btn_down_ms) >= 2500U) {
            s_long_handled = true;
            ChargerFsm_CmdToggleMode();
            LedUi_Beep(BUZZ_OK);
        }
        if (!s_pin_reset_handled && (now_ms - s_btn_down_ms) >= 8000U) {
            s_pin_reset_handled = true;
            ChargerFsm_CmdSetBlePin(BLE_DEFAULT_PIN);
            LedUi_Beep(BUZZ_DONE);
        }
    } else if (!pressed && s_btn_prev) {
        if (!s_long_handled && (now_ms - s_btn_down_ms) >= 40U) {
            if (st->state == CHG_STATE_FAULT) {
                ChargerFsm_CmdResetFault();
            } else if (st->state == CHG_STATE_IDLE || st->state == CHG_STATE_WAIT_CAR ||
                       st->state == CHG_STATE_WAIT_BAT || st->state == CHG_STATE_DONE) {
                ChargerFsm_CmdStart();
            } else {
                ChargerFsm_CmdStop();
            }
        }
    }
    s_btn_prev = pressed;
}
