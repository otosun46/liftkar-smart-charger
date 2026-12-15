#ifndef CHARGER_FSM_H
#define CHARGER_FSM_H

#include "charger_config.h"
#include "adc_sense.h"

typedef enum {
    CHG_STATE_IDLE = 0,       /* Durduruldu / hazir bekliyor */
    CHG_STATE_WAIT_CAR,       /* Arac modu: motor calismasi (>13.2V) bekleniyor */
    CHG_STATE_DETECT,         /* Aku algilama (12V vs 24V) + OCV kaydi */
    CHG_STATE_SOFT_START,     /* RC filtre on-ayar + yumusak baslangic */
    CHG_STATE_HEALTH_TEST,    /* 2.4 sn kademeli DC ic direnc (R_ic) olcumu */
    CHG_STATE_BULK,           /* Sabit Akim (CC) hizli dolum */
    CHG_STATE_ABSORPTION,     /* Sabit Voltaj (CV) son dolum */
    CHG_STATE_FLOAT,          /* Tampon / bakim modu */
    CHG_STATE_MANUAL_PWM,     /* Masa ustu acik cevrim PWM testi */
    CHG_STATE_FAULT           /* Emniyet kapatmasi */
} ChargerState_t;

typedef enum {
    CHG_MODE_BENCH = 0,
    CHG_MODE_CAR
} ChargerMode_t;

typedef enum {
    BAT_TYPE_NONE = 0,
    BAT_TYPE_12V,
    BAT_TYPE_24V
} BatteryType_t;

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
    FAULT_THERMAL_RUNAWAY
} ChargerFault_t;

typedef enum {
    DIAG_OK = 0,              /* Normal / saglikli */
    DIAG_AGING,               /* Ic direnc yukselmeye baslamis */
    DIAG_WEAK_HIGH_R,         /* Yuksek ic direnc - degisim yaklasiyor */
    DIAG_SULFATED,            /* Hizli voltaj firlamasi / dusuk kapasite */
    DIAG_HIGH_FLOAT,          /* Float akimi normalden yuksek */
    DIAG_CELL_RUNAWAY,        /* ABS'de akim artisi / hucre arizasi suphesi */
    DIAG_BAT_FULL_SKIP        /* Aku zaten dolu oldugu icin kademe testi atlandi */
} BatteryDiag_t;

typedef struct {
    ChargerState_t     state;
    ChargerMode_t      mode;
    BatteryType_t      bat_type;
    BatteryProfileId_t profile_id;        /* Kullanici secili / aktif profil */
    ChargerFault_t     fault;
    BatteryDiag_t      diag;

    float    i_target_user;               /* Kullanici hedef akimi (A) */
    float    i_target_active;             /* Anlik aktif akim hedefi (A) */
    float    v_target_active;             /* Anlik voltaj hedefi (V) */

    float    v_ocv;                       /* Sarj oncesi olculen dinlenme voltaji (V) */
    uint16_t r_int_mohm;                  /* Olculen ic direnc (mOhm, 0=henuz yok) */
    uint8_t  soh_pct;                     /* Tahmini saglik (0..100, 255=bilinmiyor) */
    uint8_t  soc_pct;                     /* Tahmini doluluk (0..100) */
    uint16_t session_count;               /* Flash'ta kayitli toplam sarj sayisi */

    float    charged_ah;
    float    charged_wh;
    uint32_t session_sec;
    uint32_t state_ms;
    bool     thermal_derated;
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
void ChargerFsm_CmdHealthTest(void);
bool ChargerFsm_CmdManualPwm(float duty_pct);
void ChargerFsm_CmdManualPwmOff(void);

const ChargerStatus_t *ChargerFsm_GetStatus(void);
const char *ChargerFsm_StateStr(ChargerState_t st);
const char *ChargerFsm_FaultStr(ChargerFault_t flt);
const char *ChargerFsm_BatStr(BatteryType_t bt);
const char *ChargerFsm_ModeStr(ChargerMode_t md);
const char *ChargerFsm_DiagStr(BatteryDiag_t dg);
const char *ChargerFsm_ProfileStr(BatteryProfileId_t id);

#endif /* CHARGER_FSM_H */
