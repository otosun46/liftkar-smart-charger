#ifndef FLASH_STORE_H
#define FLASH_STORE_H

#include "charger_config.h"

/* 32-byte hizali kalici ayar + profil saglik kaydi (Sector 7'ye eklemeli yazilir) */
typedef struct {
    uint32_t magic;                             /* 0x4C4B4332 ("LKC2") */
    uint32_t seq;                               /* Monoton artan kayit numarasi */
    uint8_t  mode;                              /* 0=BENCH, 1=CAR */
    uint8_t  profile_id;                        /* BatteryProfileId_t (0..3) */
    uint16_t i_target_ma;                       /* Kullanici hedef akimi (mA), 300..2500 */
    uint16_t last_r_mohm[PROFILE_COUNT];        /* Her profil icin son olculen R_ic (mOhm) */
    uint8_t  last_soh_pct[PROFILE_COUNT];       /* Her profil icin son SoH (0..100, 255=yok) */
    uint16_t session_count;                     /* Toplam tamamlanan sarj sayisi */
    uint16_t reserved;
    uint32_t crc;                               /* Basit FNV/XOR butunluk kontrolu */
} StoredSettings_t;

void FlashStore_Init(StoredSettings_t *out);
bool FlashStore_Save(const StoredSettings_t *in);
void FlashStore_SetDefaults(StoredSettings_t *out);

#endif /* FLASH_STORE_H */
