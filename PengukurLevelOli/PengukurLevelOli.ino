// PengukurLevelOli — Pengukur level oli mesin dengan sensor kapasitif
// ESP32 + LCD I2C + buzzer + LED merah + tombol mute
// ---------------------------------------------------------------------------
// Oli mesin yang menipis diam-diam itu berbahaya: mesin kehabisan pelumas
// baru ketahuan setelah bunyi kasar — dan saat itu kerusakannya sudah
// terjadi. Alat ini membaca level oli dari luar tangki, tanpa membuka
// tutup dan tanpa mencelupkan apa pun ke dalam oli.
//
// Cara kerja: dua pelat tembaga yang ditempel di dinding luar tangki
// membentuk sebuah kapasitor. Oli punya konstanta dielektrik sekitar 2,2
// (udara 1,0), jadi makin tinggi permukaan oli, makin besar kapasitansi
// probe. ESP32 mengukur kapasitansi itu lewat pin sentuh (touchRead):
// nilai bacaannya TURUN saat kapasitansi naik. Nilai mentah dirata-rata
// dari 20 sampel, lalu dipetakan jadi persen antara dua titik kalibrasi:
// KALIB_KOSONG (probe di udara) = 0 persen, KALIB_PENUH (probe terendam
// penuh) = 100 persen.
//
// Status level (dengan histeresis 5 persen supaya tidak berkedip):
//   50 persen ke atas  -> AMAN     (LED mati, buzzer diam)
//   30 - 49 persen     -> WASPADA  (LED merah menyala)
//   di bawah 30 persen -> RENDAH   (LED menyala + buzzer berbunyi)
// Tombol mute mematikan bunyi buzzer sementara (LED tetap menyala).
// Mute otomatis batal begitu level kembali AMAN.
//
// Wiring (lihat schematic.png):
//   Probe kapasitif (2 pelat tembaga di dinding tangki)
//     Pelat ukur -> GPIO4  (T0, pin sentuh ESP32)
//     Pelat lawan -> GND
//   LCD 16x2 I2C (alamat 0x27; sebagian modul 0x3F):
//     SDA -> GPIO21, SCL -> GPIO22, VCC -> 5V, GND -> GND
//   Buzzer aktif 3-5V: (+) -> GPIO25, (-) -> GND
//   LED merah + resistor 220 ohm: anoda -> GPIO26, katoda -> GND
//   Tombol mute: satu kaki -> GPIO15, kaki lain -> GND
//     (INPUT_PULLUP internal, tekan = LOW)
//   ESP32 dicatu USB 5V.
//
// Kalibrasi (WAJIB sekali, karena nilainya tergantung ukuran dan jarak
// pelat probe): buka Serial Monitor (115200 baud), catat nilai "Mentah"
// saat tangki KOSONG (probe di udara) dan saat tangki PENUH (probe
// terendam penuh oli), lalu isi KALIB_KOSONG dan KALIB_PENUH di bawah
// dengan kedua angka itu dan upload ulang. Nilai default di bawah ini
// adalah contoh dari satu probe pelat tembaga 10 x 2 cm berjarak 5 mm.
//
// Library yang dipakai:
//   LiquidCrystal_I2C 1.1.2 — lihat folder libraries/
// ---------------------------------------------------------------------------

#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ------------------------- Konfigurasi -------------------------------------
// Pin sentuh ESP32 untuk probe kapasitif (GPIO4 = T0).
constexpr uint8_t PIN_PROBE = 4;

// Pin I2C (pin default Wire ESP32, dipakai LCD).
constexpr uint8_t PIN_I2C_SDA = 21;
constexpr uint8_t PIN_I2C_SCL = 22;

// Buzzer aktif (HIGH = bunyi), LED merah, tombol mute.
constexpr uint8_t PIN_BUZZER = 25;
constexpr uint8_t PIN_LED_MERAH = 26;
constexpr uint8_t PIN_TOMBOL_MUTE = 15;

// Kalibrasi dua titik (lihat penjelasan di atas).
// Nilai mentah touchRead saat probe di udara (tangki kosong).
constexpr uint16_t KALIB_KOSONG = 72;
// Nilai mentah touchRead saat probe terendam penuh oli.
constexpr uint16_t KALIB_PENUH = 28;

// Jumlah sampel touchRead yang dirata-rata tiap pembacaan.
constexpr uint8_t JUMLAH_SAMPEL = 20;
// Jeda antar sampel, dalam milidetik.
constexpr uint8_t JEDA_SAMPEL_MS = 10;
// Jeda antar pembaruan layar, dalam milidetik.
constexpr uint32_t INTERVAL_TAMPIL_MS = 500;
// Jeda antar cetak Serial, dalam milidetik.
constexpr uint32_t INTERVAL_SERIAL_MS = 1000;

