#ifndef ADC_SENSE_H
#define ADC_SENSE_H

#include "charger_config.h"

typedef struct {
    float v_in;          /* Arac / giris voltaji (V) */
    float v_bat_raw;     /* Cikis soketindeki ham voltaj (R007 telafili, kablo haric) (V) */
    float v_bat;         /* Kablo direnci dusulmus tahmini aku terminali voltaji (V) */
    float i_bat;         /* Sarj akimi (A), pozitif = akuye dogru */
    float temp_c;        /* STM32 dahili sicaklik (C) */
    float ntc_temp_c;    /* Harici 10k NTC prob sicakligi (C), yok ise 25.0C */
    bool  ntc_ok;        /* True = NTC saglam ve bagli */
    float vdda_v;        /* Vrefint ile olculen gercek 3.3V hatti (V) */
    float ina_zero_v;    /* 0A kalibre edilmis INA240 referans voltaji (V) */
    float raw_i_v;       /* INA240 ham voltaji (V) */
} AdcMeasurements_t;

void AdcSense_Init(ADC_HandleTypeDef *hadc);
void AdcSense_CalibrateZero(void);
void AdcSense_SetCableMohm(uint16_t cable_mohm);
uint16_t AdcSense_GetCableMohm(void);
void AdcSense_Update(void);
const AdcMeasurements_t *AdcSense_Get(void);

#endif /* ADC_SENSE_H */
