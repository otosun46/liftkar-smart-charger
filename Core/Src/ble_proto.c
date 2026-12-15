#include "ble_proto.h"
#include "ltc3780_ctrl.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define BLE_RX_LINE_MAX     64U
#define BLE_TX_BUF_MAX      224U

static UART_HandleTypeDef *s_huart = NULL;
static uint8_t s_rx_byte = 0;

static volatile char     s_rx_line[BLE_RX_LINE_MAX];
static volatile uint16_t s_rx_idx = 0;
static volatile bool     s_line_ready = false;

static char          s_tx_buf[BLE_TX_BUF_MAX];
static volatile bool s_tx_busy = false;

static void split_fixed2(float val, char *sign_out, int *whole_out, int *frac_out)
{
    if (val < 0.0f) {
        *sign_out = '-';
        val = -val;
    } else {
        *sign_out = '\0';
    }
    int scaled = (int)(val * 100.0f + 0.5f);
    *whole_out = scaled / 100;
    *frac_out  = scaled % 100;
}

static void split_fixed1(float val, char *sign_out, int *whole_out, int *frac_out)
{
    if (val < 0.0f) {
        *sign_out = '-';
        val = -val;
    } else {
        *sign_out = '\0';
    }
    int scaled = (int)(val * 10.0f + 0.5f);
    *whole_out = scaled / 10;
    *frac_out  = scaled % 10;
}

void BleProto_Init(UART_HandleTypeDef *huart)
{
    s_huart = huart;
    s_rx_idx = 0;
    s_line_ready = false;
    s_tx_busy = false;
    if (s_huart != NULL) {
        HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1U);
    }
}

void BleProto_SendText(const char *msg)
{
    if (s_huart == NULL || msg == NULL || s_tx_busy) {
        return;
    }
    size_t len = strlen(msg);
    if (len == 0U) {
        return;
    }
    if (len >= sizeof(s_tx_buf)) {
        len = sizeof(s_tx_buf) - 1U;
    }
    memcpy(s_tx_buf, msg, len);
    s_tx_busy = true;
    if (HAL_UART_Transmit_IT(s_huart, (uint8_t *)s_tx_buf, (uint16_t)len) != HAL_OK) {
        s_tx_busy = false;
    }
}

static float parse_simple_float(const char *s)
{
    float result = 0.0f;
    float frac = 0.1f;
    bool neg = false;
    bool in_frac = false;

    if (*s == '-') {
        neg = true;
        s++;
    }
    while (*s != '\0') {
        if (*s >= '0' && *s <= '9') {
            int d = *s - '0';
            if (!in_frac) {
                result = result * 10.0f + (float)d;
            } else {
                result += (float)d * frac;
                frac *= 0.1f;
            }
        } else if (*s == '.' || *s == ',') {
            in_frac = true;
        } else {
            break;
        }
        s++;
    }
    return neg ? -result : result;
}

static void handle_command(const char *cmd)
{
    if (strcmp(cmd, "START") == 0) {
        ChargerFsm_CmdStart();
        BleProto_SendText("OK:START\n");
    } else if (strcmp(cmd, "STOP") == 0) {
        ChargerFsm_CmdStop();
        BleProto_SendText("OK:STOP\n");
    } else if (strcmp(cmd, "RESET") == 0) {
        ChargerFsm_CmdResetFault();
        BleProto_SendText("OK:RESET\n");
    } else if (strcmp(cmd, "HEALTH") == 0) {
        ChargerFsm_CmdHealthTest();
        BleProto_SendText("OK:HEALTH\n");
    } else if (strcmp(cmd, "MODE=CAR") == 0) {
        ChargerFsm_CmdSetMode(CHG_MODE_CAR);
        BleProto_SendText("OK:MODE=CAR(SAVED)\n");
    } else if (strcmp(cmd, "MODE=BENCH") == 0) {
        ChargerFsm_CmdSetMode(CHG_MODE_BENCH);
        BleProto_SendText("OK:MODE=BENCH(SAVED)\n");
    } else if (strncmp(cmd, "PROF=", 5) == 0) {
        int pid = atoi(cmd + 5);
        if (pid >= 0 && pid < (int)PROFILE_COUNT &&
            ChargerFsm_CmdSetProfile((BatteryProfileId_t)pid)) {
            BleProto_SendText("OK:PROF(SAVED)\n");
        } else {
            BleProto_SendText("ERR:PROF(STOP_FIRST)\n");
        }
    } else if (strncmp(cmd, "ISET=", 5) == 0) {
        float amps = parse_simple_float(cmd + 5);
        if (ChargerFsm_CmdSetCurrent(amps)) {
            BleProto_SendText("OK:ISET(SAVED)\n");
        } else {
            BleProto_SendText("ERR:RANGE(0.3-2.5)\n");
        }
    } else if (strcmp(cmd, "CALZERO") == 0) {
        if (!LtcCtrl_IsEnabled()) {
            AdcSense_CalibrateZero();
            BleProto_SendText("OK:CALZERO\n");
        } else {
            BleProto_SendText("ERR:STOP_FIRST\n");
        }
    } else if (strcmp(cmd, "PWM=OFF") == 0) {
        ChargerFsm_CmdManualPwmOff();
        BleProto_SendText("OK:PWM=OFF\n");
    } else if (strncmp(cmd, "PWM=", 4) == 0) {
        float duty = parse_simple_float(cmd + 4);
        if (ChargerFsm_CmdManualPwm(duty)) {
            BleProto_SendText("OK:PWM\n");
        } else {
            BleProto_SendText("ERR:PWM\n");
        }
    } else if (strcmp(cmd, "PING") == 0) {
        BleProto_SendText("PONG\n");
    } else if (strcmp(cmd, "INFO") == 0) {
        BleProto_SendText("INFO:LIFTKAR_SMART_CHG_V2 FLASH+SOH P0:LIFTKAR24 P1:YUASA12_35 P2:AGM12_S P3:AGM24_L\n");
    } else if (cmd[0] != '\0') {
        BleProto_SendText("ERR:UNKNOWN_CMD\n");
    }
}

