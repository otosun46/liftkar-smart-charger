#include "app_main.h"
#include "charger_config.h"
#include "adc_sense.h"
#include "ltc3780_ctrl.h"
#include "spi_flash.h"
#include "charger_fsm.h"
#include "ble_proto.h"
#include "led_ui.h"

/* STM32CubeIDE main.c icinde olusturulan handle'lar */
extern ADC_HandleTypeDef  hadc1;
extern SPI_HandleTypeDef  hspi1;
extern TIM_HandleTypeDef  htim3;
extern UART_HandleTypeDef huart1;
#if USE_IWDG
extern IWDG_HandleTypeDef hiwdg;
#endif

static uint32_t s_last_ctrl_ms = 0;
static uint32_t s_last_ble_ms  = 0;

void App_Init(void)
{
    /* Debug sirasinda breakpoint'te IWDG reset atmasin */
    __HAL_DBGMCU_FREEZE_IWDG();

    /* 1. Once LTC3780 kesinlikle KAPALI, PB8 LOW ve PB5 PWM %100 (8.4V) baslar */
    LtcCtrl_Init(&htim3, CHG_PWM_TIM_CHANNEL);
    LedUi_Init();

    /* 2. Besleme ve INA240 stabilizasyonu + 0A kalibrasyonu */
    HAL_Delay(120U);
    AdcSense_Init(&hadc1);
    AdcSense_CalibrateZero();

    /* 3. Harici SPI1 Flash (W25Qxx) algila */
    SpiFlash_Init(&hspi1);

    /* 4. Durum makinesi (dahili Sector 7 ayarlari + ozel profiller) ve BLE baslat */
    ChargerFsm_Init();
    BleProto_Init(&huart1);
    BleProto_SendText("BOOT:LIFTKAR_SMART_CHG_V3\n");
    LedUi_Beep(BUZZ_BOOT);

    uint32_t now = HAL_GetTick();
    s_last_ctrl_ms = now;
    s_last_ble_ms  = now;
}

void App_Loop(void)
{
    uint32_t now = HAL_GetTick();

    /* Watchdog besle (~1 sn icinde donma olursa reset + PB0 LOW) */
#if USE_IWDG
    HAL_IWDG_Refresh(&hiwdg);
#endif

    /* Gelen BLE komutlarini aninda isle */
    BleProto_PollCommands();

    /* 50 Hz (20 ms) Olcum + CC/CV Kontrol + LED/Buzzer/Buton dongusu */
    if ((now - s_last_ctrl_ms) >= CONTROL_LOOP_PERIOD_MS) {
        uint32_t dt = now - s_last_ctrl_ms;
        s_last_ctrl_ms = now;

        AdcSense_Update();
        const AdcMeasurements_t *m = AdcSense_Get();
        ChargerFsm_Step(dt, m);
        LedUi_Update(now, ChargerFsm_GetStatus());
    }

    /* 2 Hz (500 ms) BLE Telemetri yayini */
    if ((now - s_last_ble_ms) >= TELEMETRY_PERIOD_MS) {
        s_last_ble_ms = now;
        BleProto_SendTelemetry(AdcSense_Get(), ChargerFsm_GetStatus());
    }
}
