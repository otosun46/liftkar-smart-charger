#ifndef CHARGER_CONFIG_H
#define CHARGER_CONFIG_H

#include "main.h"
#include <stdint.h>
#include <stdbool.h>

/* =========================================================================
 *  Liftkar PT Akilli Arac Sarj Cihazi V3 - Donanim & Coklu Profil Sabitleri
 *  MCU: STM32F411CEU6 (Black Pill, 96 MHz)
 *  PWM: TIM3 CH2 (PB5, 48.0 kHz) + PB8 Dual-Range (1.0V - 29.2V)
 *  SPI1: PA4(CS)/PA5/PA6/PA7 Onboard W25Qxx Flash
 *  NTC: PB1 (ADC1_IN9, 10k pull-up + 10k NTC B=3950)
 * ========================================================================= */

#define USE_IWDG                    1

/* --- Pin Tanimlari (CubeMX main.h etiketleri ile birebir uyumlu) --- */
#define CHG_LTC_EN_PORT             GPIOB
#define CHG_LTC_EN_PIN              GPIO_PIN_0

#define CHG_RANGE_LOW_PORT          GPIOB
#define CHG_RANGE_LOW_PIN           GPIO_PIN_8   /* HIGH = Alt Kademe (0.8V-15.4V) */

#define CHG_LED_GRN_PORT            GPIOB
#define CHG_LED_GRN_PIN             GPIO_PIN_12
#define CHG_LED_YEL_PORT            GPIOB
#define CHG_LED_YEL_PIN             GPIO_PIN_13
#define CHG_LED_RED_PORT            GPIOB
#define CHG_LED_RED_PIN             GPIO_PIN_14
#define CHG_LED_GND_PORT            GPIOB
#define CHG_LED_GND_PIN             GPIO_PIN_15  /* 4'lu LED soketi icin sabit LOW ortak katot */
#define CHG_BUZZER_PORT             GPIOB
#define CHG_BUZZER_PIN              GPIO_PIN_9   /* Aktif Buzzer (HIGH = Ses, PB9) */

#define CHG_LED_SYS_PORT            GPIOC
#define CHG_LED_SYS_PIN             GPIO_PIN_13  /* Active LOW */

#define CHG_BTN_PORT                GPIOA
#define CHG_BTN_PIN                 GPIO_PIN_0   /* Active LOW (Pull-Up) */

#define CHG_IGN_PORT                GPIOA
#define CHG_IGN_PIN                 GPIO_PIN_8   /* Active HIGH (Pull-Down, Opsiyonel Kontak) */

#define CHG_FLASH_CS_PORT           GPIOA
#define CHG_FLASH_CS_PIN            GPIO_PIN_4   /* SPI1 Flash Chip Select (Active LOW) */

#define CHG_PWM_TIM_CHANNEL         TIM_CHANNEL_2 /* PB5 = TIM3_CH2 */

/* --- ADC Kalibrasyon Sabitleri --- */
#define ADC_VDIV_VIN                11.00f       /* 10k / 1k + 1k */
#define ADC_VDIV_VBAT               11.00f       /* 10k / 1k + 1k */

/* INA240A3 (Gain=100 V/V) + 5 mOhm (2x10mOhm paralel) -> 0.500 V/A */
#define INA240_VOLT_PER_AMP         0.500f
#define INA240_DEFAULT_ZERO_V       1.650f
#define R007_SHUNT_OHM              0.007f
#define DEFAULT_CABLE_MOHM          20U          /* PureLink 1.5mm2 olculen varsayilan */

/* --- NTC Ortam Sicaklik Sensoru (PB1 = ADC_CHANNEL_9) --- */
/* 3.3V -> 10k -> PB1 (+100nF->GND) -> 10k NTC (B=3950) -> GND */
#define NTC_PULLUP_OHM              10000.0f
#define NTC_R25_OHM                 10000.0f
#define NTC_BETA                    3950.0f
#define NTC_FALLBACK_TEMP_C         25.0f

/* Lead-Acid sicaklik kompanzasyonu (-3.0 mV / C / hucre) */
#define AGM_TEMP_COMP_MV_CELL       -3.0f
/* Lityum soguk sarj kilidi (0 C alti lityum kaplama korumasi, +2 C guvenlik payi) */
#define LITHIUM_MIN_CHARGE_TEMP_C   2.0f

