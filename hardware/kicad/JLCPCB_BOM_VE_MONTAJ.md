# OTOSUN SmartCharge SC-24 PRO (V3.1) — KiCad 10.0 & JLCPCB PCBA Rehberi

Bu klasör **KiCad 10.0** ile doğrudan açılabilen, **ERC = 0 hata** ve **yerleşim/çakışma DRC = 0 hata** olarak doğrulanmış tam şema ve baskı devre projesini içerir:

- **`otosun_sc24.kicad_pro`** — Proje ayarları + JLCPCB **2 katman / 2 oz bakır** tasarım kuralları (`POWER_HIGH_CURR = 2.5 mm`, `ANALOG_KELVIN = 0.25 mm`)
- **`otosun_sc24.kicad_sch`** — Tam kendi kendine yeten şema (harici kütüphane gerektirmez, tüm LCSC kodları gömülü)
- **`otosun_sc24.kicad_pcb`** — **Kradex ZP150.100.45UJH** (`140.0 × 90.0 mm`, `4× 11.0×14.5 mm` köşe çentikli, `10× M3` vida delikli) birebir çerçeve, **Taslak V3** ön yerleşimli tüm ayak izleri, `LTC3780` altı `4×5` termal via ızgarası, `B.Cu` GND bakır düzlemi ve `JDY-23` anten altı bakırsız Keepout bölgesi!

---

## 1. JLCPCB Fabrika SMD Dizgi Listesi (PCBA — Üst Yüzey)

| Ref | Değer | Paket | Adet | LCSC Kodu | Not |
| :--- | :--- | :--- | :---: | :--- | :--- |
| **U1, U3** | `LM74700QDBVRQ1` | `SOT-23-6` | 2 | **`C2941042`** | Giriş & Çıkış Otomotiv İdeal Diyot (`3.2–65 V`) |
| **Q1, Q2** | `60V ≥25A N-MOSFET` | `TO-252-2` | 2 | **`C5350883`** | `25N06` *(veya stokta daha düşük `Rds(on)` `60V TO-252`)* |
| **U2** | `INA240A3DR` | `SOIC-8` | 1 | **`C2060584`** | `Gain = 100 V/V`, `-4V..+80V`, sıfır sürüklenme |
| **R_SH1, R_SH2** | `10 mΩ %1 3W` | `2512` | 2 | **`C393070`** | Paralel **`5.0 mΩ`** şönt (`TA-I RLP25FEGR010`) |
| **D5** | `SS34` (`40V 3A` Schottky) | `SMA` | 1 | **`C8678`** | `TPS5430 5V` ↔ `STM32 USB-C` geri besleme koruması |
| **D3, D4** | `1N4148WS` | `SOD-323` | 2 | **`C2128`** | `PB8` Alt Kademe diyodu + Buzzer ters-EMK diyodu |
| **Q3** | `2N7002` | `SOT-23` | 1 | **`C8545`** | `PB15` aktif buzzer sürücü (opsiyonel) |
| **R2, R6, R8, R10, R12, R16** | `10 kΩ %1` | `0805` | 6 | **`C17414`** | Bölücüler (`V_IN`, `V_BAT`, `NTC`, `IGN`), PWM RC |
| **R7, R9** | `1 kΩ %1` | `0805` | 2 | **`C17513`** | `PA1` / `PA2` alt kol (`AGND` yıldız toprak!) |
| **R13, R14, R15** | `330 Ω %1` | `0805` | 3 | **`C17630`** | `PB12/13/14` ön panel LED dirençleri |
| **R1** | `2.2 kΩ %1` | `0805` | 1 | **`C17520`** | `PB0` → `LTC3780 UVLO/EN` |
| **R3** | `56 kΩ %1` | `0805` | 1 | **`C17752`** | `PB5` RC → `VOSENSE` enjeksiyon |
| **R4** | `51 kΩ %1` | `0805` | 1 | **`C17737`** | `PB8` Alt Kademe → `VOSENSE` |
| **R5** | `100 Ω %1` | `0805` | 1 | **`C17408`** | `INA240 OUT` → `PA3` RC izolasyon direnci |
| **R11** | `33 kΩ %1` | `0805` | 1 | **`C17631`** | Opsiyonel `IGN_IN` (`12V → 3.3V`) üst direnç |
| **R17** | `220 Ω %1` | `0805` | 1 | **`C17557`** | `PB15` → `Q3` gate direnci |
| **C1, C2, C6, C7, C8, C11, C12, C13, C14, C15** | `100 nF 50V X7R` | `0805` | 10 | **`C49678`** | Tüm `VCAP`, decoupling ve ADC filtre kondansatörleri |
| **C4** | `1 µF 25V X7R` | `0805` | 1 | **`C28323`** | `PB5` PWM RC filtre kondansatörü |
| **C16** | `10 µF 16V X7R` | `0805` | 1 | **`C15850`** | `JDY-23` `3.3V` tepe akım tamponu |

> **Maliyet İpucu:** Pasiflerin (`0805` direnç/kondansatör, `1N4148WS`, `2N7002`, `SS34`) neredeyse tamamı **JLCPCB Basic** sınıftadır (ek besleyici ücreti yok). Yalnızca 4 ana güç/hassas çip (`LM74700-Q1`, `INA240A3`, `60V TO-252`, `10mΩ 2512`) Extended sınıftadır.

