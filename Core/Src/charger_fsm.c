#include "charger_fsm.h"
#include "ltc3780_ctrl.h"
#include "flash_store.h"

static ChargerStatus_t  s_st;
static StoredSettings_t s_store;

static uint32_t s_car_ok_ms     = 0;
static uint32_t s_car_low_ms    = 0;
static uint32_t s_tail_ms       = 0;
static uint32_t s_rebulk_ms     = 0;
static uint32_t s_sec_accum_ms  = 0;
static bool     s_soft_enabled  = false;
static float    s_manual_pwm_pct = 100.0f;

/* Akim basamakli ic direnc (R_ic) olcum degiskenleri */
static bool     s_health_only   = false;  /* True ise test bitince IDLE'a don */
static bool     s_health_done   = false;  /* Bu oturumda R_ic olculdu mu */
static float    s_ht_v1_sum     = 0.0f;
static float    s_ht_i1_sum     = 0.0f;
static uint16_t s_ht_n1         = 0U;
static float    s_ht_v2_sum     = 0.0f;
static float    s_ht_i2_sum     = 0.0f;
static uint16_t s_ht_n2         = 0U;

/* ABS termal kacak & Float yuksek akim izleyici */
static float    s_abs_min_i     = 99.0f;
static uint32_t s_runaway_ms    = 0U;
static uint32_t s_high_flt_ms   = 0U;
static bool     s_session_counted = false;

static void sync_store_and_save(void)
{
    s_store.mode          = (uint8_t)s_st.mode;
    s_store.profile_id    = (uint8_t)s_st.profile_id;
    s_store.i_target_ma   = (uint16_t)(s_st.i_target_user * 1000.0f + 0.5f);
    s_store.session_count = s_st.session_count;
    if (s_st.profile_id < PROFILE_COUNT) {
        s_store.last_r_mohm[s_st.profile_id]  = s_st.r_int_mohm;
        s_store.last_soh_pct[s_st.profile_id] = s_st.soh_pct;
    }
    FlashStore_Save(&s_store);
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
    s_st.state_ms  = 0;
    s_tail_ms      = 0;
    s_rebulk_ms    = 0;
    s_soft_enabled = false;
    if (next == CHG_STATE_HEALTH_TEST) {
        s_ht_v1_sum = s_ht_i1_sum = 0.0f;
        s_ht_v2_sum = s_ht_i2_sum = 0.0f;
        s_ht_n1 = s_ht_n2 = 0U;
    } else if (next == CHG_STATE_ABSORPTION) {
        s_abs_min_i  = 99.0f;
        s_runaway_ms = 0U;
    } else if (next == CHG_STATE_FLOAT) {
        s_high_flt_ms = 0U;
    }
}

static void trigger_fault(ChargerFault_t flt)
{
    LtcCtrl_Disable();
    s_st.fault = flt;
    s_health_only = false;
    enter_state(CHG_STATE_FAULT);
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
    float soh = 100.0f - ratio * 75.0f; /* r_good=100%, r_bad=25% */
    return (uint8_t)(soh + 0.5f);
}

static uint8_t estimate_soc(const AdcMeasurements_t *m, const BatteryProfile_t *p)
{
    if (s_st.bat_type == BAT_TYPE_NONE) {
        return 0U;
    }
    if (s_st.state == CHG_STATE_FLOAT) {
        return 100U;
    }
    if (s_st.state == CHG_STATE_ABSORPTION) {
        float span = s_st.i_target_user - p->i_tail;
        if (span < 0.10f) span = 0.10f;
        float frac = 1.0f - ((m->i_bat - p->i_tail) / span);
        if (frac < 0.0f) frac = 0.0f;
        if (frac > 1.0f) frac = 1.0f;
        return (uint8_t)(80.0f + frac * 19.0f + 0.5f);
    }
    if (s_st.state == CHG_STATE_BULK || s_st.state == CHG_STATE_SOFT_START ||
        s_st.state == CHG_STATE_HEALTH_TEST) {
        float v_lo = (p->nominal_v == 24U) ? 23.80f : 11.90f;
        float frac = (m->v_bat - v_lo) / (p->v_abs - v_lo);
        if (frac < 0.0f) frac = 0.0f;
        if (frac > 1.0f) frac = 1.0f;
        return (uint8_t)(10.0f + frac * 70.0f + 0.5f);
    }
    /* IDLE / Dinlenme (OCV) AGM egrisi */
    float v_cell = m->v_bat / ((p->nominal_v == 24U) ? 2.0f : 1.0f);
    float frac = (v_cell - 11.80f) / (12.85f - 11.80f);
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    return (uint8_t)(frac * 100.0f + 0.5f);
}

