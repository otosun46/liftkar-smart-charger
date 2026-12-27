#include "ble_proto.h"
#include "ltc3780_ctrl.h"
#include "spi_flash.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#if USE_IWDG
extern IWDG_HandleTypeDef hiwdg;
#endif

#define BLE_RX_LINE_MAX      320U
#define BLE_TX_BUF_MAX       300U
#define BLE_AUTH_TIMEOUT_MS  600000U  /* 10 dk islemsiz kalinca otomatik kilitle */
#define BLE_AUTH_LOCKOUT_MS  60000U   /* 5 yanlis PIN -> 60 sn kilitlenme */
#define BLE_AUTH_MAX_FAILS   5U
#define BLE_OTA_TIMEOUT_MS   30000U   /* OTA sirasinda 30 sn paket gelmezse iptal */

static UART_HandleTypeDef *s_huart = NULL;
static uint32_t s_uart_baud = 9600U;
static uint8_t s_rx_byte = 0;

static volatile char     s_rx_line[BLE_RX_LINE_MAX];
static volatile uint16_t s_rx_idx = 0;
static volatile bool     s_line_ready = false;

static char          s_tx_buf[BLE_TX_BUF_MAX];
static volatile bool s_tx_busy = false;

/* BLE PIN guvenlik durumu (Salt-okunur koruma) */
static bool     s_auth_unlocked      = false;
static uint32_t s_auth_last_ms       = 0U;
static uint8_t  s_auth_fails         = 0U;
static uint32_t s_auth_lockout_until = 0U;

/* JDY-23 AT+NAME otomatik yeniden adlandirma durum makinesi */
static uint8_t  s_rename_stage       = 0U;
static uint32_t s_rename_ts          = 0U;
static char     s_pending_ble_name[14];
static char     s_last_at_resp[24]   = "NONE";

/* BLE-OTA W25Q64 alici durumu */
static bool     s_ota_active         = false;
static uint32_t s_ota_size           = 0U;
static uint32_t s_ota_crc32          = 0U;
static uint32_t s_ota_rx_bytes       = 0U;
static uint32_t s_ota_last_ms        = 0U;
static uint32_t s_ota_reboot_ms      = 0U;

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

static void delay_iwdg_ms(uint32_t ms)
{
    uint32_t t0 = HAL_GetTick();
    while ((HAL_GetTick() - t0) < ms) {
#if USE_IWDG
        HAL_IWDG_Refresh(&hiwdg);
#endif
        HAL_Delay(5U);
    }
}

static void uart_set_baud(uint32_t baud)
{
    if (s_huart == NULL) return;
    (void)HAL_UART_Abort(s_huart);
    s_huart->Init.BaudRate = baud;
    (void)HAL_UART_Init(s_huart);
    __HAL_UART_CLEAR_OREFLAG(s_huart);
    s_uart_baud = baud;
}

static bool jdy_probe_cmd(const char *cmd, uint32_t wait_ms, char *out, size_t out_sz)
{
    uint8_t ch;
    for (uint8_t k = 0U; k < 64U; k++) {
        if (HAL_UART_Receive(s_huart, &ch, 1U, 1U) != HAL_OK) {
            break;
        }
    }

    (void)HAL_UART_Transmit(s_huart, (uint8_t *)cmd, (uint16_t)strlen(cmd), 60U);

    char rx[32];
    uint16_t n = 0U;
    rx[0] = '\0';
    uint32_t t0 = HAL_GetTick();
    while ((HAL_GetTick() - t0) < wait_ms && n < (sizeof(rx) - 1U)) {
#if USE_IWDG
        HAL_IWDG_Refresh(&hiwdg);
#endif
        if (HAL_UART_Receive(s_huart, &ch, 1U, 5U) == HAL_OK) {
            if (ch == '\r' || ch == '\n') {
                if (n > 0U && (strstr(rx, "+BAUD") != NULL || strstr(rx, "+VER") != NULL || strstr(rx, "OK") != NULL)) {
                    break;
                }
            } else if (ch >= 0x20U && ch <= 0x7EU) {
                rx[n++] = (char)ch;
                rx[n] = '\0';
            }
        }
    }

    if (strstr(rx, "+BAUD") != NULL || strstr(rx, "+VER") != NULL || strstr(rx, "OK") != NULL) {
        if (out != NULL && out_sz > 0U) {
            strncpy(out, rx, out_sz - 1U);
            out[out_sz - 1U] = '\0';
        }
        return true;
    }
    return false;
}

