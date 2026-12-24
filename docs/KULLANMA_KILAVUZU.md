# OTOSUN SmartCharge SC-24 (V3.1) — Kullanma ve Teknik Kılavuz

**12V Araç Beslemeli Akıllı 12V/24V Şarj Cihazı, Batarya Sağlık Analizörü ve Taşınabilir Laboratuvar Güç Kaynağı**

---

## 1. Genel Bakış ve Güvenlik
**OTOSUN SmartCharge SC-24**, özellikle 24V merdiven çıkıcılar (*SANO Liftkar PT* vb.) ve 12V/24V AGM, Jel ve Lityum bataryalar için tasarlanmış; akıllı araç alternatörlerine uyumlu, dahili iç direnç (`R_iç`) analizörlü ve yüksek verimli (`%94.5`) bir şarj cihazıdır.

### Temel Güvenlik Kuralları
* **Giriş Voltajı:** Yalnızca **12V araç sistemleri** (`10.8 V – 16.5 V`) içindir. 24V araç çakmaklığına bağlamayınız (`16.5 V` yazılım kilidi + `18 V` TVS koruması devreye girer).
* **Çıkış Ters Kutup Koruması:** Çıkışta `P600S` (400A darbe) + **`8A` hızlı `5×20 mm` cam sigorta** bulunur. Ters akü bağlanırsa cihazı korumak için cam sigorta atar; yalnızca dışarıdan erişimli `8A` hızlı cam sigorta ile değiştiriniz.
* **Havalandırma:** Şarj sırasında normalde gaz çıkmaz; ancak arızalı/şişmiş bir aküden ses veya sülfür kokusu gelirse derhal cihazı kapatıp aküyü havalandırılmış alana alınız.
* **Lityum Soğuk Koruması:** Lityum (`P4 / P5`) profillerinde dış NTC sensörü **`+2.0 °C`** altını ölçerse aküyü korumak için şarj otomatik kilitlenir (`COLD_LI`).

---

## 2. Ön Panel LED ve Buzzer Göstergeleri

Cihazın günlük taksi kullanımında telefon uygulamasına **ihtiyacı yoktur** — ön yüzdeki 3 LED tüm durumu tek bakışta bildirir:

