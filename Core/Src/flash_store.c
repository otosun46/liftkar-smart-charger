#include "flash_store.h"
#include "ltc3780_ctrl.h"
#include <string.h>

#if USE_IWDG
extern IWDG_HandleTypeDef hiwdg;
#endif

#define STORE_MAGIC          0x4C4B4333U   /* "LKC3" */
#define STORE_SLOT_SIZE      80U           /* sizeof(StoredSettings_t) == 80 byte */
#define STORE_MAX_SLOTS      (FLASH_STORE_SIZE_BYTES / STORE_SLOT_SIZE)

_Static_assert(sizeof(CustomProfileData_t) == 16U, "CustomProfileData_t must be 16 bytes");
_Static_assert(sizeof(StoredSettings_t) == STORE_SLOT_SIZE, "StoredSettings_t must be 80 bytes");

/* Profil tablosu (P0..P3 dahili, P4..P5 kullanici tarafindan duzenlenebilir) */
static BatteryProfile_t s_profiles[PROFILE_COUNT] = {
    [PROFILE_LIFTKAR_24V] = {
        .code         = "LIFTKAR24",
        .chemistry    = CHEM_LEAD_ACID,
        .nominal_v    = 24U,
        .capacity_ah  = 5.2f,
        .v_abs        = 28.80f,
        .v_float      = 27.40f,
        .v_rebulk     = 25.20f,
        .v_ov         = 30.20f,
        .v_min_det    = 20.00f,
        .v_min_cmd    = 18.00f,
        .v_max_cmd    = 29.20f,
        .i_default    = 1.50f,
        .i_max        = 1.80f,
        .i_tail       = 0.15f,
        .r_good_mohm  = 290.0f,
        .r_bad_mohm   = 750.0f,
        .v_discharged = 24.80f
    },
    [PROFILE_YUASA_12V35] = {
        .code         = "YUASA12_35",
        .chemistry    = CHEM_LEAD_ACID,
        .nominal_v    = 12U,
        .capacity_ah  = 35.0f,
        .v_abs        = 14.40f,
        .v_float      = 13.60f,
        .v_rebulk     = 12.50f,
        .v_ov         = 15.60f,
        .v_min_det    = 10.00f,
        .v_min_cmd    = 10.00f,
        .v_max_cmd    = 15.00f,
        .i_default    = 2.50f,
        .i_max        = 2.50f,
        .i_tail       = 0.35f,
        .r_good_mohm  = 30.0f,
        .r_bad_mohm   = 95.0f,
        .v_discharged = 12.35f
    },
    [PROFILE_AGM_12V_S] = {
        .code         = "AGM12_S",
        .chemistry    = CHEM_LEAD_ACID,
        .nominal_v    = 12U,
        .capacity_ah  = 7.0f,
        .v_abs        = 14.40f,
        .v_float      = 13.60f,
        .v_rebulk     = 12.50f,
        .v_ov         = 15.60f,
        .v_min_det    = 10.00f,
        .v_min_cmd    = 10.00f,
        .v_max_cmd    = 15.00f,
        .i_default    = 1.20f,
        .i_max        = 1.50f,
        .i_tail       = 0.15f,
        .r_good_mohm  = 145.0f,
        .r_bad_mohm   = 380.0f,
        .v_discharged = 12.35f
    },
    [PROFILE_AGM_24V_L] = {
        .code         = "AGM24_L",
        .chemistry    = CHEM_LEAD_ACID,
        .nominal_v    = 24U,
        .capacity_ah  = 15.0f,
        .v_abs        = 28.80f,
        .v_float      = 27.40f,
        .v_rebulk     = 25.20f,
        .v_ov         = 30.20f,
        .v_min_det    = 20.00f,
        .v_min_cmd    = 18.00f,
        .v_max_cmd    = 29.20f,
        .i_default    = 2.50f,
        .i_max        = 2.50f,
        .i_tail       = 0.25f,
        .r_good_mohm  = 110.0f,
        .r_bad_mohm   = 320.0f,
        .v_discharged = 24.80f
    },
    [PROFILE_CUSTOM_1] = {
        /* Varsayilan Ozel 1: LiFePO4 4S (12.8V) - Tam Kesmeli */
        .code         = "CUSTOM1",
        .chemistry    = CHEM_LITHIUM,
        .nominal_v    = 12U,
        .capacity_ah  = 10.0f,
        .v_abs        = 14.40f,
        .v_float      = 0.00f,
        .v_rebulk     = 13.00f,
        .v_ov         = 15.00f,
        .v_min_det    = 9.00f,
        .v_min_cmd    = 5.00f,
        .v_max_cmd    = 14.80f,
        .i_default    = 2.00f,
        .i_max        = 2.50f,
        .i_tail       = 0.15f,
        .r_good_mohm  = 50.0f,
        .r_bad_mohm   = 180.0f,
        .v_discharged = 12.60f
    },
    [PROFILE_CUSTOM_2] = {
        /* Varsayilan Ozel 2: Li-Ion 7S (25.9V) - Tam Kesmeli */
        .code         = "CUSTOM2",
        .chemistry    = CHEM_LITHIUM,
        .nominal_v    = 24U,
        .capacity_ah  = 10.0f,
        .v_abs        = 29.10f,
        .v_float      = 0.00f,
        .v_rebulk     = 26.50f,
        .v_ov         = 29.80f,
        .v_min_det    = 18.00f,
        .v_min_cmd    = 12.00f,
        .v_max_cmd    = 29.20f,
        .i_default    = 1.50f,
        .i_max        = 2.50f,
        .i_tail       = 0.15f,
        .r_good_mohm  = 90.0f,
        .r_bad_mohm   = 300.0f,
        .v_discharged = 24.50f
    }
};