/* Tum standart JDY-23 hizlarini tarayip modulle %100 esles */
static uint32_t jdy_scan_baud(void)
{
    static const uint32_t bauds[5] = { 115200U, 57600U, 38400U, 19200U, 9600U };
    char resp[24];
    for (uint8_t i = 0U; i < 5U; i++) {
        uart_set_baud(bauds[i]);
        if (jdy_probe_cmd("AT+BAUD\r\n", 130U, resp, sizeof(resp)) ||
            jdy_probe_cmd("AT+VER\r\n", 130U, resp, sizeof(resp))) {
            strncpy(s_last_at_resp, resp, sizeof(s_last_at_resp) - 1U);
            s_last_at_resp[sizeof(s_last_at_resp) - 1U] = '\0';
            return bauds[i];
        }
    }
    return 0U;
}

/* Acilista JDY-23 hizini otomatik algila, 9600 ise 115200'e (AT+BAUD8) yukselt */
static void jdy_auto_baud_115200(void)
{
    delay_iwdg_ms(450U);

    uint32_t cur = jdy_scan_baud();
    if (cur == 115200U) {
        return;
    }

    if (cur != 0U) {
        /* 9600 (veya ara hiz) bulundu -> AT+BAUD8 (115200) + AT+RST gonder */
        const char *cmd_baud = "AT+BAUD8\r\n";
        const char *cmd_rst  = "AT+RST\r\n";
        (void)HAL_UART_Transmit(s_huart, (uint8_t *)cmd_baud, (uint16_t)strlen(cmd_baud), 60U);
        delay_iwdg_ms(160U);
        (void)HAL_UART_Transmit(s_huart, (uint8_t *)cmd_rst, (uint16_t)strlen(cmd_rst), 60U);
        delay_iwdg_ms(500U);

        /* Modul hangi hizda acildiysa ona %100 kilitlen (asla senkron kaybetme!) */
        uint32_t after = jdy_scan_baud();
        if (after != 0U) {
            return;
        }
        uart_set_baud(cur);
        return;
    }

    /* Reset sirasinda BLE bagli oldugu icin AT cevabi gelmediyse guvenle 9600'da kal */
    uart_set_baud(9600U);
    strcpy(s_last_at_resp, "NO_AT_9600");
}

void BleProto_Init(UART_HandleTypeDef *huart)
{
    s_huart = huart;
    s_rx_idx = 0;
    s_line_ready = false;
    s_tx_busy = false;
    s_auth_unlocked = false;
    s_auth_last_ms = 0U;
    s_auth_fails = 0U;
    s_auth_lockout_until = 0U;
    s_rename_stage = 0U;
    s_pending_ble_name[0] = '\0';
    s_ota_active = false;
    s_ota_size = 0U;
    s_ota_crc32 = 0U;
    s_ota_rx_bytes = 0U;
    s_ota_last_ms = 0U;
    s_ota_reboot_ms = 0U;
    if (s_huart != NULL) {
        jdy_auto_baud_115200();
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

    while (*s == ' ') s++;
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
        } else if (*s == '.') {
            in_frac = true;
        } else {
            break;
        }
        s++;
    }
    return neg ? -result : result;
}

/* CUST=slot,chem,vabs,vflt,idef,itail,vmin,vov,cap */
static void handle_cust_cmd(const char *args)
{
    char buf[80];
    strncpy(buf, args, sizeof(buf) - 1U);
    buf[sizeof(buf) - 1U] = '\0';

    char *toks[9] = {0};
    int n = 0;
    char *p = buf;
    while (n < 9 && p != NULL) {
        toks[n++] = p;
        char *comma = strchr(p, ',');
        if (comma != NULL) {
            *comma = '\0';
            p = comma + 1;
        } else {
            p = NULL;
        }
    }

    if (n < 8) {
        BleProto_SendText("ERR:CUST_FMT\n");
        return;
    }

    int slot = atoi(toks[0]);
    int chem = atoi(toks[1]);
    float vabs  = parse_simple_float(toks[2]);
    float vflt  = parse_simple_float(toks[3]);
    float idef  = parse_simple_float(toks[4]);
    float itail = parse_simple_float(toks[5]);
    float vmin  = parse_simple_float(toks[6]);
    float vov   = parse_simple_float(toks[7]);
    int cap     = (n >= 9) ? atoi(toks[8]) : 10;

    if (slot < 0 || slot > 1) {
        BleProto_SendText("ERR:CUST_SLOT\n");
        return;
    }

    CustomProfileData_t d;
    memset(&d, 0, sizeof(d));
    d.valid        = 1U;
    d.chemistry    = (chem == 1) ? 1U : 0U;
    d.nominal_v    = (vabs >= 19.0f) ? 24U : 12U;
    d.capacity_ah  = (cap >= 1 && cap <= 200) ? (uint8_t)cap : 10U;
    d.v_abs_mv     = (uint16_t)(vabs * 1000.0f + 0.5f);
    d.v_float_mv   = (vflt >= 0.5f) ? (uint16_t)(vflt * 1000.0f + 0.5f) : 0U;
    d.i_default_ma = (uint16_t)(idef * 1000.0f + 0.5f);
    d.i_tail_ma    = (uint16_t)(itail * 1000.0f + 0.5f);
    d.v_min_det_mv = (uint16_t)(vmin * 1000.0f + 0.5f);
    d.v_ov_mv      = (uint16_t)(vov * 1000.0f + 0.5f);

    if (ChargerFsm_CmdSetCustomProfile((uint8_t)slot, &d)) {
        BleProto_SendText("OK:CUST(SAVED)\n");
    } else {
        BleProto_SendText("ERR:CUST_STOP_OR_VAL\n");
    }
}

