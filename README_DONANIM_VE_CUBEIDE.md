# Liftkar PT Akıllı Araç Şarj Cihazı (12V / 24V AGM)

**Platform:** STM32F411CEU6 (Black Pill) + LTC3780 Buck-Boost + INA240A3 (`5 mΩ`) + `2×` İdeal Diyot (`SZ-R10010`) + JDY-23 BLE 5.0

---

## 1. Kesin Pinout Tablosu (STM32F411CEU6 Black Pill)

> **Not:** Black Pill üzerindeki dahili `KEY` butonu **`PA0`** pinine bağlı olduğu için analog ölçümleri **`PA1`, `PA2`, `PA3`** pinlerine aldık; `PA0` ise ücretsiz dahili Başlat/Durdur + Mod butonu olarak çalışır!

| Fonksiyon | STM32 Pini | CubeIDE Ayarı | Harici Bağlantı |
| :--- | :--- | :--- | :--- |
| **Mod / Test Butonu** | `PA0` | `GPIO_Input` (Pull-Up) | Black Pill dahili `KEY` butonu (harici buton paralel bağlanabilir) |
| **Araç Giriş Voltajı (`V_IN`)** | `PA1` | `ADC1_IN1` | Giriş `10kΩ / 1kΩ` + `1kΩ` seri + **`100nF`→GND** (`1:11`, maks `36.3V`) |
| **Akü Çıkış Voltajı (`V_BAT`)** | `PA2` | `ADC1_IN2` | Çıkış (ideal diyot sonrası) `10kΩ / 1kΩ` + `1kΩ` seri + **`100nF`→GND** (`1:11`) |
| **Şarj Akımı (`I_BAT`)** | `PA3` | `ADC1_IN3` | `INA240 OUT` → `1kΩ` seri + **`100nF`→GND** (`5mΩ`, `1.65V @ 0A`, `+0.50V/A`) |
| **Voltaj/Akım Kontrol (PWM)** | `PA6` | `TIM3_CH1` (`48 kHz`) | `PA6` → `10kΩ` → **`2×100nF (104) paralel → GND`** → `50kΩ (100k||100k)` → `VR3 (VOSENSE)` |
| **LTC3780 Aç/Kapa** | `PB0` | `GPIO_Output` (Init LOW) | `PB0` → `2kΩ` → `VR1` boşluğu (`LM358 Pin 5 (+)`) — *Normally-OFF* |
| **JDY-23 BLE TX** | `PA9` | `USART1_TX` (`9600 8N1`) | `PA9` → `JDY-23 RXD` (3.3V direkt) |
| **JDY-23 BLE RX** | `PA10` | `USART1_RX` (`9600 8N1`) | `PA10` ← `JDY-23 TXD` (3.3V direkt) |
| **Kırmızı LED (Hata)** | `PB12` | `GPIO_Output` (Init LOW) | `PB12` → `330Ω` → Kırmızı LED (+) → GND |
| **Sarı LED (Şarj)** | `PB13` | `GPIO_Output` (Init LOW) | `PB13` → `330Ω` → Sarı LED (+) → GND |
| **Yeşil LED (Dolu/Float)** | `PB14` | `GPIO_Output` (Init LOW) | `PB14` → `330Ω` → Yeşil LED (+) → GND |
| **Dahili Mavi LED** | `PC13` | `GPIO_Output` (Init HIGH) | Black Pill dahili LED (Active LOW — sistem kalp atışı) |

### Besleme Bağlantıları
- **Mini360 (Buck):** Girişi (`+IN` / `-IN`) giriş ideal diyodundan sonra (`LTC3780 +IN / -IN`), çıkışı **önce `5.00V` ayarlanıp** → Black Pill `5V` ve `GND` pinlerine bağlanır.
- **Black Pill `3V3` ve `GND`:** → `INA240A3 (VCC / GND)` + `JDY-23 (VCC / GND)`.
- **Şase kuralı:** Tüm kontrol elektroniğinin `GND`'si tek noktadan **`LTC3780 -IN`** hattına gider (`-OUT` ile asla harici kısa devre yapılmaz!).

---

## 2. PWM RC Filtre Devresi (`2 × 104` Seramik ile)

```
STM32 PA6 (48kHz PWM) ──[ 10 kΩ ]──┬──[ 50 kΩ (100k || 100k) ]──► VR3 (VOSENSE)
                                   │
                           [104] ──┴── [104]   (2 × 100nF paralel = 200nF)
                                   │
                                  GND (-IN)
```

* Kesim frekansı: **`~80 Hz`**, 48 kHz PWM'de `VOSENSE` dalgalanması **`< 2 mV`** (saf DC).
* Kalibrasyon (zaten doğrulandı): `0% PWM (0V) → 29.20V`, `100% PWM (3.3V) → 8.40V`.

---

## 3. STM32CubeIDE `.ioc` Kurulum Adımları (3 Dakika)

STM32CubeIDE'de **File → New → STM32 Project** → MCU: **`STM32F411CEUx`** seçip şu ayarları yap:

