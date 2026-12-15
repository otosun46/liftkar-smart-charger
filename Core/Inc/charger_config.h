#ifndef CHARGER_CONFIG_H
#define CHARGER_CONFIG_H

#include "main.h"
#include <stdint.h>
#include <stdbool.h>

/* =========================================================================
 *  Liftkar PT Akilli Arac Sarj Cihazi V2 - Donanim & Coklu Profil Sabitleri
 *  MCU: STM32F411CEU6 (Black Pill, 96 MHz, TIM3 CH1 48 kHz PWM)
 * ========================================================================= */

#define USE_IWDG                    1

/* --- Pin Tanimlari --- */
#define CHG_LTC_EN_PORT             GPIOB
#define CHG_LTC_EN_PIN              GPIO_PIN_0

#define CHG_LED_RED_PORT            GPIOB
#define CHG_LED_RED_PIN             GPIO_PIN_12
#define CHG_LED_YEL_PORT            GPIOB
#define CHG_LED_YEL_PIN             GPIO_PIN_13
#define CHG_LED_GRN_PORT            GPIOB
#define CHG_LED_GRN_PIN             GPIO_PIN_14
#define CHG_LED_SYS_PORT            GPIOC
#define CHG_LED_SYS_PIN             GPIO_PIN_13  /* Active LOW */

#define CHG_BTN_PORT                GPIOA
#define CHG_BTN_PIN                 GPIO_PIN_0   /* Active LOW */

/* --- ADC Kalibrasyon Sabitleri --- */
#define ADC_VDIV_VIN                11.00f
#define ADC_VDIV_VBAT               11.00f

/* INA240A3 (Gain=100 V/V) + 5 mOhm (2x10mOhm paralel) -> 0.500 V/A */
#define INA240_VOLT_PER_AMP         0.500f
#define INA240_DEFAULT_ZERO_V       1.650f
#define R007_SHUNT_OHM              0.007f

/* --- TIM3 PWM -> VOSENSE Kalibrasyonu (Masada olculen gercek degerler) --- */
#define PWM_TIM_PERIOD              1999U        /* 96 MHz / 2000 = 48.0 kHz */
#define LTC_VOUT_AT_PWM_0           29.20f       /* 0% PWM -> 29.20V */
#define LTC_VOUT_AT_PWM_100         8.40f        /* 100% PWM -> 8.40V */

/* --- Arac Modu (CAR) ve Masa/Ev Modu (BENCH) Giris Esikleri --- */
#define CAR_VIN_START_V             13.20f
#define CAR_VIN_STOP_V              12.50f
#define CAR_START_DELAY_MS          15000U
#define CAR_STOP_DELAY_MS           20000U

#define BENCH_VIN_MIN_V             10.80f
#define VIN_OVERVOLT_V              16.50f

/* --- Aku Algilama Voltaj Araliklari --- */
#define BAT12_DETECT_MIN_V          10.00f
#define BAT12_DETECT_MAX_V          15.20f
#define BAT24_DETECT_MIN_V          20.00f
#define BAT24_DETECT_MAX_V          30.00f

/* --- Coklu Aku Profili Tanimlari --- */
typedef enum {
    PROFILE_LIFTKAR_24V = 0,  /* Default: Liftkar PT 2x12V 5.2Ah AGM */
    PROFILE_YUASA_12V35 = 1,  /* GS Yuasa S34B20R 12V 35Ah AGM (Toyota/Lexus Aux) */
    PROFILE_AGM_12V_S   = 2,  /* 12V 5-12Ah Kucuk AGM (UPS / Moto / Tek Liftkar) */
    PROFILE_AGM_24V_L   = 3,  /* 24V 12-20Ah Buyuk AGM (Akulu Sandalye / Scooter) */
    PROFILE_COUNT       = 4
} BatteryProfileId_t;

typedef struct {
    const char *code;         /* BLE kisa kodu */
    uint8_t     nominal_v;    /* 12 veya 24 */
    float       capacity_ah;  /* Nominal kapasite (Ah) */
    float       v_abs;        /* Absorption voltaji (V) */
    float       v_float;      /* Float voltaji (V) */
    float       v_rebulk;     /* Float'tan tekrar Bulk'a donme esigi (V) */
    float       v_ov;         /* Asiri voltaj kesme esigi (V) */
    float       v_min_cmd;    /* Yazilimsal alt voltaj siniri (V) */
    float       v_max_cmd;    /* Yazilimsal sert tavan (V) */
    float       i_default;    /* Onerilen Bulk akimi (A) */
    float       i_tail;       /* Absorption -> Float gecis akimi (A) */
    float       r_good_mohm;  /* %100 saglikli toplam ic direnc (kablo+soket dahil, mOhm) */
    float       r_bad_mohm;   /* %20 saglik (degisim zamani) ic direnc esigi (mOhm) */
    float       v_discharged; /* Sulfat/sahte-dolu kontrolu icin bos baslangic esigi (V) */
} BatteryProfile_t;

/* --- Genel Guvenlik Sinirlari --- */
#define CHG_I_USER_MIN_A            0.30f
#define CHG_I_USER_MAX_A            2.50f
#define CHG_I_OVERCURRENT_A         2.85f
#define CHG_I_REVERSE_FAULT_A      -0.18f
#define CHG_TEMP_DERATE_C           60.0f
#define CHG_TEMP_FAULT_C            75.0f

/* --- Zamanlayicilar --- */
#define ABS_TAIL_CONFIRM_MS         180000U      /* 3 dk tail akim onayi */
#define BULK_TIMEOUT_SEC            36000U       /* 10 saat emniyet (35Ah Yuasa dahil) */
#define ABS_TIMEOUT_SEC             14400U       /* 4 saat Absorption zamanlayicisi */
#define CONTROL_LOOP_PERIOD_MS      20U          /* 50 Hz kapali cevrim CC/CV */
#define TELEMETRY_PERIOD_MS         500U         /* 2 Hz BLE telemetri */

/* --- Dahili Flash Ayar Depolama (STM32F411CEU6 Sector 7: 128 KB) --- */
#define FLASH_STORE_SECTOR          FLASH_SECTOR_7
#define FLASH_STORE_BASE_ADDR       0x08060000U
#define FLASH_STORE_SIZE_BYTES      (128U * 1024U)

const BatteryProfile_t *ChargerConfig_GetProfile(BatteryProfileId_t id);

#endif /* CHARGER_CONFIG_H */
