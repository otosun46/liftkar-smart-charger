#include "charger_fsm.h"
#include "ltc3780_ctrl.h"
#include "flash_store.h"
#include "spi_flash.h"
#include "led_ui.h"
#include "ble_proto.h"
#include <stdio.h>
#include <string.h>

static ChargerStatus_t  s_st;
static StoredSettings_t s_store;

static uint32_t s_car_ok_ms       = 0;
static uint32_t s_car_steady_ms   = 0;
static uint32_t s_car_low_ms      = 0;
static uint32_t s_bench_low_ms    = 0;
static uint32_t s_transit_alt_ms  = 0; /* <12.2V dusuk seyir sayaci */
static bool     s_transit_used_ign = false;
static uint32_t s_wait_bat_ms     = 0; /* WAIT_BAT fis oturma onayi */
static uint32_t s_low_i_ms        = 0; /* <15mA dusuk akim sayaci */
static bool     s_low_i_confirmed_once = false;
static bool     s_probe_active    = false;
static uint32_t s_probe_ms        = 0;
static uint32_t s_probe_blank_ms  = 0; /* PB0 tekrar acilinca 1.5sn toparlanma maskesi */
static bool     s_skip_to_float   = false; /* AGM zaten doluysa direkt Float */
static uint8_t  s_fault_retries   = 0;
static uint32_t s_tail_ms         = 0;
static uint32_t s_rebulk_ms       = 0;
static uint32_t s_sec_accum_ms    = 0;
static uint32_t s_reg_err_ms      = 0;
static bool     s_soft_enabled    = false;
static float    s_manual_pwm_pct  = 100.0f;

/* Lab PSU & Uyandirma hedefleri */
static float        s_psu_v_target = 12.00f;
static float        s_psu_i_target = 1.00f;
static WakeTarget_t s_wake_target  = WAKE_TARGET_12V;
static uint32_t     s_wake_ok_ms   = 0U;

/* Kablo direnci & R_ic 2-kademeli olcum degiskenleri */
static bool     s_health_only     = false;
static bool     s_health_done     = false;
static float    s_ht_v1_sum       = 0.0f;
static float    s_ht_i1_sum       = 0.0f;
static uint16_t s_ht_n1           = 0U;
static float    s_ht_v2_sum       = 0.0f;
static float    s_ht_i2_sum       = 0.0f;
static uint16_t s_ht_n2           = 0U;

/* ABS termal kacak & Float yuksek akim izleyici */
static float    s_abs_min_i       = 99.0f;
static float    s_abs_i_slow      = 0.0f;
static uint32_t s_runaway_ms      = 0U;
static uint32_t s_high_flt_ms     = 0U;
static bool     s_session_counted = false;