/* Bagli akunun voltajina gore profil uyumsuzlugunu emniyetli otomatik eslestir */
static void match_profile_to_battery(BatteryType_t detected)
{
    const BatteryProfile_t *cur = ChargerConfig_GetProfile(s_st.profile_id);
    if (detected == BAT_TYPE_12V && cur->nominal_v != 12U) {
        /* 24V profil seciliyken 12V aku baglandi -> otomatik Yuasa 12V35 (veya 12V) profiline gec! */
        s_st.profile_id = PROFILE_YUASA_12V35;
        load_profile_health_from_store(s_st.profile_id);
    } else if (detected == BAT_TYPE_24V && cur->nominal_v != 24U) {
        /* 12V profil seciliyken 24V aku baglandi -> otomatik Liftkar 24V profiline gec! */
        s_st.profile_id = PROFILE_LIFTKAR_24V;
        load_profile_health_from_store(s_st.profile_id);
    }
}

void ChargerFsm_Init(void)
{
    FlashStore_Init(&s_store);

    s_st.mode            = (s_store.mode == 1U) ? CHG_MODE_CAR : CHG_MODE_BENCH;
    s_st.profile_id      = (BatteryProfileId_t)s_store.profile_id;
    s_st.state           = (s_st.mode == CHG_MODE_CAR) ? CHG_STATE_WAIT_CAR : CHG_STATE_IDLE;
    s_st.bat_type        = BAT_TYPE_NONE;
    s_st.fault           = FAULT_NONE;
    s_st.diag            = DIAG_OK;
    s_st.i_target_user   = (float)s_store.i_target_ma / 1000.0f;
    s_st.i_target_active = 0.0f;
    s_st.v_target_active = 0.0f;
    s_st.v_ocv           = 0.0f;
    s_st.soc_pct         = 0U;
    s_st.session_count   = s_store.session_count;
    s_st.charged_ah      = 0.0f;
    s_st.charged_wh      = 0.0f;
    s_st.session_sec     = 0U;
    s_st.state_ms        = 0U;
    s_st.thermal_derated = false;

    load_profile_health_from_store(s_st.profile_id);

    s_car_ok_ms = s_car_low_ms = s_tail_ms = s_rebulk_ms = s_sec_accum_ms = 0U;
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
    if (s_st.state == CHG_STATE_IDLE || s_st.state == CHG_STATE_WAIT_CAR) {
        s_st.charged_ah = 0.0f;
        s_st.charged_wh = 0.0f;
        s_st.session_sec = 0U;
        s_st.diag = DIAG_OK;
        s_health_only = false;
        s_health_done = false;
        s_session_counted = false;
        enter_state(CHG_STATE_DETECT);
    }
}

void ChargerFsm_CmdHealthTest(void)
{
    if (s_st.state == CHG_STATE_FAULT) {
        return;
    }
    if (s_st.state == CHG_STATE_IDLE || s_st.state == CHG_STATE_WAIT_CAR) {
        s_st.diag = DIAG_OK;
        s_health_only = true;
        s_health_done = false;
        enter_state(CHG_STATE_DETECT);
    } else if (s_st.state == CHG_STATE_BULK || s_st.state == CHG_STATE_ABSORPTION ||
               s_st.state == CHG_STATE_FLOAT) {
        /* Aktif sarj sirasinda anlik R_ic olcumu */
        s_health_only = false;
        enter_state(CHG_STATE_HEALTH_TEST);
    }
}

