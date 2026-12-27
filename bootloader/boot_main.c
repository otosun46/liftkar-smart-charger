/* =========================================================================
 *  OTOSUN SmartCharge SC-24 — Unbrickable 16 KB W25Q64 BLE-OTA Bootloader
 *  Location : STM32F411CEU6 Internal Flash Sector 0 (0x08000000, 16 KB)
 *  App Slot : Sectors 1..6 (0x08004000 .. 0x0805FFFF, 368 KB)
 *  Settings : Sector 7     (0x08060000, 128 KB — NEVER TOUCHED!)
 *  W25Q64   : Header @ 0x100000 (4 KB), Payload @ 0x101000 (max 240 KB)
 * ========================================================================= */
#include "stm32f411xe.h"
#include <stdint.h>

#define APP_BASE_ADDR       0x08004000U
#define APP_END_ADDR        0x08060000U

#define OTA_HDR_ADDR        0x100000U
#define OTA_DATA_ADDR       0x101000U
#define OTA_HDR_MAGIC       0x4F544133U   /* "OTA3" */
#define OTA_STATE_PENDING   0x50454E44U   /* "PEND" */
#define OTA_MIN_SIZE        1024U
#define OTA_MAX_SIZE        (240U * 1024U)

/* W25Q64 commands */
#define W25Q_CMD_WREN       0x06U
#define W25Q_CMD_RDSR1      0x05U
#define W25Q_CMD_READ       0x03U
#define W25Q_CMD_SE4K       0x20U
#define W25Q_CMD_WAKE       0xABU

typedef struct {
    uint32_t magic;
    uint32_t state;
    uint32_t size;
    uint32_t crc32;
    uint32_t header_crc;
} OtaHeader_t;

extern uint32_t _estack;
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss;

void Reset_Handler(void);
void Default_Handler(void);
static void boot_main(void);

__attribute__((section(".isr_vector"), used))
const uint32_t g_boot_vectors[16] = {
    (uint32_t)&_estack,
    (uint32_t)Reset_Handler,
    (uint32_t)Default_Handler,
    (uint32_t)Default_Handler,
    (uint32_t)Default_Handler,
    (uint32_t)Default_Handler,
    (uint32_t)Default_Handler,
    0, 0, 0, 0,
    (uint32_t)Default_Handler,
    (uint32_t)Default_Handler,
    0,
    (uint32_t)Default_Handler,
    (uint32_t)Default_Handler
};

void Default_Handler(void)
{
    while (1) { }
}

void Reset_Handler(void)
{
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;
    while (dst < &_edata) {
        *dst++ = *src++;
    }
    dst = &_sbss;
    while (dst < &_ebss) {
        *dst++ = 0U;
    }
    boot_main();
    while (1) { }
}

static void delay_cycles(volatile uint32_t n)
{
    while (n--) {
        __NOP();
    }
}

static inline void iwdg_kick(void)
{
    IWDG->KR = 0xAAAAU;
}

/* Standard IEEE 802.3 CRC-32 (bitwise, tiny code size) */
static uint32_t crc32_update(uint32_t crc, const uint8_t *buf, uint32_t len)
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

/* --- GPIO & SPI1 (PA4=CS, PA5=SCK, PA6=MISO, PA7=MOSI @ 2 MHz) --- */
static inline void cs_low(void)  { GPIOA->BSRR = (1U << (4U + 16U)); }
static inline void cs_high(void) { GPIOA->BSRR = (1U << 4U); }

static void hw_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN;
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
    __DSB();

    /* PB0 (LTC_EN) = LOW, PB12 (GRN), PB13 (YEL), PB14 (RED), PB15 (LED_GND) = LOW */
    GPIOB->BSRR = (1U << (0U + 16U)) | (1U << (12U + 16U)) | (1U << (13U + 16U)) |
                  (1U << (14U + 16U)) | (1U << (15U + 16U));
    GPIOB->MODER &= ~((3U << 0U) | (3U << 24U) | (3U << 26U) | (3U << 28U) | (3U << 30U));
    GPIOB->MODER |=  ((1U << 0U) | (1U << 24U) | (1U << 26U) | (1U << 28U) | (1U << 30U));

    /* PA4 = CS Output HIGH */
    cs_high();
    GPIOA->MODER &= ~(3U << 8U);
    GPIOA->MODER |=  (1U << 8U);
    GPIOA->OSPEEDR |= (2U << 8U);

    /* PA5, PA6, PA7 = AF5 (SPI1) */
    GPIOA->MODER &= ~((3U << 10U) | (3U << 12U) | (3U << 14U));
    GPIOA->MODER |=  ((2U << 10U) | (2U << 12U) | (2U << 14U));
    GPIOA->OSPEEDR |= ((2U << 10U) | (2U << 12U) | (2U << 14U));
    GPIOA->AFR[0] &= ~((0xFU << 20U) | (0xFU << 24U) | (0xFU << 28U));
    GPIOA->AFR[0] |=  ((5U << 20U) | (5U << 24U) | (5U << 28U));

    /* SPI1: Master, Software NSS, 16 MHz / 8 = 2 MHz, Mode 0 */
    SPI1->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | (2U << SPI_CR1_BR_Pos);
    SPI1->CR1 |= SPI_CR1_SPE;
}