---

## 2. Evde Elle Lehimlenecek Modüller ve Delikli (THT) Parçalar

| Ref | Parça | Kaynak / Ölçü | Not |
| :--- | :--- | :--- | :--- |
| **M1** | `LTC3780` Buck-Boost | `77×45 mm`, `4× M3` (`70×39 mm`) | `4 mm` M3 ayak + termal ped |
| **M2** | `TI TPS5430` 5V Modül | `40×20 mm` | **Gelince iki 6'lı sıra arası mesafeyi kumpasla ölçüp PCB'de teyit et!** |
| **M3** | `STM32F411CEU6` Black Pill V3.1 | `52.8×20.8 mm` (`2×20p`) | **Araç içi seri üretimde kullanılmayan 22 pini çekip sadece 18 aktif pini doğrudan lehimle** (siyah plastik gövde `W25Q64` için `2.54 mm` yükseltici olur) |
| **U4** | `JDY-23` Çıplak SMD BLE | `19.6×14.94 mm` (`3.3 V`) | Anten sağ ABS duvara bakar (`JDY23_ANT_KEEPOUT` altında sıfır bakır) |
| **F1** | `SK-PTF/50` 8A Sigorta Yuvası | Electrokit `41037944` (`10.0 mm` adım) | `8A` hızlı cam sigorta (`5×20 mm`) |
| **D1** | `1.5KE18A` TVS Diyot | Electrokit `41024019` (`15.24 mm`) | Giriş `18 V` aşırı voltaj / darbe kilidi |
| **D2** | `P600S` 6A Crowbar Diyot | Electrokit `40310600` (`17.78 mm`) | Çıkış ters akü koruması (`400 A` darbe → `8A` sigortayı anında atar) |
| **C3, C9, C10** | `47 µF 35V 105°C` | Electrokit `40522014` (`2.5 mm`) | Giriş / çıkış / 5V buck tampon |
| **J1, J2, J3** | `12V_IN`, `SW_KCD1`, `BAT_OUT` | `Ø2.4 mm` ağır kablo pedi | Doğrudan `1.5–2.5 mm²` kablo veya opsiyonel `XT60E-F` |
| **J4, J5, J6** | `JST-XH` (`2p`, `2p`, `4p`) | `2.50 mm` adım | Gömülü NTC köşe probu, opsiyonel `IGN_IN`, 3× 5mm LED panel |
| **BZ1** | `12 mm` Aktif 5V Buzzer | `7.62 mm` adım *(opsiyonel)* | İster tak, ister boş bırak |

---

## 3. KiCad 10.0'da Adım-Adım Yol Haritası

1. **Projeyi Aç:** KiCad 10.0 → `Dosya → Proje Aç` → `hardware/kicad/otosun_sc24.kicad_pro`.
2. **Şemayı İncele:** `otosun_sc24.kicad_sch` dosyasını aç (`8` temiz blok, **0 ERC hatası**).
3. **PCB'yi Aç & Bakır Doldur:** `otosun_sc24.kicad_pcb` dosyasını açıp klavyeden **`B`** tuşuna bas → `B.Cu` GND düzlemi otomatik dolar ve `JDY-23` anten altını tertemiz boş bırakır!
4. **Yolları Çiz (`X` tuşu) — 4 Altın Kural:**
   - **Yüksek akım (`+12V_RAW`, `+12V_SW`, `+12V_PROT`, `LTC_OUT_P`, `ISHUNT_OUT`, `V_OUT_PRE_FUSE`, `V_BAT_OUT`):** `2.5–3.5 mm` kalınlıkta (veya bakır bölge / polygon ile) çiz.
   - **Kelvin Şönt (`U2` Pin 8 & Pin 1):** `INA240A3` `IN+` ve `IN-` hatlarını (`0.25 mm`) doğrudan `R_SH1` / `R_SH2` dirençlerinin **iç kenarından** çift olarak paralel çek (yüksek akım yolunun üzerinden alma!).
   - **`PA2` Kelvin (`R8`):** `V_BAT_OUT` hattını doğrudan **`J3` (`+BAT`)** çıkış pedinden çek (sigorta direnci ölçüme hiç girmesin).
   - **Yıldız Toprak (`AGND`):** Tüm `AGND` hatlarını (`R7`, `R9`, `C12`, `C13`, `C14`, `C4`, `C6`, `C7`, `U2`, `J4`) yalnızca **`NT1` (`STAR_GND`)** üzerinden STM32 `GND` pinine bağla; güç `GND`'si ile başka hiçbir noktada birleştirme!
5. **`TPS5430` Gelince Son Kontrol:** `M2` modülünün iki 6'lı pin sırası arasındaki gerçek mesafeyi kumpasla ölçüp gerekirse `M2` ayak izinde güncelle (şu an `35.56 mm` ön yerleşimli).
6. **Üretim (JLCPCB):** `2 Katman`, **`2 oz (70 µm)` bakır**, `1.6 mm FR4`, `Kurşunsuz HASL` veya `ENIG`, `Üst Yüzey SMT (PCBA)` ile Gerber + BOM + CPL dosyalarını dışa aktar!
