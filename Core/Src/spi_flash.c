#include "spi_flash.h"
#include <string.h>

#if USE_IWDG
extern IWDG_HandleTypeDef hiwdg;
#endif

#define W25Q_CMD_WRITE_ENABLE   0x06U
#define W25Q_CMD_READ_SR1       0x05U
#define W25Q_CMD_READ_DATA      0x03U
#define W25Q_CMD_PAGE_PROGRAM   0x02U
#define W25Q_CMD_SECTOR_ERASE   0x20U
#define W25Q_CMD_JEDEC_ID       0x9FU
#define W25Q_CMD_RELEASE_PD     0xABU

#define SPI_LOG_MAGIC           0x4C475633U  /* "LGV3" */
#define SPI_LOG_SECTOR_COUNT    16U          /* 16 x 4KB = 64KB = 2048 log kaydi */
#define SPI_LOG_SECTOR_SIZE     4096U
#define SPI_LOG_REC_SIZE        32U
#define SPI_LOG_MAX_RECS        ((SPI_LOG_SECTOR_COUNT * SPI_LOG_SECTOR_SIZE) / SPI_LOG_REC_SIZE)

_Static_assert(sizeof(SpiLogRecord_t) == SPI_LOG_REC_SIZE, "SpiLogRecord_t must be 32 bytes");

static SPI_HandleTypeDef *s_hspi = NULL;
static SpiFlashInfo_t s_info;
static uint32_t s_next_slot = 0U;
static uint32_t s_last_seq  = 0U;

static inline void cs_low(void)
{
    HAL_GPIO_WritePin(CHG_FLASH_CS_PORT, CHG_FLASH_CS_PIN, GPIO_PIN_RESET);
}

static inline void cs_high(void)
{
    HAL_GPIO_WritePin(CHG_FLASH_CS_PORT, CHG_FLASH_CS_PIN, GPIO_PIN_SET);
}

static uint32_t calc_log_crc(const SpiLogRecord_t *r)
{
    const uint32_t *w = (const uint32_t *)r;
    size_t n = (sizeof(SpiLogRecord_t) / 4U) - 1U;
    uint32_t h = 2166136261U;
    for (size_t i = 0; i < n; i++) {
        h ^= w[i];
        h *= 16777619U;
    }
    return h;
}

static bool wait_ready(uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    uint8_t cmd = W25Q_CMD_READ_SR1;
    uint8_t sr = 0xFFU;

    while ((HAL_GetTick() - start) < timeout_ms) {
#if USE_IWDG
        HAL_IWDG_Refresh(&hiwdg);
#endif
        cs_low();
        HAL_SPI_Transmit(s_hspi, &cmd, 1U, 10U);
        HAL_SPI_Receive(s_hspi, &sr, 1U, 10U);
        cs_high();
        if ((sr & 0x01U) == 0U) {
            return true;
        }
        HAL_Delay(1U);
    }
    return false;
}

static void write_enable(void)
{
    uint8_t cmd = W25Q_CMD_WRITE_ENABLE;
    cs_low();
    HAL_SPI_Transmit(s_hspi, &cmd, 1U, 10U);
    cs_high();
}

static bool read_bytes(uint32_t addr, uint8_t *buf, uint16_t len)
{
    uint8_t hdr[4] = {
        W25Q_CMD_READ_DATA,
        (uint8_t)(addr >> 16),
        (uint8_t)(addr >> 8),
        (uint8_t)(addr)
    };
    cs_low();
    bool ok = (HAL_SPI_Transmit(s_hspi, hdr, 4U, 20U) == HAL_OK) &&
              (HAL_SPI_Receive(s_hspi, buf, len, 50U) == HAL_OK);
    cs_high();
    return ok;
}

static bool erase_sector(uint32_t addr)
{
    write_enable();
    uint8_t hdr[4] = {
        W25Q_CMD_SECTOR_ERASE,
        (uint8_t)(addr >> 16),
        (uint8_t)(addr >> 8),
        (uint8_t)(addr)
    };
    cs_low();
    HAL_SPI_Transmit(s_hspi, hdr, 4U, 20U);
    cs_high();
    return wait_ready(450U);
}

static bool program_bytes(uint32_t addr, const uint8_t *buf, uint16_t len)
{
    write_enable();
    uint8_t hdr[4] = {
        W25Q_CMD_PAGE_PROGRAM,
        (uint8_t)(addr >> 16),
        (uint8_t)(addr >> 8),
        (uint8_t)(addr)
    };
    cs_low();
    bool ok = (HAL_SPI_Transmit(s_hspi, hdr, 4U, 20U) == HAL_OK) &&
              (HAL_SPI_Transmit(s_hspi, (uint8_t *)buf, len, 50U) == HAL_OK);
    cs_high();
    if (!ok) {
        return false;
    }
    return wait_ready(30U);
}

static bool buf_is_erased(const uint8_t *buf, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (buf[i] != 0xFFU) {
            return false;
        }
    }
    return true;
}