| LED Durumu | Anlamı | Ne Yapmalısınız? |
| :--- | :--- | :--- |
| 🟢 **Yeşil — Tek Kısa Nabız** *(2 sn'de 1)* | **Hazır / Motor Bekleniyor** (`IDLE` / `WAIT_CAR`) | Cihaz enerjili, çıkış kapalı (`0 V`). |
| 🟢 **Yeşil — Çift Kısa Nabız** *(2 sn'de 2)* | **Akü Fişi Bekleniyor** (`WAIT_BAT`) | Araç çalışıyor, fiş ucu **`0 V` güvenli**. Liftkar fişini takınca 2 sn içinde otomatik başlar. |
| 🟡 **Sarı — Hızlı Yanıp Sönme** | **Algılama / Sağlık Testi (`R_iç`)** | 2.4 saniyelik iç direnç ölçümü yapılıyor. |
| 🟡 **Sarı — Yavaş Yanıp Sönme** *(1 Hz)* | **Hızlı Şarj (`BULK` — `< %80`)** | Akü sabit akımla dolduruluyor. |
| 🟡 **Sarı — Sabit Yanıyor** | **Son Dolum (`ABS` — `%80 – %99`)** | Voltaj sabit (`28.8 V` / `14.4 V`), akım yavaşça düşüyor. |
| 🟢 **Yeşil — Sabit Yanıyor** | **TAM DOLU / Bakım (`FLOAT` — `%100`)** | Akü tam dolu (`27.4 V` / `13.6 V`), kullanıma hazır! |
| 🟢 **Yeşil — Uzun Yanıp Kısa Sönme** | **TAM DOLU / Kesildi (`DONE` — Lityum)** | Lityum şarjı bitti ve çıkış tamamen kesildi (`0 V`). |
| 🟡+🟢 **Sarı + Yeşil Sabit** | **Lab Güç Kaynağı Aktif (`PSU`)** | Masa modunda ayarlı DC çıkış aktif (`1–29 V`). |
| 🔴+🟡 **Kırmızı / Sarı Sıralı** | **Akü Uyandırma (`WAKEUP`)** | Derin boş akü `0.20 A` ile canlandırılıyor. |
| 🔴 **Kırmızı — Hızlı Yanıp Sönme** | **ARIZA / Koruma Kilidi (`FAULT`)** | Çıkış güvenli kesildi. Telefondan hatayı okuyup `Sıfırla` deyin veya anahtarı açıp kapatın. |

### Buzzer Sesleri *(Uygulamadan 🔇 sessize alınabilir)*
* **1 Kısa Bip:** Cihaz açıldı / Şarj başladı.
* **2 Neşeli Bip:** Şarj tamamlandı (`FLOAT` / `DONE`) veya Sağlık Testi bitti.
* **3 Uzun Bip:** Emniyet koruması devreye girdi (`FAULT`).

---

## 3. Çalışma Modları

### A) `Transit (Akıllı)` Modu — *2025 Ford Transit & Modern Akıllı Alternatörlü Taksiler*
* **Tak-Unut Günlük Rutin:** Anahtar sürekli açık kalır.
  1. Motor çalıştığında (`> 13.2 V` 3 sn veya canlı priz `≥ 12.3 V` 15 sn) otomatik uyanır.
  2. Otobanda akıllı alternatör `12.4–12.6 V`'a düşse bile şarjı kesmez.
  3. Merdiven çıkıcıyı kullanmak için **fişi çektiğinizde** akım `< 15 mA` düşüşünü algılayıp voltajla teyit eder ve fiş ucunu **`0 V` güvenli (`WAIT_BAT`)** yapar.
  4. Merdiven bitip **fişi geri taktığınızda** kıvılcımsız şekilde 2 sn içinde otomatik **`Sağlık Testi → Şarj`** başlatır.
  5. Hiç kullanılmayan günlerde akü zaten **`≥ 26.60 V`** (`> %95` dolu) ise gereksiz `28.8 V` kaynatma yapmaz, doğrudan yumuşak **`FLOAT (27.4 V)`**'a geçerek AGM ömrünü korur.
  6. Araç aküsü `< 11.9 V` (15 sn) veya `< 12.2 V` (10 dk) düşerse araç aküsünü korumak için beklemeye geçer.

### B) `Klasik Araç (CAR)` Modu
* Standart alternatörlü araçlar için: `> 13.2 V` (15 sn) başlatır, `< 12.5 V` (20 sn) beklemeye alır.

### C) `Ev / Masa (BENCH)` Modu
* Masa güç kaynağı (`10.8 V – 16.5 V`) ile manuel kontrol modudur.
* **Lab Güç Kaynağı (`PSU`)**, **Akü Uyandırma (`WAKEUP`)** ve **Kablo Sıfırlama (`CALCABLE`)** güvenlik gereği yalnızca bu modda açılır.

---

## 4. Akü Profilleri (Flash'ta Saklanır)

| Kod | Profil Adı | Nominal | Şarj (`V_abs`) | Bakım (`V_float`) | Önerilen Akım |
| :--- | :--- | :---: | :---: | :---: | :---: |
| **P0** | **Liftkar PT 24V** *(Varsayılan)* | 24V AGM (`5.2–5.8 Ah`) | `28.80 V` | `27.40 V` | `1.50 A` *(Araçta tavan kilitli)* |
| **P1** | **Yuasa 12V 35Ah** *(Toyota Hibrit vb.)* | 12V AGM (`35 Ah`) | `14.40 V` | `13.60 V` | `2.50 A` |
| **P2** | **12V Küçük AGM** *(Tek Liftkar / UPS)* | 12V AGM (`5–12 Ah`) | `14.40 V` | `13.60 V` | `1.20 A` |
| **P3** | **24V Büyük AGM** *(Akülü Sandalye)* | 24V AGM (`12–20 Ah`) | `28.80 V` | `27.40 V` | `2.50 A` |
| **P4** | **Özel 1 (CUSTOM1)** | Düzenlenebilir | *Vars: `14.40 V` LiFePO4* | `0.00 V` *(Kesmeli)* | `2.00 A` |
| **P5** | **Özel 2 (CUSTOM2)** | Düzenlenebilir | *Vars: `29.10 V` Li-Ion* | `0.00 V` *(Kesmeli)* | `1.50 A` |

* **Sıcaklık Kompanzasyonu:** Kurşun-Asit (`P0–P3`) profillerinde dış NTC probu sıcaklığa göre `-3 mV/°C/hücre` otomatik ayar yapar (soğuk İsveç kışında tam dolum, sıcakta aşırı şarj önleme).

---

## 5. Telefon Uygulaması (Android & iPhone)

* **Uygulama Adresi:** `https://otosun46.github.io/liftkar-smart-charger/app/`
* **Android / Windows PC:** **Google Chrome** veya **Edge** ile açıp **`BLE Bağlan`**'a basın (`JDY-23` seçin). Menüden *"Ana Ekrana Ekle"* derseniz internetsiz tam ekran uygulama gibi çalışır.
* **iPhone / iPad (iOS):** Apple Safari Web Bluetooth desteklemez. App Store'dan ücretsiz **`Bluefy – Web BLE Browser`** uygulamasını indirip yukarıdaki adresi **Bluefy** içinde açmanız yeterlidir — tüm özellikler birebir çalışır.

---

## 6. Akü Sağlığı (`R_iç` / `SoH`) ve Filo Test Prosedürü

Cihaz, 2.4 saniyelik 2 kademeli DC akım darbesiyle kablo direncini düşerek **saf akü iç direncini (`mΩ`)** ölçer ve son **2.048 testi** dahili `8 MB` SPI Flash'a kaydeder.

### Doğru Ölçüm İçin 4 Altın Kural
1. **Kablo Sıfırlama (`CALCABLE`):** Çıkış kablosunu değiştirdiğinizde (örneğin `PureLink Faston` ↔ `Liftkar 5.5×2.1 mm`), `Ev / Masa` modunda uçları sıkıca birbirine değdirip **`Lab PSU & Uyandır → Otomatik Sıfırla`**'ya basın. Ölçülen kablo direnci (`mΩ`) Flash'a kaydedilir.
2. **%85 Altında Ölçün:** `%100` dolu (`> 12.75 V` / `> 25.50 V`) bir AGM akü şarj darbesinde gazlanma duvarına vuracağı için doğru `R_iç` vermez (cihaz bu durumda otomatik **`Akü Dolu — FULL_SKIP`** uyarısı verir). En doğru sonuç için merdiven çıkıcı bir iş yaptıktan sonra veya `21W` ampulle 5 dakika yüzey şarjı alındıktan sonra ölçün.
3. **İlk Ölçümü Esas Alın:** Aynı aküde arka arkaya test yapmak plakalarda yüzey polarizasyonu biriktirir. Tekrar ölçmeden önce 2–3 dakika dinlendirin.
4. **24V Çift Akü Dengeleme (Top-Balancing):** Liftkar'a iki yeni 12V akü takmadan önce mutlaka ikisini tek tek **`12V Küçük AGM`** ile `FLOAT` (yeşil LED) olana kadar eşitleyin; aksi halde biri `15 V` üstüne çıkıp gaz atarken diğeri eksik kalır!

### Sağlık (`SoH`) Yorumlama Tablosu
* **`%80 – %100` (MÜKEMMEL — Yeşil):** Sağlıklı batarya, kullanıma devam.
* **`%60 – %79` (İYİ — Mavi):** Normal çalışma ömrü içinde.
* **`%40 – %59` (ORTA / YAŞLANIYOR — Sarı):** İç direnç artmaya başlamış; takip edilmeli.
* **`< %40` (ZAYIF / DEĞİŞTİR — Kırmızı):** Yüksek iç direnç — soğuk havada merdivende alarm verir, değişim zamanı gelmiştir.
* **Filo Raporu:** **`Filo & Özel`** sekmesinde araç plakasını/numarasını yazıp **`Kaydet`** dedikten sonra **`WhatsApp / Metin Raporu Kopyala`** ile tüm filonun özetini tek tıkla paylaşabilirsiniz.

---

## 7. Lab Güç Kaynağı (`PSU`) ve Akü Uyandırma (`WAKEUP`)

* **Lab Güç Kaynağı (`1.00 V – 29.00 V` / `0.10 A – 2.50 A`):**
  * Yalnızca `Ev / Masa` modunda çalışır, cihaz her açıldığında güvenlik için kapalı başlar.
  * `9.5 V` altında otomatik **`ALT KADEME`**, `14.5 V` üstünde sıfır sıçramayla **`ÜST KADEME`** geçişi yapar (`±0.01 V` hassasiyet).
* **Akü Uyandırma (`0.20 A`):**
  * `10 V` (`20 V`) altına düşmüş derin boş kurşun-asit aküleri `0.20 A` ile nazikçe canlandırıp normal voltaja çıkınca otomatik şarja devreder (maks. 30 dk).
  * `Li BMS (15sn)` uyuyan 0V Lityum BMS korumasını 15 saniyelik nazik darbeyle uyandırır.

---

## 8. Hata Kodları ve Çözümleri

| Kod | Açıklama | Yapılacak İşlem |
| :--- | :--- | :--- |
| **`VIN_LOW`** | Giriş voltajı `< 10.8 V` düştü | Giriş beslemesini / araç aküsünü kontrol edin. |
| **`VIN_HIGH`** | Giriş voltajı `> 16.5 V` çıktı | 24V kaynağa bağlamayın; 12V kaynağı kontrol edin. |
| **`NO_BAT`** | Çıkışta geçerli akü algılanmadı | Kablo, `8A` cam sigorta ve akü voltajını kontrol edin (derin boşsa `WAKEUP` kullanın). |
| **`OVERCUR`** | Aşırı çıkış akımı (`> 2.85 A`) | Kısa devre / yanlış profil kontrolü yapıp `Sıfırla` deyin. |
| **`REVCUR`** | Ters akım algılandı | Çıkış bağlantısını kontrol edin, `0A Sıfırla` yapın. |
| **`BAT_OV`** | Akü voltajı emniyet tavanını aştı | Seçili profilin (12V/24V) doğru olduğunu kontrol edin. |
| **`OVERTMP`** | Aşırı sıcaklık (`MCU > 75°C` veya `NTC > 55°C`) | Cihazın soğumasını bekleyin. |
| **`COLD_LI`** | Lityum soğuk kilidi (`NTC < +2.0 °C`) | Lityum aküyü oda sıcaklığına getirip tekrar başlatın. |
| **`RUNAWAY`** | `ABS`'de akım artışı (hücre arızası / termal kaçak) | Aküyü el ile ısı kontrolü yapın; arızalı aküyü şarj etmeyin! |
| **`REG_ERR`** | 500 ms akım/voltaj regülasyon sapması | Kablo/soket bağlantısını kontrol edip `Sıfırla` deyin. |
