#ifndef BLE_PROTO_H
#define BLE_PROTO_H

#include "charger_config.h"
#include "adc_sense.h"
#include "charger_fsm.h"

void BleProto_Init(UART_HandleTypeDef *huart);
void BleProto_PollCommands(void);
void BleProto_SendTelemetry(const AdcMeasurements_t *m, const ChargerStatus_t *st);
void BleProto_SendText(const char *msg);

#endif /* BLE_PROTO_H */