void ChargerFsm_CmdStop(void)
{
    LtcCtrl_Disable();
    s_health_only = false;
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
    enter_state((s_st.mode == CHG_MODE_CAR) ? CHG_STATE_WAIT_CAR : CHG_STATE_IDLE);
}

void ChargerFsm_CmdSetMode(ChargerMode_t mode)
{
    s_st.mode = mode;
    s_car_ok_ms = 0U;
    s_car_low_ms = 0U;
    if (s_st.state == CHG_STATE_IDLE && mode == CHG_MODE_CAR) {
        enter_state(CHG_STATE_WAIT_CAR);
    } else if (s_st.state == CHG_STATE_WAIT_CAR && mode == CHG_MODE_BENCH) {
        enter_state(CHG_STATE_IDLE);
    }
    sync_store_and_save();
}

void ChargerFsm_CmdToggleMode(void)
{
    ChargerFsm_CmdSetMode((s_st.mode == CHG_MODE_CAR) ? CHG_MODE_BENCH : CHG_MODE_CAR);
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
    /* Aktif sarj sirasinda 12V<->24V gecisini engelle */
    bool active = (s_st.state == CHG_STATE_SOFT_START || s_st.state == CHG_STATE_HEALTH_TEST ||
                   s_st.state == CHG_STATE_BULK || s_st.state == CHG_STATE_ABSORPTION ||
                   s_st.state == CHG_STATE_FLOAT);
    const BatteryProfile_t *cur = ChargerConfig_GetProfile(s_st.profile_id);
    const BatteryProfile_t *nxt = ChargerConfig_GetProfile(id);
    if (active && cur->nominal_v != nxt->nominal_v) {
        return false;
    }

    s_st.profile_id    = id;
    s_st.i_target_user = nxt->i_default;
    s_st.diag          = DIAG_OK;
    load_profile_health_from_store(id);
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

void ChargerFsm_CmdManualPwmOff(void)
{
    if (s_st.state == CHG_STATE_MANUAL_PWM) {
        LtcCtrl_Disable();
        enter_state(CHG_STATE_IDLE);
    }
}

void ChargerFsm_Step(uint32_t dt_ms, const AdcMeasurements_t *m)
{
    s_st.state_ms += dt_ms;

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
    if (m->temp_c > CHG_TEMP_FAULT_C) {
        trigger_fault(FAULT_OVERTEMP);
        return;
    }

    if (m->temp_c > CHG_TEMP_DERATE_C) {
        s_st.thermal_derated = true;
    } else if (m->temp_c < (CHG_TEMP_DERATE_C - 8.0f)) {
        s_st.thermal_derated = false;
    }

    const BatteryProfile_t *p = ChargerConfig_GetProfile(s_st.profile_id);
    s_st.soc_pct = estimate_soc(m, p);

    bool charging_active = (s_st.state == CHG_STATE_SOFT_START ||
                            s_st.state == CHG_STATE_HEALTH_TEST ||
                            s_st.state == CHG_STATE_BULK ||
                            s_st.state == CHG_STATE_ABSORPTION ||
                            s_st.state == CHG_STATE_FLOAT);

    if (charging_active) {
        if (m->v_bat > p->v_ov) {
            trigger_fault(FAULT_BAT_OVERVOLT);
            return;
        }

        if (s_st.mode == CHG_MODE_CAR) {
            if (m->v_in < CAR_VIN_STOP_V) {
                s_car_low_ms += dt_ms;
                if (s_car_low_ms >= CAR_STOP_DELAY_MS) {
                    LtcCtrl_Disable();
                    s_car_ok_ms = s_car_low_ms = 0U;
                    enter_state(CHG_STATE_WAIT_CAR);
                    return;
                }
            } else {
                s_car_low_ms = 0U;
            }
        } else {
            if (m->v_in < BENCH_VIN_MIN_V) {
                trigger_fault(FAULT_VIN_LOW);
                return;
            }
        }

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

    float eff_i = s_st.thermal_derated ? (s_st.i_target_user * 0.5f) : s_st.i_target_user;

    /* ------------------------------------------------------------------
     * 2. DURUM MAKINESI (FSM)
     * ------------------------------------------------------------------ */
    switch (s_st.state) {
    case CHG_STATE_IDLE:
        LtcCtrl_Disable();
        s_st.i_target_active = 0.0f;
        s_st.v_target_active = 0.0f;
        if (m->v_bat >= BAT24_DETECT_MIN_V && m->v_bat <= BAT24_DETECT_MAX_V) {
            s_st.bat_type = BAT_TYPE_24V;
            s_st.v_ocv = m->v_bat;
        } else if (m->v_bat >= BAT12_DETECT_MIN_V && m->v_bat <= BAT12_DETECT_MAX_V) {
            s_st.bat_type = BAT_TYPE_12V;
            s_st.v_ocv = m->v_bat;
        } else {
            s_st.bat_type = BAT_TYPE_NONE;
        }
        break;

    case CHG_STATE_WAIT_CAR:
        LtcCtrl_Disable();
        if (m->v_bat >= BAT24_DETECT_MIN_V && m->v_bat <= BAT24_DETECT_MAX_V) {
            s_st.bat_type = BAT_TYPE_24V;
            s_st.v_ocv = m->v_bat;
        } else if (m->v_bat >= BAT12_DETECT_MIN_V && m->v_bat <= BAT12_DETECT_MAX_V) {
            s_st.bat_type = BAT_TYPE_12V;
            s_st.v_ocv = m->v_bat;
        } else {
            s_st.bat_type = BAT_TYPE_NONE;
        }
        if (m->v_in >= CAR_VIN_START_V) {
            s_car_ok_ms += dt_ms;
            if (s_car_ok_ms >= CAR_START_DELAY_MS) {
                s_car_ok_ms = 0U;
                s_st.charged_ah = 0.0f;
                s_st.charged_wh = 0.0f;
                s_st.session_sec = 0U;
                s_st.diag = DIAG_OK;
                s_health_only = false;
                s_health_done = false;
                s_session_counted = false;
                enter_state(CHG_STATE_DETECT);
            }
        } else {
            s_car_ok_ms = 0U;
        }
        break;

    case CHG_STATE_DETECT:
        LtcCtrl_Disable();
        if (s_st.state_ms < 250U) {
            break;
        }
        if (m->v_in < BENCH_VIN_MIN_V) {
            trigger_fault(FAULT_VIN_LOW);
            break;
        }
        if (m->v_bat >= BAT24_DETECT_MIN_V && m->v_bat <= BAT24_DETECT_MAX_V) {
            s_st.bat_type = BAT_TYPE_24V;
            s_st.v_ocv    = m->v_bat;
            match_profile_to_battery(BAT_TYPE_24V);
            enter_state(CHG_STATE_SOFT_START);
        } else if (m->v_bat >= BAT12_DETECT_MIN_V && m->v_bat <= BAT12_DETECT_MAX_V) {
            s_st.bat_type = BAT_TYPE_12V;
            s_st.v_ocv    = m->v_bat;
            match_profile_to_battery(BAT_TYPE_12V);
            enter_state(CHG_STATE_SOFT_START);
        } else {
            s_st.bat_type = BAT_TYPE_NONE;
            if (s_st.mode == CHG_MODE_CAR && !s_health_only) {
                if (s_st.state_ms >= 2000U) {
                    enter_state(CHG_STATE_WAIT_CAR);
                }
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
            float ramp_t = (float)(s_st.state_ms - 60U) / 1500.0f;
            if (ramp_t > 1.0f) ramp_t = 1.0f;
            float i_goal = s_health_only ? 0.35f : eff_i;
            float i_ramp = 0.20f + ramp_t * (i_goal - 0.20f);
            if (i_ramp < 0.20f) i_ramp = 0.20f;

            s_st.v_target_active = p->v_abs;
            s_st.i_target_active = i_ramp;
            LtcCtrl_RegulateStep(m->v_bat, m->i_bat, p->v_abs, i_ramp, p->v_min_cmd, p->v_max_cmd);

            if (s_st.state_ms >= (s_health_only ? 600U : 1560U)) {
                if (!s_health_done) {
                    enter_state(CHG_STATE_HEALTH_TEST);
                } else {
                    enter_state(CHG_STATE_BULK);
                }
            }
        }
        break;

    case CHG_STATE_HEALTH_TEST: {
        /* 2 kademeli DC ic direnc testi: 0-1200ms @ 0.35A, 1200-2400ms @ I_high */
        float i_low  = 0.35f;
        float i_high = eff_i;
        if (i_high < 1.20f) i_high = 1.20f;
        if (i_high > 1.50f) i_high = 1.50f;
        if (s_st.thermal_derated && i_high > 1.00f) i_high = 1.00f;

        if (s_st.state_ms < 1200U) {
            s_st.v_target_active = p->v_abs;
            s_st.i_target_active = i_low;
            LtcCtrl_RegulateStep(m->v_bat, m->i_bat, p->v_abs, i_low, p->v_min_cmd, p->v_max_cmd);
            if (s_st.state_ms >= 900U) {
                s_ht_v1_sum += m->v_bat;
                s_ht_i1_sum += m->i_bat;
                s_ht_n1++;
            }
        } else if (s_st.state_ms < 2400U) {
            s_st.v_target_active = p->v_abs;
            s_st.i_target_active = i_high;
            LtcCtrl_RegulateStep(m->v_bat, m->i_bat, p->v_abs, i_high, p->v_min_cmd, p->v_max_cmd);
            if (s_st.state_ms >= 2100U) {
                s_ht_v2_sum += m->v_bat;
                s_ht_i2_sum += m->i_bat;
                s_ht_n2++;
            }
        } else {
            /* R_ic hesapla */
            if (s_ht_n1 > 0U && s_ht_n2 > 0U) {
                float v1 = s_ht_v1_sum / (float)s_ht_n1;
                float i1 = s_ht_i1_sum / (float)s_ht_n1;
                float v2 = s_ht_v2_sum / (float)s_ht_n2;
                float i2 = s_ht_i2_sum / (float)s_ht_n2;
                float di = i2 - i1;
                float dv = v2 - v1;

                if (di >= 0.25f && dv > 0.005f) {
                    float r_mohm = (dv / di) * 1000.0f;
                    if (r_mohm < 15.0f)   r_mohm = 15.0f;
                    if (r_mohm > 2500.0f) r_mohm = 2500.0f;
                    s_st.r_int_mohm = (uint16_t)(r_mohm + 0.5f);
                    s_st.soh_pct    = calc_soh_from_r(r_mohm, p);

                    if (s_st.soh_pct < 45U) {
                        s_st.diag = DIAG_WEAK_HIGH_R;
                    } else if (s_st.soh_pct < 75U) {
                        s_st.diag = DIAG_AGING;
                    } else {
                        s_st.diag = DIAG_OK;
                    }
                    sync_store_and_save();
                } else {
                    /* Aku zaten dolu/CV sinirinda -> kademe olusmadi */
                    s_st.diag = DIAG_BAT_FULL_SKIP;
                }
            }
            s_health_done = true;

            if (s_health_only) {
                s_health_only = false;
                LtcCtrl_Disable();
                enter_state((s_st.mode == CHG_MODE_CAR) ? CHG_STATE_WAIT_CAR : CHG_STATE_IDLE);
            } else {
                enter_state(CHG_STATE_BULK);
            }
        }
        break;
    }

    case CHG_STATE_BULK:
        s_st.v_target_active = p->v_abs;
        s_st.i_target_active = eff_i;
        LtcCtrl_RegulateStep(m->v_bat, m->i_bat, p->v_abs, eff_i, p->v_min_cmd, p->v_max_cmd);

        if (m->v_bat >= (p->v_abs - 0.06f)) {
            /* "Sahte Dolu" / Sulfatlasma kontrolu: bos baslayip cok az Ah ile hemen ABS'ye firladi mi? */
            if (s_st.v_ocv > 1.0f && s_st.v_ocv < p->v_discharged &&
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

    case CHG_STATE_ABSORPTION:
        s_st.v_target_active = p->v_abs;
        s_st.i_target_active = eff_i;
        LtcCtrl_RegulateStep(m->v_bat, m->i_bat, p->v_abs, eff_i, p->v_min_cmd, p->v_max_cmd);

        /* Termal kacak / kisa devreli hucre tespiti (ilk 3 dk sonrasi akim dusecegine artiyorsa!) */
        if (s_st.state_ms >= 180000U) {
            if (m->i_bat < s_abs_min_i) {
                s_abs_min_i = m->i_bat;
                s_runaway_ms = 0U;
            } else if (m->i_bat > (s_abs_min_i + 0.18f)) {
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

        if (m->i_bat <= p->i_tail) {
            s_tail_ms += dt_ms;
            if (s_tail_ms >= ABS_TAIL_CONFIRM_MS) {
                if (!s_session_counted) {
                    s_st.session_count++;
                    s_session_counted = true;
                    sync_store_and_save();
                }
                enter_state(CHG_STATE_FLOAT);
            }
        } else {
            s_tail_ms = 0U;
        }

        if (s_st.state_ms >= (ABS_TIMEOUT_SEC * 1000U)) {
            enter_state(CHG_STATE_FLOAT);
        }
        break;

    case CHG_STATE_FLOAT:
        s_st.v_target_active = p->v_float;
        s_st.i_target_active = eff_i;
        LtcCtrl_RegulateStep(m->v_bat, m->i_bat, p->v_float, eff_i, p->v_min_cmd, p->v_max_cmd);

        /* Float'ta 3 dk sonra akim hala yuksekse uyar */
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

        /* Baska bos aku takilirsa veya yuk binerse tekrar Bulk baslat */
        if (m->v_bat < p->v_rebulk || m->i_bat > (p->i_tail * 3.0f)) {
            s_rebulk_ms += dt_ms;
            if (s_rebulk_ms >= 10000U) {
                s_health_done = false;
                enter_state(CHG_STATE_BULK);
            }
        } else {
            s_rebulk_ms = 0U;
        }
        break;

    case CHG_STATE_MANUAL_PWM:
        if (m->v_bat > 30.20f) {
            trigger_fault(FAULT_BAT_OVERVOLT);
            break;
        }
        LtcCtrl_SetPwmPercent(s_manual_pwm_pct);
        break;

    case CHG_STATE_FAULT:
    default:
        LtcCtrl_Disable();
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
    case CHG_STATE_DETECT:      return "DETECT";
    case CHG_STATE_SOFT_START:  return "SOFT";
    case CHG_STATE_HEALTH_TEST: return "HEALTH";
    case CHG_STATE_BULK:        return "BULK";
    case CHG_STATE_ABSORPTION:  return "ABS";
    case CHG_STATE_FLOAT:       return "FLOAT";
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
    default:                    return "ERR";
    }
}

const char *ChargerFsm_BatStr(BatteryType_t bt)
{
    switch (bt) {
    case BAT_TYPE_12V: return "12V";
    case BAT_TYPE_24V: return "24V";
    default:           return "NONE";
    }
}

const char *ChargerFsm_ModeStr(ChargerMode_t md)
{
    return (md == CHG_MODE_CAR) ? "CAR" : "BENCH";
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
    default:                 return "OK";
    }
}

const char *ChargerFsm_ProfileStr(BatteryProfileId_t id)
{
    return ChargerConfig_GetProfile(id)->code;
}