static uint8_t spi_xfer(uint8_t b)
{
    while ((SPI1->SR & SPI_SR_TXE) == 0U) { }
    *(__IO uint8_t *)&SPI1->DR = b;
    while ((SPI1->SR & SPI_SR_RXNE) == 0U) { }
    return *(__IO uint8_t *)&SPI1->DR;
}

static void w25q_wake(void)
{
    cs_low();
    spi_xfer(W25Q_CMD_WAKE);
    cs_high();
    delay_cycles(20000U);
}

static void w25q_read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    cs_low();
    spi_xfer(W25Q_CMD_READ);
    spi_xfer((uint8_t)(addr >> 16));
    spi_xfer((uint8_t)(addr >> 8));
    spi_xfer((uint8_t)(addr));
    for (uint32_t i = 0; i < len; i++) {
        buf[i] = spi_xfer(0xFFU);
    }
    cs_high();
}

static void w25q_erase_4k(uint32_t addr)
{
    cs_low();
    spi_xfer(W25Q_CMD_WREN);
    cs_high();
    delay_cycles(200U);

    cs_low();
    spi_xfer(W25Q_CMD_SE4K);
    spi_xfer((uint8_t)(addr >> 16));
    spi_xfer((uint8_t)(addr >> 8));
    spi_xfer((uint8_t)(addr));
    cs_high();

    for (uint32_t t = 0; t < 200000U; t++) {
        iwdg_kick();
        cs_low();
        spi_xfer(W25Q_CMD_RDSR1);
        uint8_t sr = spi_xfer(0xFFU);
        cs_high();
        if ((sr & 0x01U) == 0U) {
            break;
        }
        delay_cycles(200U);
    }
}

/* --- Internal STM32F411 Flash Erase & Word Program (Sectors 1..6 ONLY!) --- */
static void flash_wait(void)
{
    while ((FLASH->SR & FLASH_SR_BSY) != 0U) {
        iwdg_kick();
    }
}

static void flash_unlock(void)
{
    if ((FLASH->CR & FLASH_CR_LOCK) != 0U) {
        FLASH->KEYR = 0x45670123U;
        FLASH->KEYR = 0xCDEF89ABU;
    }
}

static void flash_lock(void)
{
    FLASH->CR |= FLASH_CR_LOCK;
}

static void flash_erase_sector(uint32_t sector)
{
    /* Safety guard: NEVER allow erasing Sector 0 (bootloader) or Sector 7 (settings) */
    if (sector < 1U || sector > 6U) {
        return;
    }
    flash_wait();
    FLASH->SR = FLASH_SR_PGSERR | FLASH_SR_PGPERR | FLASH_SR_PGAERR | FLASH_SR_WRPERR | FLASH_SR_EOP;
    FLASH->CR = (2U << FLASH_CR_PSIZE_Pos) | (sector << FLASH_CR_SNB_Pos) | FLASH_CR_SER;
    FLASH->CR |= FLASH_CR_STRT;
    flash_wait();
    FLASH->CR &= ~(FLASH_CR_SER | FLASH_CR_SNB_Msk);
}

static void flash_program_word(uint32_t addr, uint32_t word)
{
    if (addr < APP_BASE_ADDR || addr >= APP_END_ADDR) {
        return;
    }
    flash_wait();
    FLASH->CR = (2U << FLASH_CR_PSIZE_Pos) | FLASH_CR_PG;
    *(volatile uint32_t *)addr = word;
    flash_wait();
    FLASH->CR &= ~FLASH_CR_PG;
}

static int valid_app_vectors(uint32_t sp, uint32_t reset_vec)
{
    if (sp < 0x20000400U || sp > 0x20020000U || (sp & 3U) != 0U) {
        return 0;
    }
    if (reset_vec < APP_BASE_ADDR || reset_vec >= APP_END_ADDR || (reset_vec & 1U) == 0U) {
        return 0;
    }
    return 1;
}

