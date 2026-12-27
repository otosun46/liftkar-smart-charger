#ifndef SPI_FLASH_H
#define SPI_FLASH_H

#include "charger_config.h"

/* 32-byte harici SPI Flash oturum/saglik kaydi */
typedef struct {
    uint32_t magic;        /* 0x4C475633 ("LGV3") */
    uint32_t seq;          /* Monoton kayit numarasi */
    uint8_t  profile_id;   /* 0..5 */
    uint8_t  soh_pct;      /* 0..100 veya 255 */
    uint8_t  diag;         /* BatteryDiag_t */
    uint8_t  fault;        /* ChargerFault_t */
    uint16_t r_int_mohm;   /* Olculen R_ic (mOhm) */
    uint16_t v_ocv_mv;     /* Dinlenme voltaji (mV) */
    uint16_t charged_mah;  /* Basilan kapasite (mAh) */
    int16_t  ntc_c10;      /* Ortam sicakligi (0.1 C) */
    uint32_t duration_sec; /* Sarj suresi (sn) */
    uint32_t reserved;
    uint32_t crc;          /* FNV-1a */
} SpiLogRecord_t;

typedef struct {
    bool     present;
    uint8_t  mfr_id;
    uint8_t  mem_type;
    uint8_t  cap_id;
    uint16_t size_mb;      /* Kapasite (Megabyte, orn 4 = W25Q32, 8 = W25Q64, 16 = W25Q128) */
    uint32_t log_count;    /* Kayitli gecerli log sayisi */
} SpiFlashInfo_t;

void SpiFlash_Init(SPI_HandleTypeDef *hspi);
const SpiFlashInfo_t *SpiFlash_GetInfo(void);
bool SpiFlash_AppendLog(const SpiLogRecord_t *rec);
bool SpiFlash_ReadLog(uint32_t idx_from_latest, SpiLogRecord_t *out);

/* BLE-OTA W25Q64 Staging API (0x100000 Header + 0x101000 Payload, max 240 KB) */
#define SPI_OTA_MIN_SIZE    1024U
#define SPI_OTA_MAX_SIZE    (240U * 1024U)

uint32_t SpiFlash_Crc32(uint32_t crc, const uint8_t *buf, uint32_t len);
bool SpiFlash_OtaBegin(uint32_t fw_size);
bool SpiFlash_OtaWriteChunk(uint32_t offset, const uint8_t *data, uint16_t len);
bool SpiFlash_OtaFinalize(uint32_t fw_size, uint32_t expected_crc32);

#endif /* SPI_FLASH_H */
