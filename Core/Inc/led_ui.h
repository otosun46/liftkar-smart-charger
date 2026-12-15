#ifndef LED_UI_H
#define LED_UI_H

#include "charger_config.h"
#include "charger_fsm.h"

void LedUi_Init(void);
void LedUi_Update(uint32_t now_ms, const ChargerStatus_t *st);

#endif /* LED_UI_H */