void SpiFlash_Init(SPI_HandleTypeDef *hspi)
{
    memset(&s_info, 0, sizeof(s_info));
    s_hspi = hspi;
    s_next_slot = 0U;
    s_last_seq  = 0U;

    if (s_hspi == NULL) {
        return;
    }

    cs_high();
    HAL_Delay(2U);

    /* Uyku modundan uyandir */
    uint8_t wake = W25Q_CMD_RELEASE_PD;
    cs_low();
    HAL_SPI_Transmit(s_hspi, &wake, 1U, 10U);
    cs_high();
    HAL_Delay(1U);

    /* JEDEC ID oku (0x9F) */
    uint8_t cmd = W25Q_CMD_JEDEC_ID;
    uint8_t id[3] = {0, 0, 0};
    cs_low();
    HAL_SPI_Transmit(s_hspi, &cmd, 1U, 10U);
    HAL_SPI_Receive(s_hspi, id, 3U, 10U);
    cs_high();

    if (id[0] == 0x00U || id[0] == 0xFFU || id[2] < 0x11U || id[2] > 0x1AU) {
        s_info.present = false;
        return;
    }

    s_info.present  = true;
    s_info.mfr_id   = id[0];
    s_info.mem_type = id[1];
    s_info.cap_id   = id[2];
    /* Kapasite hesabi: 2^cap_id bayt -> MB */
    if (id[2] >= 0x14U) {
        s_info.size_mb = (uint16_t)(1U << (id[2] - 0x14U));
    } else {
        s_info.size_mb = 1U;
    }

    /* Hizli tarama: son yazilan log slotunu bul */
    SpiLogRecord_t tmp;
    uint32_t valid_cnt = 0U;
    for (uint32_t i = 0; i < SPI_LOG_MAX_RECS; i++) {
        uint32_t addr = i * SPI_LOG_REC_SIZE;
        if (!read_bytes(addr, (uint8_t *)&tmp, SPI_LOG_REC_SIZE)) {
            break;
        }
        if (buf_is_erased((const uint8_t *)&tmp, SPI_LOG_REC_SIZE)) {
            s_next_slot = i;
            break;
        }
        if (tmp.magic == SPI_LOG_MAGIC && tmp.crc == calc_log_crc(&tmp)) {
            valid_cnt++;
            if (tmp.seq >= s_last_seq) {
                s_last_seq = tmp.seq;
                s_next_slot = (i + 1U) % SPI_LOG_MAX_RECS;
            }
        }
    }
    s_info.log_count = valid_cnt;
}

const SpiFlashInfo_t *SpiFlash_GetInfo(void)
{
    return &s_info;
}

bool SpiFlash_AppendLog(const SpiLogRecord_t *rec)
{
    if (!s_info.present || s_hspi == NULL || rec == NULL) {
        return false;
    }

    SpiLogRecord_t out;
    memcpy(&out, rec, sizeof(out));
    out.magic = SPI_LOG_MAGIC;
    out.seq   = ++s_last_seq;
    out.crc   = calc_log_crc(&out);

    uint32_t addr = s_next_slot * SPI_LOG_REC_SIZE;

    /* Yeni sektor basina geldiysek ve bos degilse sil (ring buffer) */
    if ((addr % SPI_LOG_SECTOR_SIZE) == 0U) {
        uint8_t probe[SPI_LOG_REC_SIZE];
        if (read_bytes(addr, probe, SPI_LOG_REC_SIZE) && !buf_is_erased(probe, SPI_LOG_REC_SIZE)) {
            if (!erase_sector(addr)) {
                return false;
            }
        }
    }

    if (!program_bytes(addr, (const uint8_t *)&out, SPI_LOG_REC_SIZE)) {
        return false;
    }

    s_next_slot = (s_next_slot + 1U) % SPI_LOG_MAX_RECS;
    if (s_info.log_count < SPI_LOG_MAX_RECS) {
        s_info.log_count++;
    }
    return true;
}

bool SpiFlash_ReadLog(uint32_t idx_from_latest, SpiLogRecord_t *out)
{
    if (!s_info.present || s_hspi == NULL || out == NULL || s_info.log_count == 0U) {
        return false;
    }
    if (idx_from_latest >= s_info.log_count || idx_from_latest >= SPI_LOG_MAX_RECS) {
        return false;
    }

    uint32_t slot = (s_next_slot + SPI_LOG_MAX_RECS - 1U - idx_from_latest) % SPI_LOG_MAX_RECS;
    uint32_t addr = slot * SPI_LOG_REC_SIZE;

    if (!read_bytes(addr, (uint8_t *)out, SPI_LOG_REC_SIZE)) {
        return false;
    }
    return (out->magic == SPI_LOG_MAGIC && out->crc == calc_log_crc(out));
}

/* =========================================================================
 *  BLE-OTA W25Q64 Staging (Bootloader ile birebir uyumlu)
 * ========================================================================= */
