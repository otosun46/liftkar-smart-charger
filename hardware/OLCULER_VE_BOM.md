# Liftkar Akıllı Şarj — Mekanik Ölçüler & Final PCB BOM

## 1. Doğrulanmış Modül Ölçüleri (Kumpas)

### LTC3780 Buck-Boost Modülü
- **Dış boyut:** `77.0 × 45.0 mm`
- **M3 Montaj delikleri (merkez-merkez):** `70.0 × 39.0 mm` *(X kenardan `3.5 mm`, Y kenardan `3.0 mm`)*
- **Yükseklik:** `12.0 mm` (üst) + max `2.0 mm` alt lehim ucu → **`4.0 mm` M3 yükseltme ayağı** + araya **`4.0–4.5 mm` esnek silikon termal ped**
- **Termal tasarım:** LTC3780 MOSFET bölgelerinin altına anakartta çift yüz `2 oz` GND bakır düzlem + yoğun `Thermal Via` ızgarası (üstte soldermask kapalı!)

### STM32F411CEU6 Black Pill (WeAct Studio)
- **Pin dizilimi:** `2 × 20-pin`, `2.54 mm` adım, iki sıra arası `15.24 mm` (`600 mil`)
- **Dış boyut:** `52.8 × 20.8 mm`
- **Dahili SPI1 Flash:** Kart arkasında lehimli (`PA4=CS, PA5=SCK, PA6=MISO, PA7=MOSI`)

### TI TPS5430 Sabit 5V Buck Modülü
- **Dış boyut:** `40.0 × 20.0 mm`
- **Pin aralığı:** İki uçta `6 × 2.54 mm` delik/pad *(gelince iki sıra arası mesafe kumpasla teyit edilecek, ~37.5 mm)*

### Kradex ZP150.100.45UJH Kutu (`Electrokit 41037745` — Resmi PDF Doğrulandı!)
- **Dış boyut:** `150.05 × 100.05 × 45.0 mm` *(flanşlarla `181.55 mm`)*
- **İç duvar net ölçüleri:** `142.6 × 92.6 mm`, iç net yükseklik **`37.9 mm`**
- **İç vida direkleri (`10× Ø6.2 mm` gövde, `Ø3.2 mm` delik):** Yükseklik **`6.0 mm`** (taban kalınlığı `3.0 mm`)
- **PCB üstü net boşluk (`1.6 mm` PCB ile):** `37.9 - 6.0 - 1.6 = 30.3 mm`!
  - `LTC3780` (`4 mm` ayak + `12 mm` = `16.0 mm`) → üstte **`14.3 mm`** ferah hava boşluğu!
  - `PTF/50` sigorta kapak merkezi: dış tabandan `3.0 + 6.0 + 1.6 + 5.2 = 15.8 mm` *(30 mm yan duvarın tam ortasında!)*
- **KiCad `Edge.Cuts` Anakart Çerçevesi (yatay: X = uzun, Y = kısa, kumpasla kutu içinde teyit edildi!):**
  - Dış dikdörtgen: **`140.0 × 90.0 mm`**
  - 4 köşe kesimi (kapak vida kuleleri için): her köşede **`11.0 mm (X) × 19.0 mm (Y)`** çentik
  - Uzun kenar çıkıntısı: **`118.0 mm`** (`122.0 mm` kutu net boşluğuna her yandan `2.0 mm` payla tam oturur ✅)
  - Kısa kenar çıkıntısı: **`52.0 mm`** (`54.0 mm` kutu net boşluğuna her yandan `1.0 mm` payla tam oturur ✅; `H7–H10` vida direkleri `Y=25.5 / 64.5` çevresinde `3.4 mm` sağlam kart payı kalır!)
- **10 Adet M3 Montaj Deliği (`Ø3.4 mm`, PCB merkezine göre simetrik):**
  - 4 ana köşe-yan delik: **`X = ±53.5 mm` (`107.0 mm`), `Y = ±39.0 mm` (`78.0 mm`)**
  - 2 orta-yan delik: **`X = 0.0 mm`, `Y = ±39.0 mm` (`78.0 mm`)**
  - 4 uç delik: **`X = ±64.0 mm` (`128.0 mm`), `Y = ±19.5 mm` (`39.0 mm`)**

