#include "adc_sense.h"

/* STM32F411 fabrika VREFINT kalibrasyon adresi (3.3V @ 30C) */
#define STM32F411_VREFINT_CAL_ADDR  ((uint16_t *)0x1FFF7A2AU)
#define ADC_OVERSAMPLE_COUNT        32U

static ADC_HandleTypeDef *s_hadc = NULL;
static AdcMeasurements_t s_meas = {
    .v_in = 0.0f,
    .v_bat = 0.0f,
    .i_bat = 0.0f,
    .temp_c = 25.0f,
    .vdda_v = 3.30f,
    .ina_zero_v = INA240_DEFAULT_ZERO_V,
    .raw_i_v = INA240_DEFAULT_ZERO_V
};
static bool s_initialized = false;

static uint16_t read_channel_avg(uint32_t channel, uint32_t sample_time, uint32_t count)
{
    ADC_ChannelConfTypeDef cfg = {0};
    cfg.Channel = channel;
    cfg.Rank = 1;
    cfg.SamplingTime = sample_time;
    HAL_ADC_ConfigChannel(s_hadc, &cfg);

    uint32_t sum = 0;
    for (uint32_t i = 0; i < count; i++) {
        HAL_ADC_Start(s_hadc);
        if (HAL_ADC_PollForConversion(s_hadc, 10) == HAL_OK) {
            sum += HAL_ADC_GetValue(s_hadc);
        }
        HAL_ADC_Stop(s_hadc);
    }
    return (uint16_t)(sum / count);
}

void AdcSense_Init(ADC_HandleTypeDef *hadc)
{
    s_hadc = hadc;
    s_initialized = false;
    AdcSense_Update();
    s_initialized = true;
}

void AdcSense_CalibrateZero(void)
{
    if (s_hadc == NULL) {
        return;
    }
    /* Sadece LTC3780 kapali (0A) iken cagrilmalidir */
    uint16_t raw_vref = read_channel_avg(ADC_CHANNEL_VREFINT, ADC_SAMPLETIME_480CYCLES, 32U);
    uint16_t vref_cal = *STM32F411_VREFINT_CAL_ADDR;
    float vdda = 3.30f;
    if (raw_vref > 500U && vref_cal > 1000U && vref_cal < 2200U) {
        vdda = 3.30f * ((float)vref_cal / (float)raw_vref);
        if (vdda < 2.90f || vdda > 3.60f) {
            vdda = 3.30f;
        }
    }

    uint16_t raw_i = read_channel_avg(ADC_CHANNEL_3, ADC_SAMPLETIME_144CYCLES, 128U);
    float zero_v = ((float)raw_i / 4095.0f) * vdda;

    /* Makul cift yonlu merkez araligindaysa (1.40V - 1.90V) kabul et */
    if (zero_v > 1.40f && zero_v < 1.90f) {
        s_meas.ina_zero_v = zero_v;
    }
    s_meas.vdda_v = vdda;
    s_meas.raw_i_v = zero_v;
    s_meas.i_bat = 0.0f;
}

void AdcSense_Update(void)
{
    if (s_hadc == NULL) {
        return;
    }

    /* 1. Gercek VDDA (3.3V) olcumu */
    uint16_t raw_vref = read_channel_avg(ADC_CHANNEL_VREFINT, ADC_SAMPLETIME_480CYCLES, 16U);
    uint16_t vref_cal = *STM32F411_VREFINT_CAL_ADDR;
    float vdda = s_meas.vdda_v;
    if (raw_vref > 500U && vref_cal > 1000U && vref_cal < 2200U) {
        float calc = 3.30f * ((float)vref_cal / (float)raw_vref);
        if (calc >= 2.90f && calc <= 3.60f) {
            vdda = calc;
        }
    }

    /* 2. PA1 = V_IN, PA2 = V_BAT, PA3 = I_BAT */
    uint16_t raw_vin  = read_channel_avg(ADC_CHANNEL_1, ADC_SAMPLETIME_144CYCLES, ADC_OVERSAMPLE_COUNT);
    uint16_t raw_vbat = read_channel_avg(ADC_CHANNEL_2, ADC_SAMPLETIME_144CYCLES, ADC_OVERSAMPLE_COUNT);
    uint16_t raw_ibat = read_channel_avg(ADC_CHANNEL_3, ADC_SAMPLETIME_144CYCLES, ADC_OVERSAMPLE_COUNT);
    uint16_t raw_tmp  = read_channel_avg(ADC_CHANNEL_TEMPSENSOR, ADC_SAMPLETIME_480CYCLES, 16U);

    float vin_now  = (((float)raw_vin  / 4095.0f) * vdda) * ADC_VDIV_VIN;
    float vbat_now = (((float)raw_vbat / 4095.0f) * vdda) * ADC_VDIV_VBAT;
    float iv_now   = (((float)raw_ibat / 4095.0f) * vdda);
    float ibat_now = (iv_now - s_meas.ina_zero_v) / INA240_VOLT_PER_AMP;

    /* R007 (7 mOhm) cikis eksi hattindaki kucuk dusumu telafi et */
    if (ibat_now > 0.05f && vbat_now > 1.0f) {
        vbat_now -= (ibat_now * R007_SHUNT_OHM);
    }

    /* STM32F411 dahili sicaklik: V25 = 0.76V, Avg_Slope = 2.5 mV/C */
    float v_temp_mv = ((float)raw_tmp / 4095.0f) * vdda * 1000.0f;
    float temp_now  = ((v_temp_mv - 760.0f) / 2.5f) + 25.0f;

    if (!s_initialized) {
        s_meas.vdda_v  = vdda;
        s_meas.v_in    = vin_now;
        s_meas.v_bat   = vbat_now;
        s_meas.raw_i_v = iv_now;
        s_meas.i_bat   = ibat_now;
        s_meas.temp_c  = temp_now;
    } else {
        /* Yumusak EMA filtre (50 Hz dongude gurultusuz ve hizli) */
        s_meas.vdda_v  = 0.90f * s_meas.vdda_v  + 0.10f * vdda;
        s_meas.v_in    = 0.75f * s_meas.v_in    + 0.25f * vin_now;
        s_meas.v_bat   = 0.70f * s_meas.v_bat   + 0.30f * vbat_now;
        s_meas.raw_i_v = 0.70f * s_meas.raw_i_v + 0.30f * iv_now;
        s_meas.i_bat   = 0.65f * s_meas.i_bat   + 0.35f * ibat_now;
        s_meas.temp_c  = 0.95f * s_meas.temp_c  + 0.05f * temp_now;
    }
}

const AdcMeasurements_t *AdcSense_Get(void)
{
    return &s_meas;
}