/* --- TIM3 PWM -> VOSENSE Cift Kademeli Kalibrasyon --- */
#define PWM_TIM_PERIOD              1999U        /* 96 MHz / 2000 = 48.0 kHz */
/* Ust Kademe (PB8 = LOW, 390k R_VFB): 0% -> 30.00V, 100% -> 8.70V (span = 21.30V) */
#define LTC_VOUT_AT_PWM_0           30.00f
#define LTC_VOUT_AT_PWM_100         8.70f
/* Alt Kademe (PB8 = HIGH, 1N4148 + 51k): ~13.75V asagi kaydirma */
#define LTC_LOW_RANGE_SHIFT_V       13.75f
#define LTC_LOW_VOUT_AT_PWM_0       (LTC_VOUT_AT_PWM_0 - LTC_LOW_RANGE_SHIFT_V) /* 16.25V */
/* Ic komut alt siniri -5.0V: Alt kademede PWM'in %74'te takilmayip %100'e (0.00V) inebilmesi icin! */
#define LTC_LOW_VOUT_MIN_V         -5.00f
/* Otomatik kademe gecis histerezisi */
#define LTC_RANGE_SWITCH_TO_LOW_V   9.50f
#define LTC_RANGE_SWITCH_TO_HIGH_V  14.50f

/* --- Giris Voltaj Mod Esikleri (BENCH / CAR / TRANSIT) --- */
#define CAR_VIN_START_V             13.20f
#define CAR_VIN_STOP_V              12.50f
#define CAR_START_DELAY_MS          15000U
#define CAR_STOP_DELAY_MS           20000U

/* 2025 Ford Transit Akilli Alternator Modu */
#define TRANSIT_VIN_FAST_START_V    13.20f       /* Frenleme/alternator darbesi hizli baslatma */
#define TRANSIT_FAST_START_MS       3000U        /* 3 sn >13.2V gorulunce hemen basla */
#define TRANSIT_VIN_STEADY_START_V  12.30f       /* Priz canli kalirsa (Transit BMS acik) */
#define TRANSIT_STEADY_START_MS     15000U       /* 15 sn >=12.3V sabit kalirsa basla */
#define TRANSIT_VIN_PULSE_V         13.10f       /* Alternator darbesi gorulme esigi */
#define TRANSIT_VIN_LOW_CRUISE_V    12.20f       /* Bu seviyenin altinda 10dk kalirsa dur */
#define TRANSIT_VIN_HARD_STOP_V     11.90f       /* Arac akusu alt koruma siniri */
#define TRANSIT_LOW_STOP_MS         15000U       /* <11.9V 15 sn surerse dur */
#define TRANSIT_LOW_CRUISE_MS       600000U      /* <12.2V (darbesiz) 10 dk surerse dur */

/* Akim tetikli, voltaj teyitli fis cekilme algilama */
#define PLUG_CHECK_I_TRIG_A         0.015f       /* <15 mA dusunce fis cekilmis olabilir */
#define PLUG_CHECK_DELAY_MS         3000U        /* Ilk teyit icin 3 sn bekle */
#define PLUG_CHECK_RECHECK_MS       30000U       /* Float'ta akim <15mA ise 30 sn'de bir teyit */
#define PLUG_CHECK_PROBE_MS         200U         /* 200 ms PB0 duraklatip PA2 voltaj teyidi */
#define WAIT_BAT_PLUG_DEBOUNCE_MS   2000U        /* Fis geri takilinca 2 sn oturma onayi */

#define BENCH_VIN_MIN_V             10.80f
#define VIN_OVERVOLT_V              16.50f

/* --- Aku Algilama Voltaj Araliklari (Standart 12V / 24V) --- */
#define BAT12_DETECT_MIN_V          10.00f
#define BAT12_DETECT_MAX_V          15.20f
#define BAT24_DETECT_MIN_V          20.00f
#define BAT24_DETECT_MAX_V          30.00f

/* --- Kimya ve Coklu Aku Profili Tanimlari --- */
typedef enum {
    CHEM_LEAD_ACID = 0,       /* AGM / Jel / Sulu (Sicaklik komp. + Float) */
    CHEM_LITHIUM   = 1        /* LiFePO4 / Li-Ion (<2C soguk kilit + 0V Float -> DONE) */
} BatteryChem_t;

typedef enum {
    PROFILE_LIFTKAR_24V = 0,  /* Default: Liftkar PT 2x12V 5.2Ah AGM */
    PROFILE_YUASA_12V35 = 1,  /* GS Yuasa S34B20R 12V 35Ah AGM (Toyota/Lexus Aux) */
    PROFILE_AGM_12V_S   = 2,  /* 12V 5-12Ah Kucuk AGM (UPS / Moto / Tek Liftkar) */
    PROFILE_AGM_24V_L   = 3,  /* 24V 12-20Ah Buyuk AGM (Akulu Sandalye / Scooter) */
    PROFILE_CUSTOM_1    = 4,  /* Kullanici Profili 1 (Varsayilan: LiFePO4 4S 12.8V) */
    PROFILE_CUSTOM_2    = 5,  /* Kullanici Profili 2 (Varsayilan: Li-Ion 7S 25.9V) */
    PROFILE_COUNT       = 6
} BatteryProfileId_t;

