#ifndef LED_UI_H
#define LED_UI_H

#include "charger_config.h"
#include "charger_fsm.h"

typedef enum {
    BUZZ_NONE = 0,
    BUZZ_BOOT,     /* 1 kisa bip (70 ms) */
    BUZZ_OK,       /* 1 orta bip (90 ms) */
    BUZZ_DONE,     /* 2 neseli bip (sarj tamamlandi) */
    BUZZ_FAULT     /* 3 acil bip (hata / koruma) */
} BuzzerEvent_t;

void LedUi_Init(void);
void LedUi_Beep(BuzzerEvent_t ev);
void LedUi_Update(uint32_t now_ms, const ChargerStatus_t *st);

#endif /* LED_UI_H */