static float clampf(float x, float lo, float hi)
{
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static bool is_vehicle_mode(ChargerMode_t md)
{
    return (md == CHG_MODE_CAR || md == CHG_MODE_TRANSIT);
}

static void sync_store_and_save(void)
{
    s_store.mode          = (uint8_t)s_st.mode;
    s_store.profile_id    = (uint8_t)s_st.profile_id;
    s_store.buzzer_mute   = s_st.buzzer_mute ? 1U : 0U;
    s_store.i_target_ma   = (uint16_t)(s_st.i_target_user * 1000.0f + 0.5f);
    s_store.r_cable_mohm  = s_st.r_cable_mohm;
    s_store.session_count = s_st.session_count;
    if (s_st.profile_id < PROFILE_COUNT) {
        s_store.last_r_mohm[s_st.profile_id]  = s_st.r_int_mohm;
        s_store.last_soh_pct[s_st.profile_id] = s_st.soh_pct;
    }
    FlashStore_Save(&s_store);
}

static void log_to_spiflash(const AdcMeasurements_t *m)
{
    SpiLogRecord_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.profile_id   = (uint8_t)s_st.profile_id;
    rec.soh_pct      = s_st.soh_pct;
    rec.diag         = (uint8_t)s_st.diag;
    rec.fault        = (uint8_t)s_st.fault;
    rec.r_int_mohm   = s_st.r_int_mohm;
    rec.v_ocv_mv     = (uint16_t)(clampf(s_st.v_ocv, 0.0f, 60.0f) * 1000.0f + 0.5f);
    float mah        = s_st.charged_ah * 1000.0f;
    if (mah > 65535.0f) mah = 65535.0f;
    rec.charged_mah  = (uint16_t)(mah + 0.5f);
    rec.ntc_c10      = (int16_t)(clampf(m->ntc_temp_c, -40.0f, 110.0f) * 10.0f);
    rec.duration_sec = s_st.session_sec;
    SpiFlash_AppendLog(&rec);
}

static void load_profile_health_from_store(BatteryProfileId_t id)
{
    if (id < PROFILE_COUNT) {
        s_st.r_int_mohm = s_store.last_r_mohm[id];
        s_st.soh_pct    = s_store.last_soh_pct[id];
    }
}

static void enter_state(ChargerState_t next)
{
    s_st.state     = next;
    s_st.state_ms  = 0U;
    s_tail_ms      = 0U;
    s_rebulk_ms    = 0U;
    s_reg_err_ms   = 0U;
    s_bench_low_ms = 0U;
    s_wake_ok_ms   = 0U;
    s_wait_bat_ms  = 0U;
    s_low_i_ms     = 0U;
    s_low_i_confirmed_once = false;
    s_probe_active = false;
    s_probe_ms     = 0U;
    s_probe_blank_ms = 0U;
    s_soft_enabled = false;
    if (next == CHG_STATE_HEALTH_TEST || next == CHG_STATE_CAL_CABLE) {
        s_ht_v1_sum = s_ht_i1_sum = 0.0f;
        s_ht_v2_sum = s_ht_i2_sum = 0.0f;
        s_ht_n1 = s_ht_n2 = 0U;
    } else if (next == CHG_STATE_ABSORPTION) {
        s_abs_min_i  = 99.0f;
        s_abs_i_slow = 0.0f;
        s_runaway_ms = 0U;
    } else if (next == CHG_STATE_FLOAT) {
        s_high_flt_ms   = 0U;
        s_fault_retries = 0U;
    } else if (next == CHG_STATE_WAIT_CAR) {
        s_fault_retries = 0U;
    }
}

static void trigger_fault(ChargerFault_t flt)
{
    LtcCtrl_Disable();
    s_st.fault = flt;
    s_health_only = false;
    enter_state(CHG_STATE_FAULT);
    LedUi_Beep(BUZZ_FAULT);
}

static uint8_t calc_soh_from_r(float r_mohm, const BatteryProfile_t *p)
{
    if (r_mohm <= p->r_good_mohm) {
        return 100U;
    }
    if (r_mohm >= p->r_bad_mohm) {
        float over = (r_mohm - p->r_bad_mohm) / p->r_bad_mohm;
        float soh = 25.0f - (over * 20.0f);
        if (soh < 5.0f) soh = 5.0f;
        return (uint8_t)(soh + 0.5f);
    }
    float ratio = (r_mohm - p->r_good_mohm) / (p->r_bad_mohm - p->r_good_mohm);
    float soh = 100.0f - ratio * 75.0f;
    return (uint8_t)(soh + 0.5f);
}

/* Lead-Acid icin NTC ortam sicakligi voltaj kompanzasyonu (-3 mV/C/hucre) */
static float calc_comp_voltage(float v_base, const BatteryProfile_t *p, const AdcMeasurements_t *m)
{
    if (p->chemistry != CHEM_LEAD_ACID || !m->ntc_ok || v_base < 1.0f) {
        return v_base;
    }
    float cells = (p->nominal_v == 24U) ? 12.0f : 6.0f;
    float delta = (m->ntc_temp_c - 25.0f) * (AGM_TEMP_COMP_MV_CELL * 0.001f) * cells;
    float max_shift = (p->nominal_v == 24U) ? 0.60f : 0.35f;
    delta = clampf(delta, -max_shift, +max_shift);

    float v_out = v_base + delta;
    float ceiling = (p->v_max_cmd < 29.15f) ? p->v_max_cmd : 29.15f;
    if (p->nominal_v == 12U && ceiling > 14.75f) {
        ceiling = 14.75f;
    }
    return clampf(v_out, p->v_min_cmd, ceiling);
}

static float calc_effective_current(const BatteryProfile_t *p)
{
    float eff = s_st.i_target_user;

    /* Katman 2A: Profil tavan akimi */
    if (eff > p->i_max) {
        eff = p->i_max;
    }
    /* Katman 2B: Arac/Transit modunda Liftkar 5.2Ah icin 1.50A sert kilit */
    if (is_vehicle_mode(s_st.mode) && s_st.profile_id == PROFILE_LIFTKAR_24V &&
        eff > CHG_I_CAR_LIFTKAR_CAP_A) {
        eff = CHG_I_CAR_LIFTKAR_CAP_A;
    }
    /* Katman 2C: Yuksek ic direnc (kucuk/yasli aku) akim freni */
    if (s_st.r_derated && eff > 1.00f) {
        eff = 1.00f;
    }
    /* Termal koruma yari-akim dusurmesi */
    if (s_st.thermal_derated) {
        eff *= 0.50f;
        if (eff < CHG_I_USER_MIN_A) {
            eff = CHG_I_USER_MIN_A;
        }
    }
    return eff;
}

static uint8_t estimate_soc(const AdcMeasurements_t *m, const BatteryProfile_t *p)
{
    if (s_st.bat_type == BAT_TYPE_NONE) {
        return 0U;
    }
    if (s_st.state == CHG_STATE_FLOAT || s_st.state == CHG_STATE_DONE) {
        return 100U;
    }
    if (s_st.state == CHG_STATE_ABSORPTION) {
        float span = s_st.i_target_user - p->i_tail;
        if (span < 0.10f) span = 0.10f;
        float frac = 1.0f - ((m->i_bat - p->i_tail) / span);
        frac = clampf(frac, 0.0f, 1.0f);
        return (uint8_t)(80.0f + frac * 19.0f + 0.5f);
    }
    if (s_st.state == CHG_STATE_BULK || s_st.state == CHG_STATE_SOFT_START ||
        s_st.state == CHG_STATE_HEALTH_TEST) {
        float v_lo = (p->chemistry == CHEM_LITHIUM) ? p->v_min_det : ((p->nominal_v == 24U) ? 23.80f : 11.90f);
        float frac = clampf((m->v_bat - v_lo) / (p->v_abs - v_lo), 0.0f, 1.0f);
        return (uint8_t)(10.0f + frac * 70.0f + 0.5f);
    }
    if (p->chemistry == CHEM_LITHIUM) {
        float frac = clampf((m->v_bat - p->v_min_det) / (p->v_abs - p->v_min_det), 0.0f, 1.0f);
        return (uint8_t)(frac * 100.0f + 0.5f);
    }
    float v_cell = m->v_bat / ((p->nominal_v == 24U) ? 2.0f : 1.0f);
    float frac = clampf((v_cell - 11.80f) / (12.85f - 11.80f), 0.0f, 1.0f);
    return (uint8_t)(frac * 100.0f + 0.5f);
}

static void match_profile_to_battery(BatteryType_t detected)
{
    /* Kullanici ozel profil (P4/P5) sectiyse ve voltaj ozel araliktaysa degistirme */
    if (s_st.profile_id == PROFILE_CUSTOM_1 || s_st.profile_id == PROFILE_CUSTOM_2) {
        return;
    }
    const BatteryProfile_t *cur = ChargerConfig_GetProfile(s_st.profile_id);
    if (detected == BAT_TYPE_12V && cur->nominal_v != 12U) {
        s_st.profile_id = PROFILE_YUASA_12V35;
        load_profile_health_from_store(s_st.profile_id);
    } else if (detected == BAT_TYPE_24V && cur->nominal_v != 24U) {
        s_st.profile_id = PROFILE_LIFTKAR_24V;
        load_profile_health_from_store(s_st.profile_id);
    }
}

static BatteryType_t detect_battery_type(float v_bat, const BatteryProfile_t *p)
{
    /* Ozel profil seciliyken kendi [v_min_det .. v_ov] araligini esas al */
    if (s_st.profile_id == PROFILE_CUSTOM_1 || s_st.profile_id == PROFILE_CUSTOM_2) {
        if (v_bat >= p->v_min_det && v_bat <= (p->v_ov - 0.10f)) {
            return BAT_TYPE_CUSTOM;
        }
        return BAT_TYPE_NONE;
    }
    if (v_bat >= BAT24_DETECT_MIN_V && v_bat <= BAT24_DETECT_MAX_V) {
        return BAT_TYPE_24V;
    }
    if (v_bat >= BAT12_DETECT_MIN_V && v_bat <= BAT12_DETECT_MAX_V) {
        return BAT_TYPE_12V;
    }
    return BAT_TYPE_NONE;
}

void ChargerFsm_Init(void)
{
    FlashStore_Init(&s_store);

    s_st.mode            = (ChargerMode_t)s_store.mode;
    s_st.profile_id      = (BatteryProfileId_t)s_store.profile_id;
    s_st.state           = is_vehicle_mode(s_st.mode) ? CHG_STATE_WAIT_CAR : CHG_STATE_IDLE;
    s_st.bat_type        = BAT_TYPE_NONE;
    s_st.fault           = FAULT_NONE;
    s_st.diag            = DIAG_OK;
    s_st.i_target_user   = (float)s_store.i_target_ma / 1000.0f;
    s_st.i_target_active = 0.0f;
    s_st.v_target_active = 0.0f;
    s_st.v_ocv           = 0.0f;
    s_st.r_cable_mohm    = s_store.r_cable_mohm;
    s_st.soc_pct         = 0U;
    s_st.session_count   = s_store.session_count;
    s_st.charged_ah      = 0.0f;
    s_st.charged_wh      = 0.0f;
    s_st.session_sec     = 0U;
    s_st.state_ms        = 0U;
    s_st.thermal_derated = false;
    s_st.r_derated       = false;
    s_st.buzzer_mute     = (s_store.buzzer_mute != 0U);
    s_st.ign_high        = false;

    AdcSense_SetCableMohm(s_st.r_cable_mohm);
    load_profile_health_from_store(s_st.profile_id);

    s_car_ok_ms = s_car_steady_ms = s_car_low_ms = s_transit_alt_ms = 0U;
    s_tail_ms = s_rebulk_ms = s_sec_accum_ms = s_reg_err_ms = 0U;
    s_wait_bat_ms = s_low_i_ms = s_probe_ms = s_probe_blank_ms = 0U;
    s_low_i_confirmed_once = false;
    s_probe_active = false;
    s_skip_to_float = false;
    s_fault_retries = 0U;
    s_health_only = false;
    s_health_done = false;
    s_session_counted = false;
    LtcCtrl_Disable();
}

void ChargerFsm_CmdStart(void)
{
    if (s_st.state == CHG_STATE_FAULT) {
        return;
    }
    if (s_st.state == CHG_STATE_IDLE || s_st.state == CHG_STATE_WAIT_CAR ||
        s_st.state == CHG_STATE_WAIT_BAT || s_st.state == CHG_STATE_DONE) {
        s_st.charged_ah = 0.0f;
        s_st.charged_wh = 0.0f;
        s_st.session_sec = 0U;
        s_st.diag = DIAG_OK;
        s_st.r_derated = false;
        s_health_only = false;
        s_health_done = false;
        s_skip_to_float = false;
        s_session_counted = false;
        s_transit_alt_ms = 0U;
        s_fault_retries = 0U;
        enter_state(CHG_STATE_DETECT);
        LedUi_Beep(BUZZ_OK);
    }
}

void ChargerFsm_CmdHealthTest(void)
{
    if (s_st.state == CHG_STATE_FAULT) {
        return;
    }
    if (s_st.state == CHG_STATE_IDLE || s_st.state == CHG_STATE_WAIT_CAR ||
        s_st.state == CHG_STATE_WAIT_BAT || s_st.state == CHG_STATE_DONE) {
        s_st.diag = DIAG_OK;
        s_health_only = true;
        s_health_done = false;
        s_skip_to_float = false;
        enter_state(CHG_STATE_DETECT);
        LedUi_Beep(BUZZ_OK);
    } else if (s_st.state == CHG_STATE_BULK || s_st.state == CHG_STATE_ABSORPTION ||
               s_st.state == CHG_STATE_FLOAT) {
        s_health_only = false;
        enter_state(CHG_STATE_HEALTH_TEST);
    }
}

void ChargerFsm_CmdStop(void)
{
    LtcCtrl_Disable();
    s_health_only = false;
    s_skip_to_float = false;
    s_st.i_target_active = 0.0f;
    s_st.v_target_active = 0.0f;
    if (s_st.state != CHG_STATE_FAULT) {
        enter_state(CHG_STATE_IDLE);
    }
}

void ChargerFsm_CmdResetFault(void)
{
    LtcCtrl_Disable();
    s_st.fault = FAULT_NONE;
    s_st.diag  = DIAG_OK;
    s_health_only = false;
    s_fault_retries = 0U;
    enter_state(is_vehicle_mode(s_st.mode) ? CHG_STATE_WAIT_CAR : CHG_STATE_IDLE);
}

void ChargerFsm_CmdSetMode(ChargerMode_t mode)
{
    if (mode > CHG_MODE_TRANSIT) {
        return;
    }
    /* Arac moduna gecerken acik olan PSU veya WAKEUP'i guvenle kapat */
    if (is_vehicle_mode(mode) &&
        (s_st.state == CHG_STATE_PSU || s_st.state == CHG_STATE_WAKEUP ||
         s_st.state == CHG_STATE_CAL_CABLE || s_st.state == CHG_STATE_MANUAL_PWM)) {
        LtcCtrl_Disable();
        enter_state(CHG_STATE_WAIT_CAR);
    }

    s_st.mode = mode;
    s_car_ok_ms = s_car_steady_ms = s_car_low_ms = s_transit_alt_ms = 0U;
    if (s_st.state == CHG_STATE_IDLE && is_vehicle_mode(mode)) {
        enter_state(CHG_STATE_WAIT_CAR);
    } else if ((s_st.state == CHG_STATE_WAIT_CAR || s_st.state == CHG_STATE_WAIT_BAT) &&
               mode == CHG_MODE_BENCH) {
        enter_state(CHG_STATE_IDLE);
    }
    sync_store_and_save();
}

void ChargerFsm_CmdToggleMode(void)
{
    ChargerMode_t next = CHG_MODE_BENCH;
    if (s_st.mode == CHG_MODE_BENCH) next = CHG_MODE_CAR;
    else if (s_st.mode == CHG_MODE_CAR) next = CHG_MODE_TRANSIT;
    else next = CHG_MODE_BENCH;
    ChargerFsm_CmdSetMode(next);
}

bool ChargerFsm_CmdSetCurrent(float amps)
{
    if (amps < CHG_I_USER_MIN_A || amps > CHG_I_USER_MAX_A) {
        return false;
    }
    s_st.i_target_user = amps;
    sync_store_and_save();
    return true;
}

bool ChargerFsm_CmdSetProfile(BatteryProfileId_t id)
{
    if (id >= PROFILE_COUNT) {
        return false;
    }
    bool active = (s_st.state == CHG_STATE_SOFT_START || s_st.state == CHG_STATE_HEALTH_TEST ||
                   s_st.state == CHG_STATE_BULK || s_st.state == CHG_STATE_ABSORPTION ||
                   s_st.state == CHG_STATE_FLOAT);
    const BatteryProfile_t *cur = ChargerConfig_GetProfile(s_st.profile_id);
    const BatteryProfile_t *nxt = ChargerConfig_GetProfile(id);
    if (active && (cur->nominal_v != nxt->nominal_v || cur->chemistry != nxt->chemistry)) {
        return false;
    }

    s_st.profile_id    = id;
    s_st.i_target_user = nxt->i_default;
    s_st.diag          = DIAG_OK;
    s_st.r_derated     = false;
    load_profile_health_from_store(id);
    sync_store_and_save();
    return true;
}

bool ChargerFsm_CmdSetCustomProfile(uint8_t slot, const CustomProfileData_t *data)
{
    if (slot > 1U || data == NULL) {
        return false;
    }
    /* Aktif sarjda ozel profil duzenlemeye izin verme */
    if (LtcCtrl_IsEnabled()) {
        return false;
    }
    if (data->v_abs_mv < 3000U || data->v_abs_mv > 29200U) {
        return false;
    }
    if (data->i_default_ma < 300U || data->i_default_ma > 2500U) {
        return false;
    }

    s_store.custom[slot] = *data;
    s_store.custom[slot].valid = 1U;
    ChargerConfig_ApplyCustomProfile(slot, &s_store.custom[slot]);
    if (s_st.profile_id == (BatteryProfileId_t)(PROFILE_CUSTOM_1 + slot)) {
        s_st.i_target_user = ChargerConfig_GetProfile(s_st.profile_id)->i_default;
    }
    sync_store_and_save();
    return true;
}

const CustomProfileData_t *ChargerFsm_GetCustomProfile(uint8_t slot)
{
    if (slot > 1U) {
        return NULL;
    }
    return &s_store.custom[slot];
}

bool ChargerFsm_CmdStartPsu(float volts, float amps)
{
    /* Lab PSU emniyet geregi sadece BENCH modunda calisir */
    if (s_st.mode != CHG_MODE_BENCH || s_st.state == CHG_STATE_FAULT) {
        return false;
    }
    if (volts < PSU_V_MIN_V || volts > PSU_V_MAX_V ||
        amps < PSU_I_MIN_A || amps > PSU_I_MAX_A) {
        return false;
    }

    s_psu_v_target = volts;
    s_psu_i_target = amps;
    s_st.v_target_active = volts;
    s_st.i_target_active = amps;
    s_reg_err_ms = 0U;

    if (s_st.state != CHG_STATE_PSU) {
        s_st.charged_ah = 0.0f;
        s_st.charged_wh = 0.0f;
        s_st.session_sec = 0U;
        s_st.diag = DIAG_OK;
        LtcCtrl_PresetVoltage(volts, LTC_LOW_VOUT_MIN_V, PSU_V_MAX_V);
        enter_state(CHG_STATE_PSU);
        LedUi_Beep(BUZZ_OK);
    }
    return true;
}

void ChargerFsm_CmdStopPsu(void)
{
    if (s_st.state == CHG_STATE_PSU) {
        LtcCtrl_Disable();
        s_st.i_target_active = 0.0f;
        s_st.v_target_active = 0.0f;
        enter_state(CHG_STATE_IDLE);
    }
}

bool ChargerFsm_CmdStartWakeup(WakeTarget_t tgt)
{
    if (s_st.mode != CHG_MODE_BENCH || s_st.state != CHG_STATE_IDLE) {
        return false;
    }
    s_wake_target = tgt;
    s_st.charged_ah = 0.0f;
    s_st.charged_wh = 0.0f;
    s_st.session_sec = 0U;
    s_st.diag = DIAG_OK;
    enter_state(CHG_STATE_WAKEUP);
    LedUi_Beep(BUZZ_OK);
    return true;
}

bool ChargerFsm_CmdCalCable(void)
{
    if (s_st.mode != CHG_MODE_BENCH || s_st.state != CHG_STATE_IDLE) {
        return false;
    }
    const AdcMeasurements_t *m = AdcSense_Get();
    /* Sadece cikis kisa devre (aku bagli degil, <0.6V) iken baslat */
    if (m->v_bat_raw > 0.60f) {
        return false;
    }
    enter_state(CHG_STATE_CAL_CABLE);
    LedUi_Beep(BUZZ_OK);
    return true;
}

bool ChargerFsm_CmdSetCableMohm(uint16_t mohm)
{
    if (mohm > 500U) {
        return false;
    }
    s_st.r_cable_mohm = mohm;
    AdcSense_SetCableMohm(mohm);
    sync_store_and_save();
    return true;
}

void ChargerFsm_CmdSetMute(bool mute)
{
    s_st.buzzer_mute = mute;
    sync_store_and_save();
}

uint32_t ChargerFsm_GetBlePin(void)
{
    if (s_store.ble_pin < BLE_PIN_MIN || s_store.ble_pin > BLE_PIN_MAX) {
        return BLE_DEFAULT_PIN;
    }
    return s_store.ble_pin;
}

bool ChargerFsm_CmdSetBlePin(uint32_t pin)
{
    if (pin < BLE_PIN_MIN || pin > BLE_PIN_MAX) {
        return false;
    }
    s_store.ble_pin = pin;
    sync_store_and_save();
    return true;
}

bool ChargerFsm_CmdManualPwm(float duty_pct)
{
    if (duty_pct < 0.0f || duty_pct > 100.0f || s_st.state == CHG_STATE_FAULT) {
        return false;
    }
    s_manual_pwm_pct = duty_pct;
    LtcCtrl_SetPwmPercent(s_manual_pwm_pct);
    LtcCtrl_Enable();
    enter_state(CHG_STATE_MANUAL_PWM);
    return true;
}

bool ChargerFsm_CmdManualRange(bool low_range)
{
    if (s_st.state != CHG_STATE_MANUAL_PWM) {
        return false;
    }
    LtcCtrl_SetRangeLow(low_range);
    return true;
}

void ChargerFsm_CmdManualPwmOff(void)
{
    if (s_st.state == CHG_STATE_MANUAL_PWM) {
        LtcCtrl_Disable();
        enter_state(CHG_STATE_IDLE);
    }
}

/* Akim tetikli, voltaj teyitli fis cekilme algilama (BULK / ABS / FLOAT).
 * Normal sarjda (>=15 mA) hic kesme yapmaz! Sadece <15 mA dusunce tek seferlik
 * 200ms PB0 duraklatip PA2 ile teyit eder; fis cekildiyse cikisi 0V yapar. */
static bool run_plug_presence_check(uint32_t dt_ms, const AdcMeasurements_t *m, const BatteryProfile_t *p)
{
    if (s_probe_blank_ms > 0U) {
        if (s_probe_blank_ms > dt_ms) s_probe_blank_ms -= dt_ms;
        else s_probe_blank_ms = 0U;
    }

    if (s_probe_active) {
        s_probe_ms += dt_ms;
        if (s_probe_ms >= PLUG_CHECK_PROBE_MS) {
            s_probe_active = false;
            s_probe_ms = 0U;
            if (m->v_bat_raw < (p->v_min_det * 0.5f)) {
                LtcCtrl_Disable();
                s_st.i_target_active = 0.0f;
                s_st.v_target_active = 0.0f;
                s_st.bat_type = BAT_TYPE_NONE;
                s_low_i_ms = 0U;
                s_low_i_confirmed_once = false;
                enter_state(is_vehicle_mode(s_st.mode) ? CHG_STATE_WAIT_BAT : CHG_STATE_IDLE);
                return true;
            }
            /* Aku hala takili -> PB0 ac ve 1.5sn toparlanma maskesi koy */
            LtcCtrl_Pause(false);
            s_low_i_ms = 0U;
            s_low_i_confirmed_once = true;
            s_probe_blank_ms = 1500U;
        }
        return false;
    }

    /* ABS'de aku takili oldugu 1 kez teyit edildiyse 3 dk bitene kadar tekrar kesme yapma! */
    if (s_st.state == CHG_STATE_ABSORPTION && s_low_i_confirmed_once) {
        return false;
    }

    if (s_probe_blank_ms > 0U) {
        return false;
    }

    if (m->i_bat < PLUG_CHECK_I_TRIG_A) {
        s_low_i_ms += dt_ms;
        uint32_t wait_need = s_low_i_confirmed_once ? PLUG_CHECK_RECHECK_MS : PLUG_CHECK_DELAY_MS;
        if (s_low_i_ms >= wait_need) {
            LtcCtrl_Pause(true);
            s_probe_active = true;
            s_probe_ms = 0U;
            s_low_i_ms = 0U;
        }
    } else {
        s_low_i_ms = 0U;
        /* Sadece gercek yuksek akima (>=150mA) cikinca tekrar 3sn hizli kontrolu kur */
        if (m->i_bat >= 0.15f) {
            s_low_i_confirmed_once = false;
        }
    }
    return false;
}

void ChargerFsm_Step(uint32_t dt_ms, const AdcMeasurements_t *m)
{
    s_st.state_ms += dt_ms;
    s_st.ign_high = (HAL_GPIO_ReadPin(CHG_IGN_PORT, CHG_IGN_PIN) == GPIO_PIN_SET);

    /* ------------------------------------------------------------------
     * 1. GLOBAL EMNIYET KONTROLLERI
     * ------------------------------------------------------------------ */
    if (m->i_bat > CHG_I_OVERCURRENT_A) {
        trigger_fault(FAULT_OVERCURRENT);
        return;
    }
    if (m->i_bat < CHG_I_REVERSE_FAULT_A) {
        trigger_fault(FAULT_REVERSE_CURRENT);
        return;
    }
    if (m->v_in > VIN_OVERVOLT_V) {
        trigger_fault(FAULT_VIN_HIGH);
        return;
    }
    if (m->temp_c > CHG_TEMP_FAULT_C || (m->ntc_ok && m->ntc_temp_c > CHG_NTC_FAULT_C)) {
        trigger_fault(FAULT_OVERTEMP);
        return;
    }

    bool hot_now = (m->temp_c > CHG_TEMP_DERATE_C) || (m->ntc_ok && m->ntc_temp_c > CHG_NTC_DERATE_C);
    bool cool_now = (m->temp_c < (CHG_TEMP_DERATE_C - 8.0f)) &&
                    (!m->ntc_ok || m->ntc_temp_c < (CHG_NTC_DERATE_C - 6.0f));
    if (hot_now) {
        s_st.thermal_derated = true;
    } else if (cool_now) {
        s_st.thermal_derated = false;
    }

    const BatteryProfile_t *p = ChargerConfig_GetProfile(s_st.profile_id);
    s_st.soc_pct = estimate_soc(m, p);

    bool charging_active = (s_st.state == CHG_STATE_SOFT_START ||
                            s_st.state == CHG_STATE_HEALTH_TEST ||
                            s_st.state == CHG_STATE_BULK ||
                            s_st.state == CHG_STATE_ABSORPTION ||
                            s_st.state == CHG_STATE_FLOAT);

    bool output_powered = (charging_active || s_st.state == CHG_STATE_PSU ||
                           s_st.state == CHG_STATE_WAKEUP || s_st.state == CHG_STATE_CAL_CABLE);

    /* Lityum soguk sarj kilidi (< +2.0 C) */
    if (charging_active && p->chemistry == CHEM_LITHIUM &&
        m->ntc_ok && m->ntc_temp_c < LITHIUM_MIN_CHARGE_TEMP_C) {
        trigger_fault(FAULT_COLD_LITHIUM);
        return;
    }

    if (charging_active || s_st.state == CHG_STATE_WAIT_BAT) {
        if (charging_active && m->v_bat > p->v_ov) {
            trigger_fault(FAULT_BAT_OVERVOLT);
            return;
        }

        if (s_st.mode == CHG_MODE_CAR) {
            if (m->v_in < CAR_VIN_STOP_V) {
                s_car_low_ms += dt_ms;
                if (s_car_low_ms >= CAR_STOP_DELAY_MS) {
                    LtcCtrl_Disable();
                    s_car_ok_ms = s_car_steady_ms = s_car_low_ms = 0U;
                    enter_state(CHG_STATE_WAIT_CAR);
                    return;
                }
            } else {
                s_car_low_ms = 0U;
            }
        } else if (s_st.mode == CHG_MODE_TRANSIT) {
            /* 2025 Ford Transit Akilli Alternator izleyici:
             * Otobanda 12.3-12.6V seyri kesmez; <12.2V (10dk) veya <11.9V (15sn) durur */
            if (m->v_in >= TRANSIT_VIN_LOW_CRUISE_V || m->v_in >= TRANSIT_VIN_PULSE_V || s_st.ign_high) {
                s_transit_alt_ms = 0U;
            } else {
                s_transit_alt_ms += dt_ms;
            }

            if (s_st.ign_high) {
                s_transit_used_ign = true;
            }

            bool ign_dropped = (s_transit_used_ign && !s_st.ign_high);
            if (m->v_in < TRANSIT_VIN_HARD_STOP_V || ign_dropped) {
                s_car_low_ms += dt_ms;
                if (s_car_low_ms >= TRANSIT_LOW_STOP_MS) {
                    LtcCtrl_Disable();
                    s_car_ok_ms = s_car_steady_ms = s_car_low_ms = s_transit_alt_ms = 0U;
                    s_transit_used_ign = false;
                    enter_state(CHG_STATE_WAIT_CAR);
                    return;
                }
            } else {
                s_car_low_ms = 0U;
            }

            if (s_transit_alt_ms >= TRANSIT_LOW_CRUISE_MS) {
                LtcCtrl_Disable();
                s_car_ok_ms = s_car_steady_ms = s_car_low_ms = s_transit_alt_ms = 0U;
                enter_state(CHG_STATE_WAIT_CAR);
                return;
            }
        } else if (charging_active) {
            if (m->v_in < BENCH_VIN_MIN_V) {
                s_bench_low_ms += dt_ms;
                if (s_bench_low_ms >= 500U) {
                    trigger_fault(FAULT_VIN_LOW);
                    return;
                }
            } else {
                s_bench_low_ms = 0U;
            }
        }
    } else if (s_st.state == CHG_STATE_PSU || s_st.state == CHG_STATE_WAKEUP ||
               s_st.state == CHG_STATE_CAL_CABLE) {
        if (m->v_in < BENCH_VIN_MIN_V) {
            s_bench_low_ms += dt_ms;
            if (s_bench_low_ms >= 500U) {
                trigger_fault(FAULT_VIN_LOW);
                return;
            }
        } else {
            s_bench_low_ms = 0U;
        }
    } else {
        s_bench_low_ms = 0U;
    }

    /* Katman 3: 500ms Regulasyon Takip Bekcisi (BULK / ABS / FLOAT / PSU) */
    if (!s_probe_active && s_probe_blank_ms == 0U &&
        (s_st.state == CHG_STATE_BULK || s_st.state == CHG_STATE_ABSORPTION ||
         s_st.state == CHG_STATE_FLOAT || s_st.state == CHG_STATE_PSU) &&
        s_st.state_ms >= 1500U) {
        float v_chk = (s_st.state == CHG_STATE_PSU) ? m->v_bat_raw : m->v_bat;
        bool i_over = (m->i_bat > (s_st.i_target_active + REG_ERR_I_MARGIN_A));
        bool v_over = (v_chk > (s_st.v_target_active + REG_ERR_V_MARGIN_V)) &&
                      (m->i_bat > 0.12f) &&
                      !(s_st.state == CHG_STATE_FLOAT && s_st.state_ms < 10000U);
        if (i_over || v_over) {
            s_reg_err_ms += dt_ms;
            if (s_reg_err_ms >= REG_ERR_CONFIRM_MS) {
                trigger_fault(FAULT_REG_ERROR);
                return;
            }
        } else {
            s_reg_err_ms = 0U;
        }
    } else {
        s_reg_err_ms = 0U;
    }

    /* Kapasite (Ah/Wh) ve sure sayaci */
    if (output_powered && s_st.state != CHG_STATE_CAL_CABLE) {
        float dt_h = (float)dt_ms / 3600000.0f;
        if (m->i_bat > 0.02f) {
            s_st.charged_ah += m->i_bat * dt_h;
            s_st.charged_wh += (m->i_bat * m->v_bat) * dt_h;
        }
        s_sec_accum_ms += dt_ms;
        if (s_sec_accum_ms >= 1000U) {
            s_sec_accum_ms -= 1000U;
            s_st.session_sec++;
        }
    }

    float eff_i      = calc_effective_current(p);
    float v_abs_comp = calc_comp_voltage(p->v_abs, p, m);
    float v_flt_comp = calc_comp_voltage(p->v_float, p, m);

    /* ------------------------------------------------------------------
     * 2. DURUM MAKINESI (FSM)
     * ------------------------------------------------------------------ */
    switch (s_st.state) {
    case CHG_STATE_IDLE:
        LtcCtrl_Disable();
        s_st.i_target_active = 0.0f;
        s_st.v_target_active = 0.0f;
        s_st.bat_type = detect_battery_type(m->v_bat, p);
        if (s_st.bat_type != BAT_TYPE_NONE) {
            s_st.v_ocv = m->v_bat;
        }
        break;

    case CHG_STATE_DONE:
        /* Lityum tam dolu: cikis tamamen kesili, aku sokulup degistirilirse IDLE'a don */
        LtcCtrl_Disable();
        s_st.i_target_active = 0.0f;
        s_st.v_target_active = 0.0f;
        if (m->v_bat < (p->v_min_det * 0.5f)) {
            enter_state(is_vehicle_mode(s_st.mode) ? CHG_STATE_WAIT_CAR : CHG_STATE_IDLE);
        }
        break;

    case CHG_STATE_WAIT_CAR: {
        LtcCtrl_Disable();
        s_st.i_target_active = 0.0f;
        s_st.v_target_active = 0.0f;
        s_st.bat_type = detect_battery_type(m->v_bat, p);
        if (s_st.bat_type != BAT_TYPE_NONE) {
            s_st.v_ocv = m->v_bat;
        }

        bool ready_to_start = false;
        if (s_st.mode == CHG_MODE_TRANSIT) {
            /* Hizli baslatma: >13.2V veya IGN_IN 3 sn */
            if ((s_st.ign_high && m->v_in >= 12.00f) || (m->v_in >= TRANSIT_VIN_FAST_START_V)) {
                s_car_ok_ms += dt_ms;
            } else {
                s_car_ok_ms = 0U;
            }
            /* Sabit canli priz baslatma: >=12.3V 15 sn */
            if (m->v_in >= TRANSIT_VIN_STEADY_START_V) {
                s_car_steady_ms += dt_ms;
            } else {
                s_car_steady_ms = 0U;
            }
            ready_to_start = (s_car_ok_ms >= TRANSIT_FAST_START_MS) ||
                             (s_car_steady_ms >= TRANSIT_STEADY_START_MS);
        } else {
            if (m->v_in >= CAR_VIN_START_V) {
                s_car_ok_ms += dt_ms;
            } else {
                s_car_ok_ms = 0U;
            }
            ready_to_start = (s_car_ok_ms >= CAR_START_DELAY_MS);
        }

        if (ready_to_start) {
            s_car_ok_ms = s_car_steady_ms = s_transit_alt_ms = 0U;
            s_transit_used_ign = s_st.ign_high;
            s_st.charged_ah = 0.0f;
            s_st.charged_wh = 0.0f;
            s_st.session_sec = 0U;
            s_st.diag = DIAG_OK;
            s_st.r_derated = false;
            s_health_only = false;
            s_health_done = false;
            s_skip_to_float = false;
            s_session_counted = false;
            enter_state(CHG_STATE_DETECT);
        }
        break;
    }

    case CHG_STATE_WAIT_BAT:
        /* Arac acik, cikis 0V guvenli; Liftkar geri takilinca 2sn onay ile otomatik basla */
        LtcCtrl_Disable();
        s_st.i_target_active = 0.0f;
        s_st.v_target_active = 0.0f;
        s_st.bat_type = detect_battery_type(m->v_bat, p);
        if (s_st.bat_type != BAT_TYPE_NONE) {
            s_st.v_ocv = m->v_bat;
            s_wait_bat_ms += dt_ms;
            if (s_wait_bat_ms >= WAIT_BAT_PLUG_DEBOUNCE_MS) {
                s_st.charged_ah = 0.0f;
                s_st.charged_wh = 0.0f;
                s_st.session_sec = 0U;
                s_st.diag = DIAG_OK;
                s_st.r_derated = false;
                s_health_only = false;
                s_health_done = false;
                s_skip_to_float = false;
                s_session_counted = false;
                enter_state(CHG_STATE_DETECT);
            }
        } else {
            s_wait_bat_ms = 0U;
        }
        break;

    case CHG_STATE_DETECT:
        LtcCtrl_Disable();
        if (s_st.state_ms < 250U) {
            break;
        }
        /* LTC3780 kesin kapaliyken (0A) INA240 sifir noktasini tazele */
        if (!s_soft_enabled) {
            AdcSense_CalibrateZero();
            s_soft_enabled = true;
        }
        if (m->v_in < BENCH_VIN_MIN_V) {
            if (is_vehicle_mode(s_st.mode)) {
                enter_state(CHG_STATE_WAIT_CAR);
            } else {
                trigger_fault(FAULT_VIN_LOW);
            }
            break;
        }
        /* Lityum soguk sarj kilidi kontrolu */
        if (p->chemistry == CHEM_LITHIUM && m->ntc_ok && m->ntc_temp_c < LITHIUM_MIN_CHARGE_TEMP_C) {
            trigger_fault(FAULT_COLD_LITHIUM);
            break;
        }

        s_st.bat_type = detect_battery_type(m->v_bat, p);
        if (s_st.bat_type != BAT_TYPE_NONE) {
            s_st.v_ocv = m->v_bat;
            match_profile_to_battery(s_st.bat_type);
            p = ChargerConfig_GetProfile(s_st.profile_id);
            /* Arac modunda AGM zaten >%95 doluysa (>=26.6V / >=12.8V) gereksiz 28.8V ABS yapma! */
            s_skip_to_float = (is_vehicle_mode(s_st.mode) && !s_health_only &&
                               p->chemistry == CHEM_LEAD_ACID && p->v_float > 0.5f &&
                               m->v_bat >= (p->v_float - 0.80f));
            enter_state(CHG_STATE_SOFT_START);
        } else {
            if (is_vehicle_mode(s_st.mode) && !s_health_only) {
                enter_state(CHG_STATE_WAIT_BAT);
            } else {
                trigger_fault(FAULT_NO_BATTERY);
            }
        }
        break;

    case CHG_STATE_SOFT_START:
        if (!s_soft_enabled) {
            LtcCtrl_PresetVoltage(m->v_bat, p->v_min_cmd, p->v_max_cmd);
            if (s_st.state_ms >= 60U) {
                LtcCtrl_Enable();
                s_soft_enabled = true;
            }
        } else {
            float v_ss_tgt = s_skip_to_float ? v_flt_comp : v_abs_comp;
            float ramp_t = (float)(s_st.state_ms - 60U) / 1500.0f;
            if (ramp_t > 1.0f) ramp_t = 1.0f;
            float i_goal = (s_health_only || s_skip_to_float) ? 0.35f : eff_i;
            float i_ramp = 0.20f + ramp_t * (i_goal - 0.20f);
            if (i_ramp < 0.20f) i_ramp = 0.20f;

            s_st.v_target_active = v_ss_tgt;
            s_st.i_target_active = i_ramp;
            LtcCtrl_RegulateStep(m->v_bat, m->i_bat, v_ss_tgt, i_ramp, p->v_min_cmd, p->v_max_cmd);

            if (s_skip_to_float && s_st.state_ms >= 460U) {
                s_skip_to_float = false;
                enter_state(CHG_STATE_FLOAT);
            } else if (!s_skip_to_float && s_st.state_ms >= (s_health_only ? 600U : 1560U)) {
                if (!s_health_done) {
                    enter_state(CHG_STATE_HEALTH_TEST);
                } else {
                    enter_state(CHG_STATE_BULK);
                }
            }
        }
        break;

    case CHG_STATE_HEALTH_TEST: {
        float i_low  = 0.35f;
        float i_cap  = (p->capacity_ah >= 15.0f) ? 2.20f : 1.50f;
        float i_high = eff_i;
        if (i_high < 1.20f) i_high = 1.20f;
        if (i_high > i_cap) i_high = i_cap;
        if (s_st.thermal_derated && i_high > 1.00f) i_high = 1.00f;

        if (s_st.state_ms < 1200U) {
            s_st.v_target_active = v_abs_comp;
            s_st.i_target_active = i_low;
            LtcCtrl_RegulateStep(m->v_bat, m->i_bat, v_abs_comp, i_low, p->v_min_cmd, p->v_max_cmd);
            if (s_st.state_ms >= 900U) {
                s_ht_v1_sum += m->v_bat; /* Kablo direnci dusulmus aku terminali! */
                s_ht_i1_sum += m->i_bat;
                s_ht_n1++;
            }
        } else if (s_st.state_ms < 2400U) {
            s_st.v_target_active = v_abs_comp;
            s_st.i_target_active = i_high;
            LtcCtrl_RegulateStep(m->v_bat, m->i_bat, v_abs_comp, i_high, p->v_min_cmd, p->v_max_cmd);
            if (s_st.state_ms >= 2100U) {
                s_ht_v2_sum += m->v_bat;
                s_ht_i2_sum += m->i_bat;
                s_ht_n2++;
            }
        } else {
            if (s_ht_n1 > 0U && s_ht_n2 > 0U) {
                float v1 = s_ht_v1_sum / (float)s_ht_n1;
                float i1 = s_ht_i1_sum / (float)s_ht_n1;
                float v2 = s_ht_v2_sum / (float)s_ht_n2;
                float i2 = s_ht_i2_sum / (float)s_ht_n2;
                float di = i2 - i1;
                float dv = v2 - v1;

                /* Dolu aku korumasi: V2 gazlanma/CV duvarina (v_abs - 0.35V) dayandiysa
                 * veya aku zaten >%90 doluysa (OCV >= v_float - 0.85V) ve polarizasyonla
                 * yuksek R_ic veriyorsa sahte ZAYIF yazma -> FULL_SKIP! */
                bool hit_cv_wall = (v2 >= (v_abs_comp - 0.35f));
                bool bat_full_ocv = (p->chemistry == CHEM_LEAD_ACID && p->v_float > 0.5f &&
                                     s_st.v_ocv >= (p->v_float - 0.85f));
                float r_calc = (di >= 0.25f && dv > 0.005f) ? ((dv / di) * 1000.0f) : 0.0f;
                bool full_polarized = (bat_full_ocv && r_calc > (p->r_good_mohm * 1.6f));

                if (!hit_cv_wall && !full_polarized && di >= 0.25f && dv > 0.005f) {
                    float r_mohm = clampf(r_calc, 10.0f, 2500.0f);
                    s_st.r_int_mohm = (uint16_t)(r_mohm + 0.5f);
                    s_st.soh_pct    = calc_soh_from_r(r_mohm, p);

                    /* Kucuk / cok yasli aku koruma freni (profile uyumlu %90 r_bad esigi) */
                    float r_brake_th = p->r_bad_mohm * 0.90f;
                    if (r_mohm > r_brake_th && s_st.i_target_user > 1.20f) {
                        s_st.r_derated = true;
                        s_st.diag = DIAG_R_DERATED;
                    } else if (s_st.soh_pct < 45U) {
                        s_st.diag = DIAG_WEAK_HIGH_R;
                    } else if (s_st.soh_pct < 75U) {
                        s_st.diag = DIAG_AGING;
                    } else {
                        s_st.diag = DIAG_OK;
                    }
                    sync_store_and_save();
                    log_to_spiflash(m);
                } else {
                    s_st.diag = DIAG_BAT_FULL_SKIP;
                }
            }
            s_health_done = true;

            if (s_health_only) {
                s_health_only = false;
                LtcCtrl_Disable();
                LedUi_Beep(BUZZ_DONE);
                enter_state(is_vehicle_mode(s_st.mode) ? CHG_STATE_WAIT_CAR : CHG_STATE_IDLE);
            } else {
                enter_state(CHG_STATE_BULK);
            }
        }
        break;
    }

    case CHG_STATE_BULK:
        if (run_plug_presence_check(dt_ms, m, p)) {
            break;
        }
        s_st.v_target_active = v_abs_comp;
        s_st.i_target_active = eff_i;
        LtcCtrl_RegulateStep(m->v_bat, m->i_bat, v_abs_comp, eff_i, p->v_min_cmd, p->v_max_cmd);

        if (!s_probe_active && m->v_bat >= (v_abs_comp - 0.06f)) {
            if (p->chemistry == CHEM_LEAD_ACID &&
                s_st.v_ocv > 1.0f && s_st.v_ocv < p->v_discharged &&
                s_st.state_ms < 240000U && s_st.charged_ah < (p->capacity_ah * 0.03f)) {
                s_st.diag = DIAG_SULFATED;
                if (s_st.soh_pct == 255U || s_st.soh_pct > 45U) {
                    s_st.soh_pct = 45U;
                }
                sync_store_and_save();
            }
            enter_state(CHG_STATE_ABSORPTION);
        } else if (s_st.state_ms >= (BULK_TIMEOUT_SEC * 1000U)) {
            trigger_fault(FAULT_TIMEOUT);
        }
        break;

    case CHG_STATE_ABSORPTION: {
        if (run_plug_presence_check(dt_ms, m, p)) {
            break;
        }
        s_st.v_target_active = v_abs_comp;
        s_st.i_target_active = eff_i;
        LtcCtrl_RegulateStep(m->v_bat, m->i_bat, v_abs_comp, eff_i, p->v_min_cmd, p->v_max_cmd);

        /* Termal kacak izleyici: 10 sn yavas EMA ile takip et (anlik soket/kablo oynamasi
         * s_abs_min_i degerini asla bozamaz!) */
        if (!s_probe_active) {
            if (s_st.state_ms <= CONTROL_LOOP_PERIOD_MS * 2U || s_abs_i_slow <= 0.001f) {
                s_abs_i_slow = m->i_bat;
            } else {
                s_abs_i_slow = 0.998f * s_abs_i_slow + 0.002f * m->i_bat;
            }
        }

        if (!s_probe_active && s_st.state_ms >= 180000U) {
            if (s_abs_i_slow < s_abs_min_i) {
                s_abs_min_i = s_abs_i_slow;
                s_runaway_ms = 0U;
            } else if (s_abs_i_slow > (s_abs_min_i + 0.22f)) {
                s_runaway_ms += dt_ms;
                if (s_runaway_ms >= 120000U) {
                    s_st.diag = DIAG_CELL_RUNAWAY;
                    trigger_fault(FAULT_THERMAL_RUNAWAY);
                    break;
                }
            } else {
                s_runaway_ms = 0U;
            }
        }

        uint32_t tail_need = (p->chemistry == CHEM_LITHIUM) ? ABS_TAIL_CONFIRM_LI_MS : ABS_TAIL_CONFIRM_MS;
        bool abs_done = false;

        if (!s_probe_active && s_probe_blank_ms == 0U) {
            if (m->i_bat <= p->i_tail) {
                s_tail_ms += dt_ms;
                if (s_tail_ms >= tail_need) {
                    abs_done = true;
                }
            } else if (m->i_bat > (p->i_tail + 0.03f)) {
                s_tail_ms = 0U;
            }
        }

        if (abs_done || s_st.state_ms >= (ABS_TIMEOUT_SEC * 1000U)) {
            if (!s_session_counted) {
                s_st.session_count++;
                s_session_counted = true;
                sync_store_and_save();
                log_to_spiflash(m);
            }
            LedUi_Beep(BUZZ_DONE);
            if (p->v_float < 0.50f) {
                /* Lityum / Tam Kesme modu */
                LtcCtrl_Disable();
                enter_state(CHG_STATE_DONE);
            } else {
                enter_state(CHG_STATE_FLOAT);
            }
        }
        break;
    }

    case CHG_STATE_FLOAT: {
        if (run_plug_presence_check(dt_ms, m, p)) {
            break;
        }
        /* Float'ta akunun 14.4->13.6V yavas inisi sirasinda PWM'in 8.4V/Alt Kademeye
         * cakilmasini (windup) engelle: en fazla v_float - 0.50V'a kadar in */
        float v_flt_min = v_flt_comp - 0.50f;
        if (v_flt_min < p->v_min_cmd) {
            v_flt_min = p->v_min_cmd;
        }
        s_st.v_target_active = v_flt_comp;
        s_st.i_target_active = eff_i;
        LtcCtrl_RegulateStep(m->v_bat, m->i_bat, v_flt_comp, eff_i, v_flt_min, p->v_max_cmd);

        if (s_st.state_ms >= 180000U) {
            if (m->i_bat > (p->i_tail * 1.15f)) {
                s_high_flt_ms += dt_ms;
                if (s_high_flt_ms >= 60000U && s_st.diag == DIAG_OK) {
                    s_st.diag = DIAG_HIGH_FLOAT;
                }
            } else {
                s_high_flt_ms = 0U;
            }
        }

        if (!s_probe_active && (m->v_bat < p->v_rebulk || m->i_bat > (p->i_tail * 3.0f))) {
            s_rebulk_ms += dt_ms;
            if (s_rebulk_ms >= 10000U) {
                s_health_done = false;
                enter_state(CHG_STATE_BULK);
            }
        } else if (!s_probe_active) {
            s_rebulk_ms = 0U;
        }
        break;
    }

    case CHG_STATE_WAKEUP: {
        float v_wake = 12.50f;
        float v_ready = 10.50f;
        if (s_wake_target == WAKE_TARGET_24V) {
            v_wake  = 24.50f;
            v_ready = 20.50f;
        } else if (s_wake_target == WAKE_TARGET_LI) {
            v_wake  = (p->chemistry == CHEM_LITHIUM) ? p->v_abs : 13.20f;
            v_ready = (p->chemistry == CHEM_LITHIUM) ? p->v_min_det : 10.50f;
        }

        if (!s_soft_enabled) {
            float v_start = (m->v_bat > 0.8f) ? m->v_bat : 0.80f;
            LtcCtrl_PresetVoltage(v_start, LTC_LOW_VOUT_MIN_V, v_wake);
            if (s_st.state_ms >= 80U) {
                LtcCtrl_Enable();
                s_soft_enabled = true;
            }
            break;
        }

        s_st.v_target_active = v_wake;
        s_st.i_target_active = 0.20f;
        LtcCtrl_RegulateStep(m->v_bat, m->i_bat, v_wake, 0.20f, LTC_LOW_VOUT_MIN_V, v_wake);

        if (s_wake_target == WAKE_TARGET_LI) {
            /* 15 sn nazik BMS uyandirma darbesi -> dur ve kullaniciya bildir */
            if (s_st.state_ms >= WAKEUP_LI_PULSE_MS) {
                LtcCtrl_Disable();
                LedUi_Beep(BUZZ_DONE);
                enter_state(CHG_STATE_IDLE);
            }
        } else {
            if (m->v_bat >= v_ready) {
                s_wake_ok_ms += dt_ms;
                if (s_wake_ok_ms >= 10000U) {
                    /* Aku uyandi! Otomatik normal sarja devret */
                    s_health_done = false;
                    enter_state(CHG_STATE_DETECT);
                }
            } else {
                s_wake_ok_ms = 0U;
            }
            if (s_st.state_ms >= (WAKEUP_TIMEOUT_SEC * 1000U)) {
                trigger_fault(FAULT_TIMEOUT);
            }
        }
        break;
    }

    case CHG_STATE_PSU:
        if (!s_soft_enabled) {
            LtcCtrl_PresetVoltage(s_psu_v_target, LTC_LOW_VOUT_MIN_V, PSU_V_MAX_V);
            if (s_st.state_ms >= 60U) {
                LtcCtrl_Enable();
                s_soft_enabled = true;
            }
            break;
        }
        if (m->v_bat_raw > 30.20f) {
            trigger_fault(FAULT_BAT_OVERVOLT);
            break;
        }
        s_st.v_target_active = s_psu_v_target;
        s_st.i_target_active = s_psu_i_target;
        /* Lab PSU'da cikis terminali voltaji olarak ham voltaji regule et */
        LtcCtrl_RegulateStep(m->v_bat_raw, m->i_bat,
                             s_psu_v_target, s_psu_i_target,
                             LTC_LOW_VOUT_MIN_V, PSU_V_MAX_V);
        break;

    case CHG_STATE_CAL_CABLE: {
        /* 2 kademeli otomatik kablo direnci (R_cable) olcumu: 0.40A ve 1.80A (Alt kademe) */
        if (!s_soft_enabled) {
            /* -1.2V komut (~%82 PWM) ile 390k'da gercek ~0V'dan basla, gerekirse %100 PWM'e kadar inebilsin */
            LtcCtrl_PresetVoltage(-1.20f, LTC_LOW_VOUT_MIN_V, 2.20f);
            if (s_st.state_ms >= 80U) {
                LtcCtrl_Enable();
                s_soft_enabled = true;
            }
            break;
        }

        /* Klipler aciksa (voltaj >1.8V firlarsa) iptal et */
        if (m->v_bat_raw > 1.80f) {
            LtcCtrl_Disable();
            BleProto_SendText("ERR:SHORT_CLIPS\n");
            LedUi_Beep(BUZZ_FAULT);
            enter_state(CHG_STATE_IDLE);
            break;
        }

        if (s_st.state_ms < 800U) {
            s_st.v_target_active = 1.80f;
            s_st.i_target_active = 0.40f;
            LtcCtrl_RegulateStep(m->v_bat_raw, m->i_bat, 1.80f, 0.40f, LTC_LOW_VOUT_MIN_V, 2.00f);
            if (s_st.state_ms >= 550U) {
                s_ht_v1_sum += m->v_bat_raw;
                s_ht_i1_sum += m->i_bat;
                s_ht_n1++;
            }
        } else if (s_st.state_ms < 1600U) {
            s_st.v_target_active = 1.80f;
            s_st.i_target_active = 1.80f;
            LtcCtrl_RegulateStep(m->v_bat_raw, m->i_bat, 1.80f, 1.80f, LTC_LOW_VOUT_MIN_V, 2.00f);
            if (s_st.state_ms >= 1300U) {
                s_ht_v2_sum += m->v_bat_raw;
                s_ht_i2_sum += m->i_bat;
                s_ht_n2++;
            }
        } else {
            LtcCtrl_Disable();
            if (s_ht_n1 > 0U && s_ht_n2 > 0U) {
                float v1 = s_ht_v1_sum / (float)s_ht_n1;
                float i1 = s_ht_i1_sum / (float)s_ht_n1;
                float v2 = s_ht_v2_sum / (float)s_ht_n2;
                float i2 = s_ht_i2_sum / (float)s_ht_n2;
                float di = i2 - i1;
                float dv = v2 - v1;
                if (di >= 0.50f && dv >= 0.002f) {
                    float rm = clampf((dv / di) * 1000.0f, 5.0f, 400.0f);
                    s_st.r_cable_mohm = (uint16_t)(rm + 0.5f);
                    AdcSense_SetCableMohm(s_st.r_cable_mohm);
                    sync_store_and_save();
                    char msg[40];
                    snprintf(msg, sizeof(msg), "OK:CALCABLE=%u\n", (unsigned int)s_st.r_cable_mohm);
                    BleProto_SendText(msg);
                    LedUi_Beep(BUZZ_DONE);
                } else {
                    BleProto_SendText("ERR:CAL_LOW_DELTA\n");
                    LedUi_Beep(BUZZ_FAULT);
                }
            } else {
                BleProto_SendText("ERR:CAL_FAIL\n");
            }
            enter_state(CHG_STATE_IDLE);
        }
        break;
    }

    case CHG_STATE_MANUAL_PWM:
        if (m->v_bat_raw > 30.20f) {
            trigger_fault(FAULT_BAT_OVERVOLT);
            break;
        }
        LtcCtrl_SetPwmPercent(s_manual_pwm_pct);
        break;

    case CHG_STATE_FAULT:
    default:
        LtcCtrl_Disable();
        /* Arac/Transit modunda gecici soket darbesi (OVERCUR / REG_ERR) 30sn sonra en fazla 2 kez oto-toparlar */
        if (is_vehicle_mode(s_st.mode) && s_fault_retries < 2U && s_st.state_ms >= 30000U &&
            (s_st.fault == FAULT_OVERCURRENT || s_st.fault == FAULT_REG_ERROR)) {
            s_fault_retries++;
            s_st.fault = FAULT_NONE;
            enter_state(CHG_STATE_WAIT_BAT);
        }
        break;
    }
}

const ChargerStatus_t *ChargerFsm_GetStatus(void)
{
    return &s_st;
}

const char *ChargerFsm_StateStr(ChargerState_t st)
{
    switch (st) {
    case CHG_STATE_IDLE:        return "IDLE";
    case CHG_STATE_WAIT_CAR:    return "WAIT_CAR";
    case CHG_STATE_WAIT_BAT:    return "WAIT_BAT";
    case CHG_STATE_DETECT:      return "DETECT";
    case CHG_STATE_SOFT_START:  return "SOFT";
    case CHG_STATE_HEALTH_TEST: return "HEALTH";
    case CHG_STATE_BULK:        return "BULK";
    case CHG_STATE_ABSORPTION:  return "ABS";
    case CHG_STATE_FLOAT:       return "FLOAT";
    case CHG_STATE_DONE:        return "DONE";
    case CHG_STATE_WAKEUP:      return "WAKEUP";
    case CHG_STATE_PSU:         return "PSU";
    case CHG_STATE_CAL_CABLE:   return "CALCABLE";
    case CHG_STATE_MANUAL_PWM:  return "MAN_PWM";
    case CHG_STATE_FAULT:       return "FAULT";
    default:                    return "UNK";
    }
}

const char *ChargerFsm_FaultStr(ChargerFault_t flt)
{
    switch (flt) {
    case FAULT_NONE:            return "NONE";
    case FAULT_OVERCURRENT:     return "OVERCUR";
    case FAULT_REVERSE_CURRENT: return "REVCUR";
    case FAULT_BAT_OVERVOLT:    return "BAT_OV";
    case FAULT_VIN_LOW:         return "VIN_LOW";
    case FAULT_VIN_HIGH:        return "VIN_HIGH";
    case FAULT_OVERTEMP:        return "OVERTMP";
    case FAULT_NO_BATTERY:      return "NO_BAT";
    case FAULT_TIMEOUT:         return "TIMEOUT";
    case FAULT_THERMAL_RUNAWAY: return "RUNAWAY";
    case FAULT_COLD_LITHIUM:    return "COLD_LI";
    case FAULT_REG_ERROR:       return "REG_ERR";
    default:                    return "ERR";
    }
}

const char *ChargerFsm_BatStr(BatteryType_t bt)
{
    switch (bt) {
    case BAT_TYPE_12V:    return "12V";
    case BAT_TYPE_24V:    return "24V";
    case BAT_TYPE_CUSTOM: return "CUST";
    default:              return "NONE";
    }
}

const char *ChargerFsm_ModeStr(ChargerMode_t md)
{
    switch (md) {
    case CHG_MODE_CAR:     return "CAR";
    case CHG_MODE_TRANSIT: return "TRANSIT";
    default:               return "BENCH";
    }
}

const char *ChargerFsm_DiagStr(BatteryDiag_t dg)
{
    switch (dg) {
    case DIAG_OK:            return "OK";
    case DIAG_AGING:         return "AGING";
    case DIAG_WEAK_HIGH_R:   return "HIGH_R";
    case DIAG_SULFATED:      return "SULFATED";
    case DIAG_HIGH_FLOAT:    return "HI_FLOAT";
    case DIAG_CELL_RUNAWAY:  return "RUNAWAY";
    case DIAG_BAT_FULL_SKIP: return "FULL_SKIP";
    case DIAG_R_DERATED:     return "R_BRAKE";
    default:                 return "OK";
    }
}

const char *ChargerFsm_ProfileStr(BatteryProfileId_t id)
{
    return ChargerConfig_GetProfile(id)->code;
}