### PCB Sigorta Yuvası (`SK - PTF/50`, `Electrokit 41037944`)
- **Pin aralığı:** `10.0 mm` (2 delik, `Ø1.3 +0.1 mm` → PCB'de `Ø1.4 mm` matkap)
- **Gövde boyutu:** `33.1 mm` toplam boy (`5 mm` kapak çıkıntısı + `16.5 mm` + `10.0 mm`), genişlik `13.0 mm`, yükseklik `11.7 mm`
- **Panel erişimi:** `Ø10.0 mm` vidalı kapak (merkez yüksekliği PCB'den `5.2 mm` yukarıda), `0.8 – 4.5 mm` kalınlıkta kutu duvarına tam oturur!

---

## 2. Alınan Parçalar (BOM)
- `2×` Kradex `ZP150.100.45UJH` (`41037745`)
- `2×` Säkringshållare `5×20mm 10A` PCB liggande (`41037944`) + dıştan erişimli panel sigorta yuvası
- `5×` TVS `1.5KE18A` DO-201 18V 1.5kW tek yönlü (`41024019`)
- `5×` Crowbar diyot `P600S` 1200V 6A (`40310600`)
- `4×` Elektrolitik `47µF 35V 105°C` ø6.3×11mm (`40522014`)
- `10×` MLCC `100nF 50V X7R 5mm` (`41015538`)
- `1×` 600'lük `%1` direnç seti `10R – 1M` (`41016590`)
- `2×` Hylslist `2.54mm 1×20p` (`41013488`)
- `10×` LED-hållare konvex 5mm (`41000665`)
- `1×` TI `TPS5430` 5V sabit buck (`40×20mm`)

---

## 3. Final KiCad Anakartta Fabrika SMD Dizgi Adayları (JLCPCB/PCBWay)
- **Kart Üstü 3 Ana Modül:** `STM32F411 Black Pill` (`2×20p` soketli), `LTC3780` (`4 mm` M3 ayaklı + termal ped), **`JDY-23` çıplak yarım-delikli SMD (`20×15 mm`, doğrudan `3.3V`, anten altı `6.5 mm` bakır keepout!)** *(+ `TI TPS5430` 5V modülü veya native SMT)*
- **Fabrika SMD Dizgi (PCBA):**
  - `2×` `LM74700-Q1` (`SOT-23-6`) + `2×` `60V <10mΩ` N-MOSFET (`TO-252`) — Native Otomotiv İdeal Diyotlar (`3.2V–65V`)
  - `1×` `INA240A3` (`SOIC-8`) + `2×` `10 mΩ 2512 %1` paralel (`5 mΩ` gerçek Kelvin yol)
  - `0805` `%1` dirençler + `0805 X7R` kondansatörler + `1N4148` SMD (`PB8` kademe diyodu) + `2N7002` (Buzzer sürücü)
- **Evde Elle Lehimlenecek Delikli (THT) Parçalar:** `1.5KE18A`, `P600S`, `SK-PTF/50` sigorta yuvası, `47µF 35V` elektrolitikler, `2×20p` soketler, `SW_IN/OUT` & `12V/XT60` kablo pedleri, NTC/LED/Buton soketleri

---

## 4. V3 Masada Doğrulanmış PCB Tasarım Kuralları (Kesin Uygulanacak)
1. **Analog Yıldız Toprak (`AGND` — 10× Sıçrama Engeli):** `PA1 (V_IN)`, `PA2 (V_BAT)` ve `PB1 (NTC)` gerilim bölücülerinin `GND` bacakları kesinlikle güç eksi (`-OUT` / `-IN`) barasına değil, ayrı ve akımsız bir sinyal yoluyla **doğrudan STM32 `GND` pinine** bağlanacak. *(Masada `159 mΩ → 43 mΩ` fark doğrulandı!)*
2. **4 Telli Kelvin `PA2` Ölçüm Noktası:** `PA2 (V_BAT)` bölücüsünün üst `10 kΩ` ucu sigorta yuvasından **sonra** doğrudan **`XT60 +`** çıkış padinden alınacak (sigorta/yuva direnci ölçümden tamamen çıkar).
3. **Çıkış Sigortası:** `8A` hızlı cam sigorta (`5×20mm`) — düşük iç direnç, `P600S` (`400A` darbe) ile milisaniyede atar.
4. **Ana Güç Anahtarı (`KCD1`, `12V 20A`, `~19×13 mm`):** Giriş `+-` kablo padleri kablo kenarında yan yana olur; `+12V_RAW` kalın `2 oz` bakır yol PCB'nin karşı (LED/Anahtar) kenarına uzanır ve anahtarın hemen dibinde `SW_IN` / `SW_OUT` (`Ø 1.8 mm` lehim deliği veya `5.08 mm` klemens) olarak iki bağlantı noktası bırakılır (kutu içi kablo karmaşası sıfır!).
5. **NTC Prob Konumu:** Paslanmaz `10 kΩ` NTC probu kutu dışına (kablo çentiğinden dışarı) çıkarılır → gerçek ortam/akü sıcaklığı; kutu içi sıcaklık koruması STM32 dahili sensörüyle yapılır.
6. **STM32 Harici SPI1 Flash:** WeAct Black Pill v3.1 kart arkasında **`Winbond W25Q64JVSIQ` (`8 MB`, `EF4017`)** lehimli; `PA4..PA7` bu çipe ayrılmıştır, PWM `PB5 (TIM3_CH2)` üzerinden sürülür.