void BleProto_PollCommands(void)
{
    if (!s_line_ready) {
        return;
    }

    char local[BLE_RX_LINE_MAX];
    __disable_irq();
    strncpy(local, (const char *)s_rx_line, BLE_RX_LINE_MAX - 1U);
    local[BLE_RX_LINE_MAX - 1U] = '\0';
    s_rx_idx = 0;
    s_line_ready = false;
    __enable_irq();

    for (size_t i = 0; local[i] != '\0'; i++) {
        if (local[i] >= 'a' && local[i] <= 'z') {
            local[i] = (char)(local[i] - 'a' + 'A');
        }
    }
    handle_command(local);
}

void BleProto_SendTelemetry(const AdcMeasurements_t *m, const ChargerStatus_t *st)
{
    if (s_huart == NULL || s_tx_busy) {
        return;
    }
    char s_vin, s_vb, s_ib, s_ah, s_tmp, s_pwm, s_it, s_ocv;
    int  w_vin, f_vin, w_vb, f_vb, w_ib, f_ib, w_ah, f_ah;
    int  w_tmp, f_tmp, w_pwm, f_pwm, w_it, f_it, w_ocv, f_ocv;

    split_fixed2(m->v_in,  &s_vin, &w_vin, &f_vin);
    split_fixed2(m->v_bat, &s_vb,  &w_vb,  &f_vb);
    split_fixed2(m->i_bat, &s_ib,  &w_ib,  &f_ib);
    split_fixed2(st->charged_ah, &s_ah, &w_ah, &f_ah);
    split_fixed1(m->temp_c, &s_tmp, &w_tmp, &f_tmp);
    split_fixed1(LtcCtrl_GetPwmPercent(), &s_pwm, &w_pwm, &f_pwm);
    split_fixed2(st->i_target_user, &s_it, &w_it, &f_it);
    split_fixed2(st->v_ocv, &s_ocv, &w_ocv, &f_ocv);

    int soh_out = (st->soh_pct <= 100U) ? (int)st->soh_pct : -1;

    int len = snprintf(
        s_tx_buf, sizeof(s_tx_buf),
        "T:VIN=%s%d.%02d,VB=%s%d.%02d,IB=%s%d.%02d,AH=%d.%02d,TMP=%s%d.%01d,"
        "PWM=%d.%01d,IT=%d.%02d,SEC=%lu,ST=%s,BAT=%s,MOD=%s,ERR=%s,"
        "P=%d,SOH=%d,SOC=%u,RM=%u,OCV=%s%d.%02d,DG=%s,CNT=%u\n",
        (s_vin ? "-" : ""), w_vin, f_vin,
        (s_vb  ? "-" : ""), w_vb,  f_vb,
        (s_ib  ? "-" : ""), w_ib,  f_ib,
        w_ah, f_ah,
        (s_tmp ? "-" : ""), w_tmp, f_tmp,
        w_pwm, f_pwm,
        w_it, f_it,
        (unsigned long)st->session_sec,
        ChargerFsm_StateStr(st->state),
        ChargerFsm_BatStr(st->bat_type),
        ChargerFsm_ModeStr(st->mode),
        ChargerFsm_FaultStr(st->fault),
        (int)st->profile_id,
        soh_out,
        (unsigned int)st->soc_pct,
        (unsigned int)st->r_int_mohm,
        (s_ocv ? "-" : ""), w_ocv, f_ocv,
        ChargerFsm_DiagStr(st->diag),
        (unsigned int)st->session_count
    );

    if (len > 0) {
        if ((size_t)len >= sizeof(s_tx_buf)) {
            len = (int)(sizeof(s_tx_buf) - 1U);
        }
        s_tx_busy = true;
        if (HAL_UART_Transmit_IT(s_huart, (uint8_t *)s_tx_buf, (uint16_t)len) != HAL_OK) {
            s_tx_busy = false;
        }
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (s_huart != NULL && huart->Instance == s_huart->Instance) {
        s_tx_busy = false;
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (s_huart != NULL && huart->Instance == s_huart->Instance) {
        char c = (char)s_rx_byte;
        if (!s_line_ready) {
            if (c == '\r' || c == '\n') {
                if (s_rx_idx > 0U) {
                    s_rx_line[s_rx_idx] = '\0';
                    s_line_ready = true;
                }
            } else if (s_rx_idx < (BLE_RX_LINE_MAX - 1U)) {
                s_rx_line[s_rx_idx++] = c;
            } else {
                s_rx_idx = 0U;
            }
        }
        HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1U);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (s_huart != NULL && huart->Instance == s_huart->Instance) {
        __HAL_UART_CLEAR_OREFLAG(huart);
        HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1U);
    }
}