// Ambang status level, dalam persen.
constexpr uint8_t AMBANG_WASPADA = 50;  // di bawah ini: WASPADA
constexpr uint8_t AMBANG_RENDAH = 30;   // di bawah ini: RENDAH
// Histeresis: status baru naik bila persen melewati ambang + nilai ini.
constexpr uint8_t HISTERESIS = 5;

// Pola bunyi buzzer saat RENDAH: 3 bunyi per siklus 2 detik.
constexpr uint16_t DURASI_BUNYI_MS = 200;
constexpr uint16_t DURASI_JEDA_BUNYI_MS = 200;
constexpr uint32_t PERIODE_ALARM_MS = 2000;

// Alamat I2C LCD (sebagian modul memakai 0x3F).
constexpr uint8_t ALAMAT_LCD = 0x27;
constexpr uint8_t LCD_KOLOM = 16;
constexpr uint8_t LCD_BARIS = 2;

// ------------------------- Status level ------------------------------------
enum StatusLevel : uint8_t {
  STATUS_AMAN,
  STATUS_WASPADA,
  STATUS_RENDAH
};

// ------------------------- Variabel global ---------------------------------
LiquidCrystal_I2C lcd(ALAMAT_LCD, LCD_KOLOM, LCD_BARIS);

StatusLevel statusSekarang = STATUS_AMAN;
uint8_t persenLevel = 0;
bool buzzerDimatikan = false;  // mute sementara lewat tombol

uint32_t waktuTampilTerakhir = 0;
uint32_t waktuSerialTerakhir = 0;
uint32_t waktuAlarmTerakhir = 0;
uint8_t hitungBunyi = 0;  // bunyi ke-berapa dalam satu siklus alarm
uint32_t waktuBunyiTerakhir = 0;
bool buzzerSedangBunyi = false;

// ------------------------- Pembacaan probe ---------------------------------
// Baca pin sentuh beberapa kali dan kembalikan rata-ratanya. Nilai
// mentah makin KECIL saat kapasitansi probe makin besar (oli makin tinggi).
uint16_t bacaProbeMentah() {
  uint32_t jumlah = 0;
  for (uint8_t i = 0; i < JUMLAH_SAMPEL; i++) {
    jumlah += touchRead(PIN_PROBE);
    delay(JEDA_SAMPEL_MS);
  }
  return static_cast<uint16_t>(jumlah / JUMLAH_SAMPEL);
}

// Petakan nilai mentah ke persen 0-100. Karena nilai mentah turun saat
// oli naik, rentang dibalik: KALIB_KOSONG -> 0 persen, KALIB_PENUH -> 100.
uint8_t mentahKePersen(uint16_t mentah) {
  if (mentah >= KALIB_KOSONG) {
    return 0;
  }
  if (mentah <= KALIB_PENUH) {
    return 100;
  }
  const uint16_t rentang = KALIB_KOSONG - KALIB_PENUH;
  const uint16_t jarak = KALIB_KOSONG - mentah;
  return static_cast<uint8_t>((static_cast<uint32_t>(jarak) * 100) / rentang);
}

// ------------------------- Status + histeresis -----------------------------
// Tentukan status dari persen, dengan histeresis: status TURUN segera
// saat melewati ambang, tapi NAIK hanya bila persen sudah melewati
// ambang + HISTERESIS — supaya tampilan tidak berkedip di dekat ambang.
StatusLevel tentukanStatus(uint8_t persen, StatusLevel statusLama) {
  if (persen < AMBANG_RENDAH) {
    return STATUS_RENDAH;
  }
  if (persen < AMBANG_WASPADA) {
    if (statusLama == STATUS_RENDAH &&
        persen < AMBANG_RENDAH + HISTERESIS) {
      return STATUS_RENDAH;
    }
    return STATUS_WASPADA;
  }
  if (statusLama != STATUS_AMAN &&
      persen < AMBANG_WASPADA + HISTERESIS) {
    return statusLama;
  }
  return STATUS_AMAN;
}

const char *namaStatus(StatusLevel status) {
  switch (status) {
    case STATUS_AMAN: return "AMAN";
    case STATUS_WASPADA: return "WASPADA";
    case STATUS_RENDAH: return "RENDAH!";
    default: return "?";
  }
}