1. **System Core → RCC:**
   - High Speed Clock (HSE): **Crystal/Ceramic Resonator** *(Black Pill'de 25 MHz kristal var)*.
2. **System Core → SYS:**
   - Debug: **Serial Wire** *(SWD — ST-Link için şart!)*.
3. **Clock Configuration:**
   - Input frequency: **`25` MHz** → PLL Source Mux: **HSE**
   - `PLLM = /25`, `PLLN = ×192`, `PLLP = /2` → **`SYSCLK = 96 MHz`**
   - `APB1 Prescaler = /2` (`48 MHz`, APB1 Timer clocks otomatik **`96 MHz`** olur)
   - `APB2 Prescaler = /1` (`96 MHz`)
4. **Analog → ADC1:**
   - Aktif kanallar: **`IN1`** (`PA1`), **`IN2`** (`PA2`), **`IN3`** (`PA3`), **`Temperature Sensor Channel`**, **`Vrefint Channel`**.
   - Parameter Settings:
     - Clock Prescaler: **`PCLK2 divided by 4`** (`24 MHz`)
     - Resolution: **`12 bits`**
     - Scan Conversion Mode: **`Disabled`** *(yazılım tek tek kanal seçip 64× oversampling yapıyor — DMA ayarı gerekmez, sıfır hata!)*
     - Continuous Conversion Mode: **`Disabled`**
     - Sampling Time (Rank 1): **`144 Cycles`** *(yüksek doğruluk, özellikle `Vrefint` ve `TempSensor` için gerekli)*.
5. **Timers → TIM3:**
   - Channel1: **`PWM Generation CH1`** (`PA6`)
   - Prescaler (`PSC`): **`0`**
   - Counter Period (`ARR`): **`1999`** → `96 MHz / 2000 = 48.0 kHz` PWM!
   - Pulse: **`1999`** *(başlangıçta %100 duty = en düşük voltaj `8.4V` — ekstra emniyet!)*.
6. **Connectivity → USART1:**
   - Mode: **`Asynchronous`** (`PA9` TX, `PA10` RX)
   - Baud Rate: **`9600`** Bits/s, 8-N-1
   - NVIC Settings: **`USART1 global interrupt` → Enabled!**
7. **System Core → IWDG:**
   - Activated: **Checked**
   - Prescaler: **`32`**, Reload (`Down-counter`): **`1000`** *(~1 saniye donanım Watchdog — yazılım takılırsa reset + `PB0` LOW = LTC3780 anında kapanır!)*.
8. **Pinout (GPIO):**
   - `PA0`: `GPIO_Input` (Pull-up) — User Label: `BTN_KEY`
   - `PB0`: `GPIO_Output` (Init LOW) — User Label: `LTC_EN`
   - `PB12`: `GPIO_Output` (Init LOW) — User Label: `LED_RED`
   - `PB13`: `GPIO_Output` (Init LOW) — User Label: `LED_YEL`
   - `PB14`: `GPIO_Output` (Init LOW) — User Label: `LED_GRN`
   - `PC13`: `GPIO_Output` (Init HIGH) — User Label: `LED_SYS`

### Kodları Projeye Ekleme
1. CubeIDE'de **Project → Generate Code** yap.
2. Bu klasördeki `firmware/Core/Inc/*.h` dosyalarını projenin `Core/Inc/` içine, `firmware/Core/Src/*.c` dosyalarını `Core/Src/` içine kopyala.
3. CubeIDE'nin ürettiği `Core/Src/main.c` içine **sadece 3 satır** ekle:
   - `/* USER CODE BEGIN Includes */` altına: `#include "app_main.h"`
   - `/* USER CODE BEGIN 2 */` altına: `App_Init();`
   - `/* USER CODE BEGIN WHILE */` döngüsünün içine: `App_Loop();`
4. **Build Settings (float `printf` için):**
   - `Project → Properties → C/C++ Build → Settings → MCU Settings` → **"Use float with printf from newlib-nano"** kutusunu işaretle (veya bizim kodumuz `snprintf` içinde tam sayı/mV formatı kullandığı için işaretlemesen bile çalışır!).

---

## 4. BLE Komut Listesi (JDY-23 — `9600 bps`)

Telefonda hem hazır **Serial Bluetooth Terminal (BLE)** ile hem de `app/index.html` Web Bluetooth uygulamamızla kullanabilirsin:

| Komut | İşlev |
| :--- | :--- |
| `START` | Şarjı başlat (aküyü algılar ve yumuşak başlatır) |
| `STOP` | Şarjı durdur (`PB0 = LOW`, bekleme moduna geç) |
| `MODE=BENCH` | Ev / Masa Test Modu (`V_IN > 10.8V` iken çalışır, 12V adaptör için) |
| `MODE=CAR` | Taksi Araç Modu (`V_IN > 13.2V` 15sn motor algılama, `<12.5V` stop) |
| `ISET=1.50` | Hedef Bulk şarj akımını ayarla (`0.30` – `2.50` A) |
| `RESET` | Hata (`FAULT`) durumunu temizle |
| `CALZERO` | Kapalıyken INA240 0A referansını yeniden kalibre et |
| `PWM=50` | *(Sadece masa testi)* Açık çevrim manuel PWM testi (`0`–`100`, akü bağlamadan!) |
| `PWM=OFF` | Manuel PWM testinden çık ve LTC3780'yi kapat |
| `INFO` | Güncel ayarları ve profil özetini gönder |