static bool parse_pin_digits(const char *s, uint32_t *out)
{
    uint32_t val = 0U;
    size_t len = 0U;
    while (s[len] != '\0') {
        if (s[len] < '0' || s[len] > '9' || len >= 6U) {
            return false;
        }
        val = (val * 10U) + (uint32_t)(s[len] - '0');
        len++;
    }
    if (len < 4U || val < BLE_PIN_MIN || val > BLE_PIN_MAX) {
        return false;
    }
    *out = val;
    return true;
}

static bool is_valid_ble_name(const char *s)
{
    size_t len = strlen(s);
    if (len < 2U || len > 12U) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static uint16_t crc16_ccitt(const uint8_t *buf, uint16_t len)
{
    uint16_t crc = 0xFFFFU;
    for (uint16_t i = 0; i < len; i++) {
        crc ^= ((uint16_t)buf[i] << 8);
        for (uint8_t b = 0; b < 8U; b++) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static int b64_val(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* OTAB=<offset_hex>,<base64_bytes>,<crc16_hex> (Hizli 192B blok) */
static void handle_ota_b64(const char *args, uint32_t now)
{
    if (!s_ota_active) {
        BleProto_SendText("ERR:OTA_NOT_ACTIVE\n");
        return;
    }
    const char *c1 = strchr(args, ',');
    if (c1 == NULL) {
        BleProto_SendText("ERR:OTAB_FMT\n");
        return;
    }
    const char *c2 = strchr(c1 + 1, ',');
    if (c2 == NULL) {
        BleProto_SendText("ERR:OTAB_FMT\n");
        return;
    }

    uint32_t off = (uint32_t)strtoul(args, NULL, 16);
    uint32_t rx_crc = (uint32_t)strtoul(c2 + 1, NULL, 16);
    size_t b64_len = (size_t)(c2 - (c1 + 1));

    if (b64_len == 0U || (b64_len & 3U) != 0U || b64_len > 256U) {
        BleProto_SendText("ERR:OTAB_LEN\n");
        return;
    }

    uint8_t raw[192];
    uint16_t out = 0U;
    const char *p = c1 + 1;
    for (size_t i = 0; i < b64_len; i += 4U) {
        int v0 = b64_val(p[i]);
        int v1 = b64_val(p[i + 1U]);
        if (v0 < 0 || v1 < 0) {
            BleProto_SendText("ERR:OTAB_CHR\n");
            return;
        }
        raw[out++] = (uint8_t)((v0 << 2) | (v1 >> 4));
        if (p[i + 2U] != '=') {
            int v2 = b64_val(p[i + 2U]);
            if (v2 < 0) {
                BleProto_SendText("ERR:OTAB_CHR\n");
                return;
            }
            raw[out++] = (uint8_t)(((v1 & 0x0F) << 4) | (v2 >> 2));
            if (p[i + 3U] != '=') {
                int v3 = b64_val(p[i + 3U]);
                if (v3 < 0) {
                    BleProto_SendText("ERR:OTAB_CHR\n");
                    return;
                }
                raw[out++] = (uint8_t)(((v2 & 0x03) << 6) | v3);
            }
        }
    }

    if (crc16_ccitt(raw, out) != (uint16_t)rx_crc) {
        BleProto_SendText("ERR:OTAB_CRC\n");
        return;
    }

    s_ota_last_ms = now;
    char ack[32];

    if (off + (uint32_t)out <= s_ota_rx_bytes) {
        snprintf(ack, sizeof(ack), "OK:OTAB=%lX\n", (unsigned long)off);
        BleProto_SendText(ack);
        return;
    }
    if (off != s_ota_rx_bytes || (off + (uint32_t)out) > s_ota_size) {
        BleProto_SendText("ERR:OTAB_SEQ\n");
        return;
    }
    if (!SpiFlash_OtaWriteChunk(off, raw, out)) {
        BleProto_SendText("ERR:OTAB_WRITE\n");
        return;
    }

    s_ota_rx_bytes += (uint32_t)out;
    snprintf(ack, sizeof(ack), "OK:OTAB=%lX\n", (unsigned long)off);
    BleProto_SendText(ack);
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* OTAD=<offset_hex>,<hex_bytes>,<crc16_hex> */
static void handle_ota_data(const char *args, uint32_t now)
{
    if (!s_ota_active) {
        BleProto_SendText("ERR:OTA_NOT_ACTIVE\n");
        return;
    }
    const char *c1 = strchr(args, ',');
    if (c1 == NULL) {
        BleProto_SendText("ERR:OTAD_FMT\n");
        return;
    }
    const char *c2 = strchr(c1 + 1, ',');
    if (c2 == NULL) {
        BleProto_SendText("ERR:OTAD_FMT\n");
        return;
    }

    uint32_t off = (uint32_t)strtoul(args, NULL, 16);
    uint32_t rx_crc = (uint32_t)strtoul(c2 + 1, NULL, 16);
    size_t hex_len = (size_t)(c2 - (c1 + 1));

    if (hex_len == 0U || (hex_len & 1U) != 0U || hex_len > 128U) {
        BleProto_SendText("ERR:OTAD_LEN\n");
        return;
    }

    uint16_t byte_len = (uint16_t)(hex_len / 2U);
    uint8_t raw[64];
    for (uint16_t i = 0; i < byte_len; i++) {
        int hi = hex_nibble(c1[1 + (i * 2U)]);
        int lo = hex_nibble(c1[2 + (i * 2U)]);
        if (hi < 0 || lo < 0) {
            BleProto_SendText("ERR:OTAD_HEX\n");
            return;
        }
        raw[i] = (uint8_t)((hi << 4) | lo);
    }

    if (crc16_ccitt(raw, byte_len) != (uint16_t)rx_crc) {
        BleProto_SendText("ERR:OTAD_CRC\n");
        return;
    }

    s_ota_last_ms = now;
    char ack[32];

    /* Tekrar gelen paket (ACK kaybi durumunda idempotent kabul et, tekrar yazma!) */
    if (off + (uint32_t)byte_len <= s_ota_rx_bytes) {
        snprintf(ack, sizeof(ack), "OK:OTAD=%lX\n", (unsigned long)off);
        BleProto_SendText(ack);
        return;
    }
    if (off != s_ota_rx_bytes || (off + (uint32_t)byte_len) > s_ota_size) {
        BleProto_SendText("ERR:OTAD_SEQ\n");
        return;
    }
    if (!SpiFlash_OtaWriteChunk(off, raw, byte_len)) {
        BleProto_SendText("ERR:OTAD_WRITE\n");
        return;
    }

    s_ota_rx_bytes += (uint32_t)byte_len;
    snprintf(ack, sizeof(ack), "OK:OTAD=%lX\n", (unsigned long)off);
    BleProto_SendText(ack);
}

static void process_ble_rename(uint32_t now)
{
    if (s_rename_stage == 0U || s_tx_busy) {
        return;
    }
    if (s_rename_stage == 1U && (now - s_rename_ts) >= 3500U) {
        /* 3.5 sn bekle: Windows/Android BLE linki tamamen kopup JDY-23 AT moduna donsun */
        char at_cmd[32];
        snprintf(at_cmd, sizeof(at_cmd), "AT+NAME%s\r\n", s_pending_ble_name);
        BleProto_SendText(at_cmd);
        s_rename_ts = now;
        s_rename_stage = 2U;
    } else if (s_rename_stage == 2U && (now - s_rename_ts) >= 600U) {
        /* Ikinci gonderim (ilk paket RX tamponunda kalinti varsa garantiye alir) */
        char at_cmd[32];
        snprintf(at_cmd, sizeof(at_cmd), "AT+NAME%s\r\n", s_pending_ble_name);
        BleProto_SendText(at_cmd);
        s_rename_ts = now;
        s_rename_stage = 3U;
    } else if (s_rename_stage == 3U && (now - s_rename_ts) >= 600U) {
        /* Resmi JDY-23 reset komutu: AT+RST */
        BleProto_SendText("AT+RST\r\n");
        s_rename_ts = now;
        s_rename_stage = 4U;
    } else if (s_rename_stage == 4U && (now - s_rename_ts) >= 600U) {
        /* Alternatif firmware uyumlulugu icin AT+RESET */
        BleProto_SendText("AT+RESET\r\n");
        s_rename_ts = now;
        s_rename_stage = 5U;
    } else if (s_rename_stage == 5U && (now - s_rename_ts) >= 800U) {
        s_rename_stage = 0U;
    }
}

static void handle_command(const char *cmd)
{
    uint32_t now = HAL_GetTick();

    /* JDY-23 AT cevaplarini (+OK, OK, +NAME=...) kaydet ve komut olarak isleme */
    if (cmd[0] == '\0') {
        return;
    }
    if (cmd[0] == '+' || strcmp(cmd, "OK") == 0) {
        strncpy(s_last_at_resp, cmd, sizeof(s_last_at_resp) - 1U);
        s_last_at_resp[sizeof(s_last_at_resp) - 1U] = '\0';
        return;
    }

    /* --- 1. Kimlik Dogrulama ve Kilit Komutlari (Her zaman acik) --- */
    if (strncmp(cmd, "AUTH=", 5) == 0) {
        if (s_auth_lockout_until != 0U && (int32_t)(now - s_auth_lockout_until) < 0) {
            BleProto_SendText("ERR:PIN_LOCKOUT_60S\n");
            return;
        }
        s_auth_lockout_until = 0U;
        uint32_t entered = 0U;
        if (parse_pin_digits(cmd + 5, &entered) && entered == ChargerFsm_GetBlePin()) {
            s_auth_unlocked = true;
            s_auth_fails = 0U;
            s_auth_last_ms = now;
            BleProto_SendText("OK:AUTH\n");
        } else {
            s_auth_fails++;
            if (s_auth_fails >= BLE_AUTH_MAX_FAILS) {
                s_auth_fails = 0U;
                s_auth_lockout_until = now + BLE_AUTH_LOCKOUT_MS;
                BleProto_SendText("ERR:PIN_LOCKOUT_60S\n");
            } else {
                BleProto_SendText("ERR:BAD_PIN\n");
            }
        }
        return;
    }
    if (strcmp(cmd, "LOCK") == 0) {
        s_auth_unlocked = false;
        BleProto_SendText("OK:LOCKED\n");
        return;
    }

    /* --- 2. Salt-Okunur (Read-Only) Sorgular (Kilitsiz calisir) --- */
    if (strcmp(cmd, "PING") == 0) {
        BleProto_SendText("PONG\n");
        return;
    }
    if (strcmp(cmd, "INFO") == 0) {
        const SpiFlashInfo_t *fi = SpiFlash_GetInfo();
        char msg[220];
        snprintf(msg, sizeof(msg),
                 "INFO:OTOSUN_SC24_V3.1 DUAL_RNG+NTC+TRANSIT+PSU+CUST+PIN+OTA2 SPIF=%uMB(%lu) BAUD=%lu AT=%s\n",
                 fi->present ? (unsigned int)fi->size_mb : 0U,
                 fi->present ? (unsigned long)fi->log_count : 0UL,
                 (unsigned long)s_uart_baud,
                 s_last_at_resp);
        BleProto_SendText(msg);
        return;
    }
    if (strcmp(cmd, "GETCUST") == 0) {
        const CustomProfileData_t *c0 = ChargerFsm_GetCustomProfile(0U);
        const CustomProfileData_t *c1 = ChargerFsm_GetCustomProfile(1U);
        char msg[160];
        snprintf(msg, sizeof(msg),
                 "CUST0:%u,%u,%u,%u,%u,%u,%u,%u|CUST1:%u,%u,%u,%u,%u,%u,%u,%u\n",
                 c0->chemistry, c0->v_abs_mv, c0->v_float_mv, c0->i_default_ma,
                 c0->i_tail_ma, c0->v_min_det_mv, c0->v_ov_mv, c0->capacity_ah,
                 c1->chemistry, c1->v_abs_mv, c1->v_float_mv, c1->i_default_ma,
                 c1->i_tail_ma, c1->v_min_det_mv, c1->v_ov_mv, c1->capacity_ah);
        BleProto_SendText(msg);
        return;
    }
    if (strcmp(cmd, "FLASHINFO") == 0) {
        const SpiFlashInfo_t *fi = SpiFlash_GetInfo();
        char msg[120];
        if (fi->present) {
            snprintf(msg, sizeof(msg), "SPIF:OK,ID=%02X%02X%02X,MB=%u,LOGS=%lu\n",
                     fi->mfr_id, fi->mem_type, fi->cap_id,
                     (unsigned int)fi->size_mb, (unsigned long)fi->log_count);
        } else {
            snprintf(msg, sizeof(msg), "SPIF:NONE\n");
        }
        BleProto_SendText(msg);
        return;
    }
    if (strcmp(cmd, "LOGS") == 0) {
        const SpiFlashInfo_t *fi = SpiFlash_GetInfo();
        if (!fi->present || fi->log_count == 0U) {
            BleProto_SendText("LOGS:EMPTY\n");
        } else {
            char msg[260];
            int pos = snprintf(msg, sizeof(msg), "LOGS:");
            uint32_t show = (fi->log_count < 4U) ? fi->log_count : 4U;
            for (uint32_t i = 0; i < show && pos < 210; i++) {
                SpiLogRecord_t r;
                if (SpiFlash_ReadLog(i, &r)) {
                    pos += snprintf(msg + pos, sizeof(msg) - (size_t)pos,
                                    "[#%lu P%u R=%u SOH=%u OCV=%u mAh=%u]%s",
                                    (unsigned long)r.seq, (unsigned int)r.profile_id,
                                    (unsigned int)r.r_int_mohm, (unsigned int)r.soh_pct,
                                    (unsigned int)r.v_ocv_mv, (unsigned int)r.charged_mah,
                                    (i + 1U < show) ? " " : "");
                }
            }
            snprintf(msg + pos, sizeof(msg) - (size_t)pos, "\n");
            BleProto_SendText(msg);
        }
        return;
    }

    /* --- 3. Kontrol / Ayar Komutlari (PIN Kilidi Acik Olmali!) --- */
    if (!s_auth_unlocked) {
        BleProto_SendText("ERR:LOCKED\n");
        return;
    }
    s_auth_last_ms = now;

    if (strncmp(cmd, "OTAB=", 5) == 0) {
        handle_ota_b64(cmd + 5, now);
    } else if (strncmp(cmd, "OTAD=", 5) == 0) {
        handle_ota_data(cmd + 5, now);
    } else if (strncmp(cmd, "OTASTART=", 9) == 0) {
        if (LtcCtrl_IsEnabled()) {
            BleProto_SendText("ERR:OTA_STOP_FIRST\n");
        } else {
            const char *comma = strchr(cmd + 9, ',');
            uint32_t fsz = (uint32_t)strtoul(cmd + 9, NULL, 10);
            uint32_t fcrc = (comma != NULL) ? (uint32_t)strtoul(comma + 1, NULL, 16) : 0U;
            if (comma != NULL && SpiFlash_OtaBegin(fsz)) {
                s_ota_active   = true;
                s_ota_size     = fsz;
                s_ota_crc32    = fcrc;
                s_ota_rx_bytes = 0U;
                s_ota_last_ms  = now;
                char msg[32];
                snprintf(msg, sizeof(msg), "OK:OTASTART,%lu\n", (unsigned long)s_uart_baud);
                BleProto_SendText(msg);
            } else {
                BleProto_SendText("ERR:OTASTART\n");
            }
        }
    } else if (strcmp(cmd, "OTAEND") == 0) {
        if (!s_ota_active || s_ota_rx_bytes != s_ota_size) {
            s_ota_active = false;
            BleProto_SendText("ERR:OTA_INCOMPLETE\n");
        } else if (SpiFlash_OtaFinalize(s_ota_size, s_ota_crc32)) {
            s_ota_active = false;
            s_ota_reboot_ms = now + 350U;
            BleProto_SendText("OK:OTA_REBOOT\n");
        } else {
            s_ota_active = false;
            BleProto_SendText("ERR:OTA_VERIFY_FAIL\n");
        }
    } else if (strcmp(cmd, "OTAABORT") == 0) {
        s_ota_active = false;
        BleProto_SendText("OK:OTAABORT\n");
    } else if (strncmp(cmd, "SETPIN=", 7) == 0) {
        uint32_t npin = 0U;
        if (parse_pin_digits(cmd + 7, &npin) && ChargerFsm_CmdSetBlePin(npin)) {
            BleProto_SendText("OK:SETPIN\n");
        } else {
            BleProto_SendText("ERR:PIN_4_6_DIGITS\n");
        }
    } else if (strncmp(cmd, "BLENAME=", 8) == 0) {
        if (is_valid_ble_name(cmd + 8)) {
            strncpy(s_pending_ble_name, cmd + 8, sizeof(s_pending_ble_name) - 1U);
            s_pending_ble_name[sizeof(s_pending_ble_name) - 1U] = '\0';
            s_auth_unlocked = false;
            s_rename_ts = now;
            s_rename_stage = 1U;
            BleProto_SendText("OK:BLENAME_ARMED\n");
        } else {
            BleProto_SendText("ERR:BLENAME_2_12_ALNUM\n");
        }
    } else if (strcmp(cmd, "START") == 0) {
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
        BleProto_SendText("OK:MODE=CAR\n");
    } else if (strcmp(cmd, "MODE=TRANSIT") == 0) {
        ChargerFsm_CmdSetMode(CHG_MODE_TRANSIT);
        BleProto_SendText("OK:MODE=TRANSIT\n");
    } else if (strcmp(cmd, "MODE=BENCH") == 0) {
        ChargerFsm_CmdSetMode(CHG_MODE_BENCH);
        BleProto_SendText("OK:MODE=BENCH\n");
    } else if (strncmp(cmd, "PROF=", 5) == 0) {
        int pid = atoi(cmd + 5);
        if (pid >= 0 && pid < (int)PROFILE_COUNT &&
            ChargerFsm_CmdSetProfile((BatteryProfileId_t)pid)) {
            BleProto_SendText("OK:PROF\n");
        } else {
            BleProto_SendText("ERR:PROF(STOP_FIRST)\n");
        }
    } else if (strncmp(cmd, "CUST=", 5) == 0) {
        handle_cust_cmd(cmd + 5);
    } else if (strncmp(cmd, "ISET=", 5) == 0) {
        float amps = parse_simple_float(cmd + 5);
        if (ChargerFsm_CmdSetCurrent(amps)) {
            BleProto_SendText("OK:ISET\n");
        } else {
            BleProto_SendText("ERR:RANGE(0.3-2.5)\n");
        }
    } else if (strcmp(cmd, "PSU=OFF") == 0) {
        ChargerFsm_CmdStopPsu();
        BleProto_SendText("OK:PSU=OFF\n");
    } else if (strncmp(cmd, "PSU=", 4) == 0) {
        const char *comma = strchr(cmd + 4, ',');
        float v = parse_simple_float(cmd + 4);
        float a = (comma != NULL) ? parse_simple_float(comma + 1) : 1.00f;
        if (ChargerFsm_CmdStartPsu(v, a)) {
            BleProto_SendText("OK:PSU\n");
        } else {
            BleProto_SendText("ERR:PSU(BENCH_ONLY_1-29V)\n");
        }
    } else if (strcmp(cmd, "WAKE=12") == 0) {
        if (ChargerFsm_CmdStartWakeup(WAKE_TARGET_12V)) BleProto_SendText("OK:WAKE12\n");
        else BleProto_SendText("ERR:WAKE(BENCH_IDLE)\n");
    } else if (strcmp(cmd, "WAKE=24") == 0) {
        if (ChargerFsm_CmdStartWakeup(WAKE_TARGET_24V)) BleProto_SendText("OK:WAKE24\n");
        else BleProto_SendText("ERR:WAKE(BENCH_IDLE)\n");
    } else if (strcmp(cmd, "WAKE=LI") == 0) {
        if (ChargerFsm_CmdStartWakeup(WAKE_TARGET_LI)) BleProto_SendText("OK:WAKELI\n");
        else BleProto_SendText("ERR:WAKE(BENCH_IDLE)\n");
    } else if (strcmp(cmd, "CALCABLE") == 0) {
        if (ChargerFsm_CmdCalCable()) {
            BleProto_SendText("OK:CALCABLE_START\n");
        } else {
            BleProto_SendText("ERR:BENCH_IDLE_SHORT\n");
        }
    } else if (strncmp(cmd, "RCAB=", 5) == 0) {
        int rm = atoi(cmd + 5);
        if (rm >= 0 && rm <= 500 && ChargerFsm_CmdSetCableMohm((uint16_t)rm)) {
            BleProto_SendText("OK:RCAB\n");
        } else {
            BleProto_SendText("ERR:RCAB(0-500)\n");
        }
    } else if (strcmp(cmd, "MUTE=1") == 0) {
        ChargerFsm_CmdSetMute(true);
        BleProto_SendText("OK:MUTE=1\n");
    } else if (strcmp(cmd, "MUTE=0") == 0) {
        ChargerFsm_CmdSetMute(false);
        BleProto_SendText("OK:MUTE=0\n");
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
    } else if (strcmp(cmd, "RANGE=0") == 0) {
        if (ChargerFsm_CmdManualRange(false)) BleProto_SendText("OK:RANGE=HIGH\n");
        else BleProto_SendText("ERR:MAN_PWM_ONLY\n");
    } else if (strcmp(cmd, "RANGE=1") == 0) {
        if (ChargerFsm_CmdManualRange(true)) BleProto_SendText("OK:RANGE=LOW\n");
        else BleProto_SendText("ERR:MAN_PWM_ONLY\n");
    } else {
        BleProto_SendText("ERR:UNKNOWN_CMD\n");
    }
}

void BleProto_PollCommands(void)
{
    uint32_t now = HAL_GetTick();

    /* Basarili OTA sonrasi UART TX tamamlansin ve bootloader'a yeniden basla */
    if (s_ota_reboot_ms != 0U && !s_tx_busy && (int32_t)(now - s_ota_reboot_ms) >= 0) {
        s_ota_reboot_ms = 0U;
        NVIC_SystemReset();
    }

    /* OTA sirasinda 30 sn veri gelmezse guvenle iptal et ve telemetriye don */
    if (s_ota_active && (now - s_ota_last_ms) >= BLE_OTA_TIMEOUT_MS) {
        s_ota_active = false;
    }

    /* 10 dk komut gelmezse oturumu otomatik kilitle */
    if (s_auth_unlocked && !s_ota_active && (now - s_auth_last_ms) >= BLE_AUTH_TIMEOUT_MS) {
        s_auth_unlocked = false;
    }

    /* Bekleyen JDY-23 AT+NAME / AT+RESET adimini yurut */
    process_ble_rename(now);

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

    if (strncmp(local, "OTAB=", 5) != 0) {
        for (size_t i = 0; local[i] != '\0'; i++) {
            if (local[i] >= 'a' && local[i] <= 'z') {
                local[i] = (char)(local[i] - 'a' + 'A');
            }
        }
    }
    handle_command(local);
}

void BleProto_SendTelemetry(const AdcMeasurements_t *m, const ChargerStatus_t *st)
{
    if (s_huart == NULL || s_tx_busy || s_rename_stage != 0U || s_ota_active || s_ota_reboot_ms != 0U) {
        return;
    }
    char s_vin, s_vb, s_ib, s_ah, s_tmp, s_ntc, s_pwm, s_it, s_vt, s_ocv;
    int  w_vin, f_vin, w_vb, f_vb, w_ib, f_ib, w_ah, f_ah;
    int  w_tmp, f_tmp, w_ntc, f_ntc, w_pwm, f_pwm, w_it, f_it, w_vt, f_vt, w_ocv, f_ocv;

    /* PSU / MAN_PWM modunda cikis soket voltajini, sarjda kablo-telafili aku voltajini goster */
    float vb_disp = (st->state == CHG_STATE_PSU || st->state == CHG_STATE_MANUAL_PWM ||
                     st->state == CHG_STATE_CAL_CABLE) ? m->v_bat_raw : m->v_bat;

    split_fixed2(m->v_in,  &s_vin, &w_vin, &f_vin);
    split_fixed2(vb_disp,  &s_vb,  &w_vb,  &f_vb);
    split_fixed2(m->i_bat, &s_ib,  &w_ib,  &f_ib);
    split_fixed2(st->charged_ah, &s_ah, &w_ah, &f_ah);
    split_fixed1(m->temp_c, &s_tmp, &w_tmp, &f_tmp);
    split_fixed1(m->ntc_temp_c, &s_ntc, &w_ntc, &f_ntc);
    split_fixed1(LtcCtrl_GetPwmPercent(), &s_pwm, &w_pwm, &f_pwm);
    split_fixed2((st->state == CHG_STATE_PSU) ? st->i_target_active : st->i_target_user, &s_it, &w_it, &f_it);
    split_fixed2(st->v_target_active, &s_vt, &w_vt, &f_vt);
    split_fixed2(st->v_ocv, &s_ocv, &w_ocv, &f_ocv);

    char ntc_str[10];
    if (m->ntc_ok) {
        snprintf(ntc_str, sizeof(ntc_str), "%s%d.%01d", (s_ntc ? "-" : ""), w_ntc, f_ntc);
    } else {
        strcpy(ntc_str, "NA");
    }

    int soh_out = (st->soh_pct <= 100U) ? (int)st->soh_pct : -1;
    const SpiFlashInfo_t *fi = SpiFlash_GetInfo();

    int len = snprintf(
        s_tx_buf, sizeof(s_tx_buf),
        "T:VIN=%s%d.%02d,VB=%s%d.%02d,IB=%s%d.%02d,AH=%d.%02d,TMP=%s%d.%01d,NTC=%s,"
        "PWM=%d.%01d,RNG=%u,IT=%d.%02d,VT=%d.%02d,SEC=%lu,ST=%s,BAT=%s,MOD=%s,ERR=%s,"
        "P=%d,SOH=%d,SOC=%u,RM=%u,OCV=%s%d.%02d,DG=%s,CNT=%u,RC=%u,MT=%u,SF=%u,LK=%u\n",
        (s_vin ? "-" : ""), w_vin, f_vin,
        (s_vb  ? "-" : ""), w_vb,  f_vb,
        (s_ib  ? "-" : ""), w_ib,  f_ib,
        w_ah, f_ah,
        (s_tmp ? "-" : ""), w_tmp, f_tmp,
        ntc_str,
        w_pwm, f_pwm,
        LtcCtrl_IsRangeLow() ? 1U : 0U,
        w_it, f_it,
        w_vt, f_vt,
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
        (unsigned int)st->session_count,
        (unsigned int)st->r_cable_mohm,
        st->buzzer_mute ? 1U : 0U,
        fi->present ? (unsigned int)fi->size_mb : 0U,
        s_auth_unlocked ? 0U : 1U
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