void ChargerConfig_ApplyCustomProfile(uint8_t slot, const CustomProfileData_t *d)
{
    if (slot > 1U || d == NULL || d->valid == 0U) {
        return;
    }

    BatteryProfile_t *p = &s_profiles[PROFILE_CUSTOM_1 + slot];
    float v_abs = (float)d->v_abs_mv / 1000.0f;
    float v_flt = (float)d->v_float_mv / 1000.0f;
    float i_def = (float)d->i_default_ma / 1000.0f;
    float i_tl  = (float)d->i_tail_ma / 1000.0f;
    float v_min = (float)d->v_min_det_mv / 1000.0f;
    float v_ov  = (float)d->v_ov_mv / 1000.0f;

    /* Sert donanim sinir korumasi */
    if (v_abs < 3.00f || v_abs > 29.20f) return;
    if (v_flt > v_abs) v_flt = 0.0f;
    if (i_def < CHG_I_USER_MIN_A) i_def = CHG_I_USER_MIN_A;
    if (i_def > CHG_I_USER_MAX_A) i_def = CHG_I_USER_MAX_A;
    if (i_tl < 0.05f) i_tl = 0.05f;
    if (i_tl > 1.00f) i_tl = 1.00f;
    if (v_min < 1.50f) v_min = 1.50f;
    if (v_min >= v_abs) v_min = v_abs * 0.65f;
    if (v_ov <= v_abs + 0.25f) v_ov = v_abs + 0.60f;
    if (v_ov > 30.20f) v_ov = 30.20f;

    p->chemistry    = (d->chemistry == 1U) ? CHEM_LITHIUM : CHEM_LEAD_ACID;
    p->nominal_v    = (v_abs >= 19.0f) ? 24U : 12U;
    p->capacity_ah  = (d->capacity_ah > 0U) ? (float)d->capacity_ah : 10.0f;
    p->v_abs        = v_abs;
    p->v_float      = v_flt;
    p->v_rebulk     = (v_flt > 0.5f) ? (v_flt - 1.10f) : (v_abs * 0.88f);
    p->v_ov         = v_ov;
    p->v_min_det    = v_min;
    p->v_min_cmd    = (v_min > 2.0f) ? (v_min - 1.0f) : 1.0f;
    p->v_max_cmd    = (v_abs + 0.40f < 29.20f) ? (v_abs + 0.40f) : 29.20f;
    p->i_default    = i_def;
    p->i_max        = CHG_I_USER_MAX_A;
    p->i_tail       = i_tl;
    p->v_discharged = v_abs * 0.85f;
}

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
    size_t count = (sizeof(StoredSettings_t) / 4U) - 1U;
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
    out->magic        = STORE_MAGIC;
    out->seq          = 0U;
    out->mode         = 0U; /* 0 = BENCH */
    out->profile_id   = (uint8_t)PROFILE_LIFTKAR_24V;
    out->buzzer_mute  = 0U;
    out->i_target_ma  = 1500U;
    out->r_cable_mohm = DEFAULT_CABLE_MOHM;
    for (size_t i = 0; i < PROFILE_COUNT; i++) {
        out->last_r_mohm[i]  = 0U;
        out->last_soh_pct[i] = 255U;
    }
    out->session_count = 0U;

    /* Varsayilan ozel profilleri de yapiya kopyala */
    out->custom[0].valid        = 1U;
    out->custom[0].chemistry    = (uint8_t)CHEM_LITHIUM;
    out->custom[0].nominal_v    = 12U;
    out->custom[0].capacity_ah  = 10U;
    out->custom[0].v_abs_mv     = 14400U;
    out->custom[0].v_float_mv   = 0U;
    out->custom[0].i_default_ma = 2000U;
    out->custom[0].i_tail_ma    = 150U;
    out->custom[0].v_min_det_mv = 9000U;
    out->custom[0].v_ov_mv      = 15000U;

    out->custom[1].valid        = 1U;
    out->custom[1].chemistry    = (uint8_t)CHEM_LITHIUM;
    out->custom[1].nominal_v    = 24U;
    out->custom[1].capacity_ah  = 10U;
    out->custom[1].v_abs_mv     = 29100U;
    out->custom[1].v_float_mv   = 0U;
    out->custom[1].i_default_ma = 1500U;
    out->custom[1].i_tail_ma    = 150U;
    out->custom[1].v_min_det_mv = 18000U;
    out->custom[1].v_ov_mv      = 29800U;
    out->ble_pin                = BLE_DEFAULT_PIN;

    out->crc = calc_checksum(out);
}

