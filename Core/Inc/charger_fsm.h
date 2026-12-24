#ifndef CHARGER_FSM_H
#define CHARGER_FSM_H

#include "charger_config.h"
#include "adc_sense.h"
#include "flash_store.h"

typedef enum {
    CHG_STATE_IDLE = 0,       /* Durduruldu / hazir bekliyor */
    CHG_STATE_WAIT_CAR,       /* Arac/Transit modu: motor calismasi bekleniyor */
    CHG_STATE_WAIT_BAT,       /* Arac acik, cikis 0V guvenli, aku fisi bekleniyor */
    CHG_STATE_DETECT,         /* Aku algilama + OCV kaydi */
    CHG_STATE_SOFT_START,     /* RC filtre on-ayar + yumusak baslangic */
    CHG_STATE_HEALTH_TEST,    /* 2.4 sn kademeli DC ic direnc (R_ic) olcumu */
    CHG_STATE_BULK,           /* Sabit Akim (CC) hizli dolum */
    CHG_STATE_ABSORPTION,     /* Sabit Voltaj (CV) son dolum */
    CHG_STATE_FLOAT,          /* Tampon / bakim modu (Lead-Acid) */
    CHG_STATE_DONE,           /* Tam dolu & cikis kesildi (Lithium) */
    CHG_STATE_WAKEUP,         /* Derin bos / 0V BMS aku uyandirma */
    CHG_STATE_PSU,            /* Tasinabilir Lab Guc Kaynagi (1-29V / 0.1-2.5A) */
    CHG_STATE_CAL_CABLE,      /* Otomatik kablo direnci (R_cable) sifirlama */
    CHG_STATE_MANUAL_PWM,     /* Masa ustu acik cevrim PWM testi */
    CHG_STATE_FAULT           /* Emniyet kapatmasi */
} ChargerState_t;

typedef enum {
    CHG_MODE_BENCH = 0,       /* Ev / Masa (10.8V+, manuel baslat, PSU/WAKE acik) */
    CHG_MODE_CAR   = 1,       /* Klasik Arac (>13.2V baslat, <12.5V durdur) */
    CHG_MODE_TRANSIT = 2      /* 2025 Ford Transit Akilli Alternator + IGN_IN */
} ChargerMode_t;

typedef enum {
    BAT_TYPE_NONE = 0,
    BAT_TYPE_12V,
    BAT_TYPE_24V,
    BAT_TYPE_CUSTOM
} BatteryType_t;

typedef enum {
    WAKE_TARGET_12V = 0,
    WAKE_TARGET_24V = 1,
    WAKE_TARGET_LI  = 2
} WakeTarget_t;

typedef enum {
    FAULT_NONE = 0,
    FAULT_OVERCURRENT,
    FAULT_REVERSE_CURRENT,
    FAULT_BAT_OVERVOLT,
    FAULT_VIN_LOW,
    FAULT_VIN_HIGH,
    FAULT_OVERTEMP,
    FAULT_NO_BATTERY,
    FAULT_TIMEOUT,
    FAULT_THERMAL_RUNAWAY,
    FAULT_COLD_LITHIUM,       /* <2C Lityum sarj kilidi */
    FAULT_REG_ERROR           /* 500ms akim/voltaj regulasyon sapmasi */
} ChargerFault_t;

typedef enum {
    DIAG_OK = 0,              /* Normal / saglikli */
    DIAG_AGING,               /* Ic direnc yukselmeye baslamis */
    DIAG_WEAK_HIGH_R,         /* Yuksek ic direnc - degisim yaklasiyor */
    DIAG_SULFATED,            /* Hizli voltaj firlamasi / dusuk kapasite */
    DIAG_HIGH_FLOAT,          /* Float akimi normalden yuksek */
    DIAG_CELL_RUNAWAY,        /* ABS'de akim artisi / hucre arizasi suphesi */
    DIAG_BAT_FULL_SKIP,       /* Aku zaten dolu oldugu icin kademe testi atlandi */
    DIAG_R_DERATED            /* Yuksek R_ic / kucuk aku akim freni aktif */
} BatteryDiag_t;

typedef struct {
    ChargerState_t     state;
    ChargerMode_t      mode;
    BatteryType_t      bat_type;
    BatteryProfileId_t profile_id;
    ChargerFault_t     fault;
    BatteryDiag_t      diag;

    float    i_target_user;
    float    i_target_active;
    float    v_target_active;

    float    v_ocv;
    uint16_t r_int_mohm;
    uint16_t r_cable_mohm;
    uint8_t  soh_pct;
    uint8_t  soc_pct;
    uint16_t session_count;

    float    charged_ah;
    float    charged_wh;
    uint32_t session_sec;
    uint32_t state_ms;
    bool     thermal_derated;
    bool     r_derated;
    bool     buzzer_mute;
    bool     ign_high;
} ChargerStatus_t;

void ChargerFsm_Init(void);
void ChargerFsm_Step(uint32_t dt_ms, const AdcMeasurements_t *m);

/* Komutlar */
void ChargerFsm_CmdStart(void);
void ChargerFsm_CmdStop(void);
void ChargerFsm_CmdResetFault(void);
void ChargerFsm_CmdSetMode(ChargerMode_t mode);
void ChargerFsm_CmdToggleMode(void);
bool ChargerFsm_CmdSetCurrent(float amps);
bool ChargerFsm_CmdSetProfile(BatteryProfileId_t id);
bool ChargerFsm_CmdSetCustomProfile(uint8_t slot, const CustomProfileData_t *data);
const CustomProfileData_t *ChargerFsm_GetCustomProfile(uint8_t slot);
void ChargerFsm_CmdHealthTest(void);
bool ChargerFsm_CmdStartPsu(float volts, float amps);
void ChargerFsm_CmdStopPsu(void);
bool ChargerFsm_CmdStartWakeup(WakeTarget_t tgt);
bool ChargerFsm_CmdCalCable(void);
bool ChargerFsm_CmdSetCableMohm(uint16_t mohm);
void ChargerFsm_CmdSetMute(bool mute);
uint32_t ChargerFsm_GetBlePin(void);
bool ChargerFsm_CmdSetBlePin(uint32_t pin);
bool ChargerFsm_CmdManualPwm(float duty_pct);
bool ChargerFsm_CmdManualRange(bool low_range);
void ChargerFsm_CmdManualPwmOff(void);

const ChargerStatus_t *ChargerFsm_GetStatus(void);
const char *ChargerFsm_StateStr(ChargerState_t st);
const char *ChargerFsm_FaultStr(ChargerFault_t flt);
const char *ChargerFsm_BatStr(BatteryType_t bt);
const char *ChargerFsm_ModeStr(ChargerMode_t md);
const char *ChargerFsm_DiagStr(BatteryDiag_t dg);
const char *ChargerFsm_ProfileStr(BatteryProfileId_t id);

#endif /* CHARGER_FSM_H */