typedef struct {
    const char   *code;         /* BLE kisa kodu */
    BatteryChem_t chemistry;    /* CHEM_LEAD_ACID veya CHEM_LITHIUM */
    uint8_t       nominal_v;    /* 12 veya 24 (referans sinifi) */
    float         capacity_ah;  /* Nominal kapasite (Ah) */
    float         v_abs;        /* Absorption / CV voltaji (V @ 25C) */
    float         v_float;      /* Float voltaji (V); 0.0f = Lityum tam kesme (DONE) */
    float         v_rebulk;     /* Float'tan tekrar Bulk'a donme esigi (V) */
    float         v_ov;         /* Asiri voltaj kesme esigi (V) */
    float         v_min_det;    /* Profil bazli alt algilama esigi (V) */
    float         v_min_cmd;    /* Yazilimsal alt voltaj siniri (V) */
    float         v_max_cmd;    /* Yazilimsal sert tavan (V) */
    float         i_default;    /* Onerilen Bulk akimi (A) */
    float         i_max;        /* Profil azami emniyet akimi (A) */
    float         i_tail;       /* Absorption -> Float/DONE gecis akimi (A) */
    float         r_good_mohm;  /* %100 saglikli ic direnc (kablo haric, mOhm) */
    float         r_bad_mohm;   /* %25 saglik (degisim zamani) ic direnc esigi (mOhm) */
    float         v_discharged; /* Sulfat/sahte-dolu kontrolu icin bos esik (V) */
} BatteryProfile_t;

/* --- 3 Katmanli Emniyet Sinirlari --- */
#define CHG_I_USER_MIN_A            0.30f
#define CHG_I_USER_MAX_A            2.50f
#define CHG_I_CAR_LIFTKAR_CAP_A     1.50f        /* Taksi/Transit modunda Liftkar tavan korumasi */
#define CHG_I_OVERCURRENT_A         2.85f
#define CHG_I_REVERSE_FAULT_A      -0.18f
#define CHG_TEMP_DERATE_C           60.0f        /* MCU ic sicaklik derate */
#define CHG_TEMP_FAULT_C            75.0f        /* MCU ic sicaklik kesme */
#define CHG_NTC_DERATE_C            45.0f        /* Kutu/aku cevresi sicaklik derate */
#define CHG_NTC_FAULT_C             55.0f        /* Kutu/aku cevresi asiri sicaklik */

/* Regulasyon takip bekcisi (500 ms) */
#define REG_ERR_I_MARGIN_A          0.40f
#define REG_ERR_V_MARGIN_V          0.55f
#define REG_ERR_CONFIRM_MS          500U

/* Lab PSU sinirlari */
#define PSU_V_MIN_V                 1.00f
#define PSU_V_MAX_V                 29.00f
#define PSU_I_MIN_A                 0.10f
#define PSU_I_MAX_A                 2.50f

/* --- Zamanlayicilar --- */
#define ABS_TAIL_CONFIRM_MS         180000U      /* Lead-Acid: 3 dk tail akim onayi */
#define ABS_TAIL_CONFIRM_LI_MS      60000U       /* Lithium: 1 dk tail akim onayi */
#define BULK_TIMEOUT_SEC            36000U       /* 10 saat emniyet */
#define ABS_TIMEOUT_SEC             14400U       /* 4 saat Absorption zamanlayicisi */
#define WAKEUP_TIMEOUT_SEC          1800U        /* 30 dk derin aku uyandirma */
#define WAKEUP_LI_PULSE_MS          15000U       /* 15 sn Lityum BMS uyandirma darbesi */
#define CONTROL_LOOP_PERIOD_MS      20U          /* 50 Hz kapali cevrim CC/CV */
#define TELEMETRY_PERIOD_MS         500U         /* 2 Hz BLE telemetri */

/* --- Dahili Flash Ayar Depolama (STM32F411CEU6 Sector 7: 128 KB) --- */
#define FLASH_STORE_SECTOR          FLASH_SECTOR_7
#define FLASH_STORE_BASE_ADDR       0x08060000U
#define FLASH_STORE_SIZE_BYTES      (128U * 1024U)

const BatteryProfile_t *ChargerConfig_GetProfile(BatteryProfileId_t id);

#endif /* CHARGER_CONFIG_H */