void FlashStore_Init(StoredSettings_t *out)
{
    FlashStore_SetDefaults(out);
    s_next_slot = 0U;
    s_last_seq  = 0U;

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

    if (out->mode > 2U) {
        out->mode = 0U;
    }
    if (out->profile_id >= PROFILE_COUNT) {
        out->profile_id = (uint8_t)PROFILE_LIFTKAR_24V;
    }
    if (out->i_target_ma < 300U || out->i_target_ma > 2500U) {
        out->i_target_ma = 1500U;
    }
    if (out->r_cable_mohm > 500U) {
        out->r_cable_mohm = DEFAULT_CABLE_MOHM;
    }
    if (out->ble_pin < BLE_PIN_MIN || out->ble_pin > BLE_PIN_MAX) {
        out->ble_pin = BLE_DEFAULT_PIN;
    }

    /* Kayitli ozel profilleri yukle */
    ChargerConfig_ApplyCustomProfile(0U, &out->custom[0]);
    ChargerConfig_ApplyCustomProfile(1U, &out->custom[1]);
}

bool FlashStore_Save(const StoredSettings_t *in)
{
    StoredSettings_t rec;
    memcpy(&rec, in, sizeof(rec));
    rec.magic = STORE_MAGIC;
    rec.seq   = ++s_last_seq;
    rec.crc   = calc_checksum(&rec);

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
        erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;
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
