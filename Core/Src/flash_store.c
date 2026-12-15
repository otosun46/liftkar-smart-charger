#include "flash_store.h"
#include "ltc3780_ctrl.h"
#include <string.h>

#if USE_IWDG
extern IWDG_HandleTypeDef hiwdg;
#endif

#define STORE_MAGIC          0x4C4B4332U   /* "LKC2" */
#define STORE_SLOT_SIZE      32U           /* sizeof(StoredSettings_t) == 32 byte */
#define STORE_MAX_SLOTS      (FLASH_STORE_SIZE_BYTES / STORE_SLOT_SIZE)

_Static_assert(sizeof(StoredSettings_t) == STORE_SLOT_SIZE, "StoredSettings_t must be 32 bytes");

/* Profil tablosu (Default: P0 = Liftkar PT 24V 5.2Ah AGM) */
static const BatteryProfile_t s_profiles[PROFILE_COUNT] = {
    [PROFILE_LIFTKAR_24V] = {
        .code         = "LIFTKAR24",
        .nominal_v    = 24U,
        .capacity_ah  = 5.2f,
        .v_abs        = 28.80f,
        .v_float      = 27.40f,
        .v_rebulk     = 25.20f,
        .v_ov         = 30.20f,
        .v_min_cmd    = 18.00f,
        .v_max_cmd    = 29.20f,
        .i_default    = 1.50f,
        .i_tail       = 0.15f,
        .r_good_mohm  = 160.0f,
        .r_bad_mohm   = 440.0f,
        .v_discharged = 24.80f
    },
    [PROFILE_YUASA_12V35] = {
        .code         = "YUASA12_35",
        .nominal_v    = 12U,
        .capacity_ah  = 35.0f,
        .v_abs        = 14.40f,
        .v_float      = 13.60f,
        .v_rebulk     = 12.50f,
        .v_ov         = 15.60f,
        .v_min_cmd    = 8.40f,
        .v_max_cmd    = 15.00f,
        .i_default    = 2.50f,
        .i_tail       = 0.35f,
        .r_good_mohm  = 80.0f,
        .r_bad_mohm   = 240.0f,
        .v_discharged = 12.35f
    },
    [PROFILE_AGM_12V_S] = {
        .code         = "AGM12_S",
        .nominal_v    = 12U,
        .capacity_ah  = 7.0f,
        .v_abs        = 14.40f,
        .v_float      = 13.60f,
        .v_rebulk     = 12.50f,
        .v_ov         = 15.60f,
        .v_min_cmd    = 8.40f,
        .v_max_cmd    = 15.00f,
        .i_default    = 1.20f,
        .i_tail       = 0.15f,
        .r_good_mohm  = 110.0f,
        .r_bad_mohm   = 300.0f,
        .v_discharged = 12.35f
    },
    [PROFILE_AGM_24V_L] = {
        .code         = "AGM24_L",
        .nominal_v    = 24U,
        .capacity_ah  = 15.0f,
        .v_abs        = 28.80f,
        .v_float      = 27.40f,
        .v_rebulk     = 25.20f,
        .v_ov         = 30.20f,
        .v_min_cmd    = 18.00f,
        .v_max_cmd    = 29.20f,
        .i_default    = 2.50f,
        .i_tail       = 0.25f,
        .r_good_mohm  = 110.0f,
        .r_bad_mohm   = 300.0f,
        .v_discharged = 24.80f
    }
};

const BatteryProfile_t *ChargerConfig_GetProfile(BatteryProfileId_t id)
{
    if (id >= PROFILE_COUNT) {
        id = PROFILE_LIFTKAR_24V;
    }
    return &s_profiles[id];
}

static uint32_t s_next_slot = 0;
static uint32_t s_last_seq  = 0;

static uint32_t calc_checksum(const StoredSettings_t *s)
{
    const uint32_t *words = (const uint32_t *)s;
    size_t count = (sizeof(StoredSettings_t) / 4U) - 1U; /* crc alani haric */
    uint32_t h = 2166136261U;
    for (size_t i = 0; i < count; i++) {
        h ^= words[i];
        h *= 16777619U;
    }
    return h;
}

