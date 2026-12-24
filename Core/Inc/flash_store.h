#ifndef FLASH_STORE_H
#define FLASH_STORE_H

#include "charger_config.h"

/* 16-byte kullanici ozel profil kaydi (P4: CUSTOM1, P5: CUSTOM2) */
typedef struct {
    uint8_t  valid;        /* 1 = kullanici tarafindan duzenlendi, 0 = varsayilan */
    uint8_t  chemistry;    /* 0 = LEAD_ACID, 1 = LITHIUM */
    uint8_t  nominal_v;    /* 12 veya 24 */
    uint8_t  capacity_ah;  /* 1..200 Ah */
    uint16_t v_abs_mv;     /* CV voltaji (mV), orn 14400 */
    uint16_t v_float_mv;   /* Float voltaji (mV); 0 = Lityum tam kesme (DONE) */
    uint16_t i_default_ma; /* Varsayilan akim (mA), 300..2500 */
    uint16_t i_tail_ma;    /* Kesme/Tail akimi (mA), 50..1000 */
    uint16_t v_min_det_mv; /* Alt algilama voltaji (mV), orn 9000 */
    uint16_t v_ov_mv;      /* Asiri voltaj kesme (mV), orn 15000 */
} CustomProfileData_t;

/* BLE PIN guvenlik sabitleri */
#define BLE_DEFAULT_PIN  2424U
#define BLE_PIN_MIN      1000U
#define BLE_PIN_MAX      999999U

/* 80-byte hizali kalici ayar + saglik + ozel profil kaydi (Sector 7) */
typedef struct {
    uint32_t magic;                             /* 0x4C4B4333 ("LKC3") */
    uint32_t seq;                               /* Monoton artan kayit numarasi */
    uint8_t  mode;                              /* 0=BENCH, 1=CAR, 2=TRANSIT */
    uint8_t  profile_id;                        /* BatteryProfileId_t (0..5) */
    uint8_t  buzzer_mute;                       /* 0=sesli, 1=sessiz */
    uint8_t  reserved0;
    uint16_t i_target_ma;                       /* Kullanici hedef akimi (mA), 300..2500 */
    uint16_t r_cable_mohm;                      /* Kablo+soket direnci (mOhm) */
    uint16_t last_r_mohm[PROFILE_COUNT];        /* Her profil icin son olculen R_ic (mOhm) */
    uint8_t  last_soh_pct[PROFILE_COUNT];       /* Her profil icin son SoH (0..100, 255=yok) */
    uint16_t session_count;                     /* Toplam tamamlanan sarj sayisi */
    CustomProfileData_t custom[2];              /* P4 (custom[0]) ve P5 (custom[1]) */
    uint32_t ble_pin;                           /* 4-6 haneli BLE PIN (1000..999999, 0->2424) */
    uint32_t reserved2;
    uint32_t crc;                               /* FNV-1a butunluk kontrolu */
} StoredSettings_t;

void FlashStore_Init(StoredSettings_t *out);
bool FlashStore_Save(const StoredSettings_t *in);
void FlashStore_SetDefaults(StoredSettings_t *out);

/* Ozel profili (slot 0 -> P4, slot 1 -> P5) RAM tablosuna uygula */
void ChargerConfig_ApplyCustomProfile(uint8_t slot, const CustomProfileData_t *data);

#endif /* FLASH_STORE_H */