// ------------------------- Tampilan LCD ------------------------------------
// Baris 1: "OLI  72%  AMAN" — baris 2: grafik batang 16 kolom.
void tampilkanLcd(uint8_t persen, StatusLevel status) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("OLI ");
  if (persen < 10) {
    lcd.print(" ");
  }
  lcd.print(persen);
  lcd.print("%  ");
  lcd.print(namaStatus(status));

  // Grafik batang: jumlah kolom penuh = persen / 100 * 16.
  const uint8_t kolomPenuh = (static_cast<uint16_t>(persen) * LCD_KOLOM) / 100;
  lcd.setCursor(0, 1);
  for (uint8_t i = 0; i < LCD_KOLOM; i++) {
    lcd.print(i < kolomPenuh ? (char)255 : ' ');
  }
}

// ------------------------- Alarm buzzer ------------------------------------
// Pola non-blocking: 3 bunyi pendek (200 ms bunyi, 200 ms jeda) dalam
// satu siklus 2 detik. Dipanggil tiap loop; diam bila bukan RENDAH
// atau bila buzzer sedang di-mute.
void kelolaBuzzer(uint32_t sekarang) {
  if (statusSekarang != STATUS_RENDAH || buzzerDimatikan) {
    digitalWrite(PIN_BUZZER, LOW);
    buzzerSedangBunyi = false;
    hitungBunyi = 0;
    return;
  }
  if (sekarang - waktuAlarmTerakhir >= PERIODE_ALARM_MS) {
    waktuAlarmTerakhir = sekarang;
    hitungBunyi = 0;
    buzzerSedangBunyi = true;
    waktuBunyiTerakhir = sekarang;
    digitalWrite(PIN_BUZZER, HIGH);
    return;
  }
  if (buzzerSedangBunyi &&
      sekarang - waktuBunyiTerakhir >= DURASI_BUNYI_MS) {
    buzzerSedangBunyi = false;
    waktuBunyiTerakhir = sekarang;
    hitungBunyi++;
    digitalWrite(PIN_BUZZER, LOW);
    return;
  }
  if (!buzzerSedangBunyi && hitungBunyi > 0 && hitungBunyi < 3 &&
      sekarang - waktuBunyiTerakhir >= DURASI_JEDA_BUNYI_MS) {
    buzzerSedangBunyi = true;
    waktuBunyiTerakhir = sekarang;
    digitalWrite(PIN_BUZZER, HIGH);
  }
}

// ------------------------- Tombol mute -------------------------------------
// Tekan singkat = mute/unmute buzzer. Debounce 50 ms, deteksi tepi turun.
void kelolaTombol() {
  static bool tombolTerakhir = HIGH;
  static uint32_t waktuPerubahanTerakhir = 0;
  const bool tombol = digitalRead(PIN_TOMBOL_MUTE);
  const uint32_t sekarang = millis();
  if (tombol != tombolTerakhir &&
      sekarang - waktuPerubahanTerakhir >= 50) {
    waktuPerubahanTerakhir = sekarang;
    tombolTerakhir = tombol;
    if (tombol == LOW) {
      buzzerDimatikan = !buzzerDimatikan;
    }
  }
}

// ------------------------- Setup & loop ------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_MERAH, OUTPUT);
  pinMode(PIN_TOMBOL_MUTE, INPUT_PULLUP);
  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_LED_MERAH, LOW);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("PENGUKUR OLI");
  lcd.setCursor(0, 1);
  lcd.print("Sensor kapasitif");
  delay(1500);

  Serial.println("Pengukur level oli mesin — sensor kapasitif");
  Serial.println("Kalibrasi: catat Mentah saat KOSONG dan PENUH,");
  Serial.println("lalu isi KALIB_KOSONG dan KALIB_PENUH di sketch.");
}

void loop() {
  const uint32_t sekarang = millis();

  kelolaTombol();

  // Baca probe + perbarui status tiap INTERVAL_TAMPIL_MS.
  if (sekarang - waktuTampilTerakhir >= INTERVAL_TAMPIL_MS) {
    waktuTampilTerakhir = sekarang;
    const uint16_t mentah = bacaProbeMentah();
    persenLevel = mentahKePersen(mentah);
    statusSekarang = tentukanStatus(persenLevel, statusSekarang);

    // Mute otomatis batal begitu level kembali AMAN.
    if (statusSekarang == STATUS_AMAN) {
      buzzerDimatikan = false;
    }

    // LED merah menyala saat WASPADA dan RENDAH.
    digitalWrite(PIN_LED_MERAH,
                 statusSekarang == STATUS_AMAN ? LOW : HIGH);

    tampilkanLcd(persenLevel, statusSekarang);

    if (sekarang - waktuSerialTerakhir >= INTERVAL_SERIAL_MS) {
      waktuSerialTerakhir = sekarang;
      Serial.print("Mentah: ");
      Serial.print(mentah);
      Serial.print("  Level: ");
      Serial.print(persenLevel);
      Serial.print("%  Status: ");
      Serial.println(namaStatus(statusSekarang));
    }
  }

  kelolaBuzzer(sekarang);
}