static bool slot_is_erased(uint32_t addr)
{
    const uint32_t *p = (const uint32_t *)addr;
    for (size_t i = 0; i < (STORE_SLOT_SIZE / 4U); i++) {
        if (p[i] != 0xFFFFFFFFU) {
            return false;
        }
    }
    return true;
}

void FlashStore_SetDefaults(StoredSettings_t *out)
{
    memset(out, 0, sizeof(*out));
    out->magic       = STORE_MAGIC;
    out->seq         = 0;
    out->mode        = 0; /* 0 = BENCH (taksiye takinca CAR secilip kaydedilir) */
    out->profile_id  = (uint8_t)PROFILE_LIFTKAR_24V;
    out->i_target_ma = 1500U;
    for (size_t i = 0; i < PROFILE_COUNT; i++) {
        out->last_r_mohm[i]  = 0U;
        out->last_soh_pct[i] = 255U; /* Henuz olculmedi */
    }
    out->session_count = 0U;
    out->crc = calc_checksum(out);
}

void FlashStore_Init(StoredSettings_t *out)
{
    FlashStore_SetDefaults(out);
    s_next_slot = 0;
    s_last_seq  = 0;

    bool found = false;
    for (uint32_t i = 0; i < STORE_MAX_SLOTS; i++) {
        uint32_t addr = FLASH_STORE_BASE_ADDR + (i * STORE_SLOT_SIZE);
        if (slot_is_erased(addr)) {
            s_next_slot = i;
            break;
        }
        StoredSettings_t tmp;
        memcpy(&tmp, (const void *)addr, sizeof(tmp));
        if (tmp.magic == STORE_MAGIC && tmp.crc == calc_checksum(&tmp)) {
            if (!found || tmp.seq >= s_last_seq) {
                memcpy(out, &tmp, sizeof(tmp));
                s_last_seq = tmp.seq;
                found = true;
            }
        }
        s_next_slot = i + 1U;
    }

    /* Sinir korumasi */
    if (out->profile_id >= PROFILE_COUNT) {
        out->profile_id = (uint8_t)PROFILE_LIFTKAR_24V;
    }
    if (out->i_target_ma < 300U || out->i_target_ma > 2500U) {
        out->i_target_ma = 1500U;
    }
}

bool FlashStore_Save(const StoredSettings_t *in)
{
    StoredSettings_t rec;
    memcpy(&rec, in, sizeof(rec));
    rec.magic = STORE_MAGIC;
    rec.seq   = ++s_last_seq;
    rec.crc   = calc_checksum(&rec);

    /* Sektor dolduysa sadece LTC3780 kapaliyken sil (silme ~1-2 sn CPU durdurur!) */
    bool need_erase = (s_next_slot >= STORE_MAX_SLOTS);
    if (need_erase && LtcCtrl_IsEnabled()) {
        return false;
    }

    HAL_FLASH_Unlock();

    if (need_erase) {
#if USE_IWDG
        HAL_IWDG_Refresh(&hiwdg);
#endif
        FLASH_EraseInitTypeDef erase = {0};
        uint32_t sector_err = 0;
        erase.TypeErase    = FLASH_TYPEERASE_SECTORS;
        erase.VoltageRange = FLASH_VOLTAGE_RANGE_3; /* 2.7V - 3.6V */
        erase.Sector       = FLASH_STORE_SECTOR;
        erase.NbSectors    = 1U;
        if (HAL_FLASHEx_Erase(&erase, &sector_err) != HAL_OK) {
            HAL_FLASH_Lock();
            return false;
        }
        s_next_slot = 0U;
#if USE_IWDG
        HAL_IWDG_Refresh(&hiwdg);
#endif
    }

    uint32_t addr = FLASH_STORE_BASE_ADDR + (s_next_slot * STORE_SLOT_SIZE);
    const uint32_t *words = (const uint32_t *)&rec;
    bool ok = true;

    for (size_t i = 0; i < (sizeof(StoredSettings_t) / 4U); i++) {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, addr + (i * 4U), words[i]) != HAL_OK) {
            ok = false;
            break;
        }
    }

    HAL_FLASH_Lock();
    if (ok) {
        s_next_slot++;
    }
    return ok;
}