static void try_apply_ota(void)
{
    OtaHeader_t hdr;
    w25q_read(OTA_HDR_ADDR, (uint8_t *)&hdr, sizeof(hdr));

    if (hdr.magic != OTA_HDR_MAGIC || hdr.state != OTA_STATE_PENDING) {
        return;
    }
    if (hdr.size < OTA_MIN_SIZE || hdr.size > OTA_MAX_SIZE) {
        return;
    }
    if (crc32_update(0U, (const uint8_t *)&hdr, 16U) != hdr.header_crc) {
        return;
    }

    /* 1. Verify full W25Q64 payload CRC-32 and vector table BEFORE erasing internal Flash! */
    uint8_t buf[256];
    uint32_t crc = 0U;
    uint32_t vec0 = 0U, vec1 = 0U;
    for (uint32_t off = 0; off < hdr.size; off += 256U) {
        iwdg_kick();
        uint32_t chunk = (hdr.size - off > 256U) ? 256U : (hdr.size - off);
        w25q_read(OTA_DATA_ADDR + off, buf, chunk);
        if (off == 0U) {
            vec0 = (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) | ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
            vec1 = (uint32_t)buf[4] | ((uint32_t)buf[5] << 8) | ((uint32_t)buf[6] << 16) | ((uint32_t)buf[7] << 24);
        }
        crc = crc32_update(crc, buf, chunk);
    }
    if (crc != hdr.crc32 || !valid_app_vectors(vec0, vec1)) {
        /* Invalid/corrupt staged image -> clear header so boot stays fast & safe */
        w25q_erase_4k(OTA_HDR_ADDR);
        return;
    }

    /* 2. Yellow LED ON while erasing & flashing internal Sectors 1..N */
    GPIOB->BSRR = (1U << 13U);

    static const uint32_t sec_end[7] = {
        0x08004000U, /* 0 (unused) */
        0x08008000U, /* Sector 1: 16K */
        0x0800C000U, /* Sector 2: 16K */
        0x08010000U, /* Sector 3: 16K */
        0x08020000U, /* Sector 4: 64K */
        0x08040000U, /* Sector 5: 128K */
        0x08060000U  /* Sector 6: 128K */
    };
    uint32_t img_end = APP_BASE_ADDR + hdr.size;

    flash_unlock();
    for (uint32_t s = 1U; s <= 6U; s++) {
        uint32_t sec_start = sec_end[s - 1U];
        if (sec_start < img_end) {
            flash_erase_sector(s);
        }
    }

    /* 3. Copy payload word-by-word from W25Q64 to 0x08004000 */
    uint32_t blink = 0U;
    for (uint32_t off = 0; off < hdr.size; off += 256U) {
        iwdg_kick();
        uint32_t chunk = (hdr.size - off > 256U) ? 256U : (hdr.size - off);
        for (uint32_t k = 0; k < 256U; k++) buf[k] = 0xFFU;
        w25q_read(OTA_DATA_ADDR + off, buf, chunk);

        uint32_t words = (chunk + 3U) >> 2;
        for (uint32_t w = 0; w < words; w++) {
            uint32_t val = (uint32_t)buf[w * 4U] |
                           ((uint32_t)buf[w * 4U + 1U] << 8) |
                           ((uint32_t)buf[w * 4U + 2U] << 16) |
                           ((uint32_t)buf[w * 4U + 3U] << 24);
            flash_program_word(APP_BASE_ADDR + off + (w * 4U), val);
        }

        /* Fast Yellow LED flicker during copy */
        if (((++blink) & 7U) == 0U) {
            GPIOB->ODR ^= (1U << 13U);
        }
    }
    flash_lock();

    /* 4. Re-verify internal Flash CRC-32! Only clear PEND if 100% verified! */
    uint32_t verify_crc = crc32_update(0U, (const uint8_t *)APP_BASE_ADDR, hdr.size);
    if (verify_crc == hdr.crc32) {
        w25q_erase_4k(OTA_HDR_ADDR);
        GPIOB->BSRR = (1U << (13U + 16U)) | (1U << 12U); /* Yellow OFF, Green ON briefly */
        delay_cycles(600000U);
        GPIOB->BSRR = (1U << (12U + 16U));
    }
}

static void jump_to_app(void)
{
    uint32_t app_sp    = *(volatile uint32_t *)APP_BASE_ADDR;
    uint32_t app_reset = *(volatile uint32_t *)(APP_BASE_ADDR + 4U);

    if (!valid_app_vectors(app_sp, app_reset)) {
        /* No valid application at 0x08004000 yet -> blink Red LED slowly */
        while (1) {
            iwdg_kick();
            GPIOB->ODR ^= (1U << 14U);
            delay_cycles(800000U);
        }
    }

    /* Cleanly disable SPI1 before handing over to app (keep PB0=LOW!) */
    SPI1->CR1 = 0U;
    RCC->APB2RSTR |= RCC_APB2RSTR_SPI1RST;
    RCC->APB2RSTR &= ~RCC_APB2RSTR_SPI1RST;
    RCC->APB2ENR &= ~RCC_APB2ENR_SPI1EN;

    __disable_irq();
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;
    SCB->VTOR = APP_BASE_ADDR;
    __DSB();
    __ISB();
    __set_MSP(app_sp);
    __enable_irq();
    ((void (*)(void))app_reset)();
}

static void boot_main(void)
{
    hw_init();
    w25q_wake();
    try_apply_ota();
    jump_to_app();
}