#define OTA_HDR_ADDR        0x100000U
#define OTA_DATA_ADDR       0x101000U
#define OTA_HDR_MAGIC       0x4F544133U   /* "OTA3" */
#define OTA_STATE_PENDING   0x50454E44U   /* "PEND" */
#define OTA_APP_BASE        0x08004000U
#define OTA_APP_END         0x08060000U

typedef struct {
    uint32_t magic;
    uint32_t state;
    uint32_t size;
    uint32_t crc32;
    uint32_t header_crc;
} SpiOtaHeader_t;

uint32_t SpiFlash_Crc32(uint32_t crc, const uint8_t *buf, uint32_t len)
{
    crc = ~crc;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= (uint32_t)buf[i];
        for (uint32_t b = 0; b < 8U; b++) {
            uint32_t mask = -(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

bool SpiFlash_OtaBegin(uint32_t fw_size)
{
    if (!s_info.present || s_hspi == NULL || fw_size < SPI_OTA_MIN_SIZE || fw_size > SPI_OTA_MAX_SIZE) {
        return false;
    }
    /* 1. Once eski basligi sil (yarida kalirsa bootloader kesinlikle dokunmaz) */
    if (!erase_sector(OTA_HDR_ADDR)) {
        return false;
    }
    /* 2. Gerekli sayida 4KB payload sektorunu temizle */
    uint32_t n_sec = (fw_size + SPI_LOG_SECTOR_SIZE - 1U) / SPI_LOG_SECTOR_SIZE;
    for (uint32_t i = 0; i < n_sec; i++) {
        if (!erase_sector(OTA_DATA_ADDR + (i * SPI_LOG_SECTOR_SIZE))) {
            return false;
        }
    }
    return true;
}

bool SpiFlash_OtaWriteChunk(uint32_t offset, const uint8_t *data, uint16_t len)
{
    if (!s_info.present || s_hspi == NULL || data == NULL || len == 0U) {
        return false;
    }
    if ((offset + (uint32_t)len) > SPI_OTA_MAX_SIZE) {
        return false;
    }

    uint32_t addr = OTA_DATA_ADDR + offset;
    uint16_t rem = len;
    const uint8_t *p = data;

    /* W25Q64 sayfa sinirini (256 byte) asmadan guvenle parcalayarak yaz */
    while (rem > 0U) {
        uint16_t page_room = (uint16_t)(256U - (addr & 0xFFU));
        uint16_t step = (rem < page_room) ? rem : page_room;
        if (!program_bytes(addr, p, step)) {
            return false;
        }
        addr += step;
        p    += step;
        rem  -= step;
    }
    return true;
}

bool SpiFlash_OtaFinalize(uint32_t fw_size, uint32_t expected_crc32)
{
    if (!s_info.present || s_hspi == NULL || fw_size < SPI_OTA_MIN_SIZE || fw_size > SPI_OTA_MAX_SIZE) {
        return false;
    }

    /* 1. Harici W25Q64 uzerinden tum imaji geri okuyup CRC-32 + Vektor Tablosu dogrula! */
    uint8_t buf[256];
    uint32_t crc = 0U;
    uint32_t vec0 = 0U, vec1 = 0U;

    for (uint32_t off = 0; off < fw_size; off += 256U) {
#if USE_IWDG
        HAL_IWDG_Refresh(&hiwdg);
#endif
        uint16_t chunk = (uint16_t)(((fw_size - off) > 256U) ? 256U : (fw_size - off));
        if (!read_bytes(OTA_DATA_ADDR + off, buf, chunk)) {
            return false;
        }
        if (off == 0U) {
            vec0 = (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) | ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
            vec1 = (uint32_t)buf[4] | ((uint32_t)buf[5] << 8) | ((uint32_t)buf[6] << 16) | ((uint32_t)buf[7] << 24);
        }
        crc = SpiFlash_Crc32(crc, buf, chunk);
    }

    if (crc != expected_crc32) {
        return false;
    }
    /* Yanlis dosya / 0x08000000 derlenmis dosya korumasi */
    if (vec0 < 0x20000400U || vec0 > 0x20020000U || (vec0 & 3U) != 0U) {
        return false;
    }
    if (vec1 < OTA_APP_BASE || vec1 >= OTA_APP_END || (vec1 & 1U) == 0U) {
        return false;
    }

    /* 2. %100 dogrulandi -> Bootloader icin PEND basligini yaz */
    SpiOtaHeader_t hdr;
    hdr.magic      = OTA_HDR_MAGIC;
    hdr.state      = OTA_STATE_PENDING;
    hdr.size       = fw_size;
    hdr.crc32      = expected_crc32;
    hdr.header_crc = SpiFlash_Crc32(0U, (const uint8_t *)&hdr, 16U);

    return program_bytes(OTA_HDR_ADDR, (const uint8_t *)&hdr, sizeof(hdr));
}
