# Pengukur Level Oli Mesin — ESP32 + Sensor Kapasitif + LCD I2C + Buzzer

Oli mesin yang menipis diam-diam itu berbahaya: mesin kehabisan pelumas
baru ketahuan setelah bunyi kasar — dan saat itu kerusakannya sudah
terjadi. Alat ini membaca level oli dari luar tangki, tanpa membuka
tutup dan tanpa mencelupkan apa pun ke dalam oli.

> 🎥 **Video demo (YouTube Shorts):** https://www.youtube.com/shorts/gTCdpvdYGuI

## Angka yang dipakai alat ini

- Probe dua pelat tembaga di dinding luar tangki membentuk kapasitor;
  oli punya konstanta dielektrik sekitar **2,2** (udara 1,0), jadi makin
  tinggi permukaan oli, makin besar kapasitansi probe.
- ESP32 membaca kapasitansi lewat pin sentuh **GPIO4 (T0)** dengan
  `touchRead()` — nilai bacaannya **turun** saat kapasitansi naik.
  Pembacaan dirata-rata dari **20 sampel** supaya stabil.
- Pemetaan dua titik kalibrasi: nilai saat probe di udara (**72**)
  dipetakan ke **0 persen**, nilai saat probe terendam penuh oli (**28**)
  dipetakan ke **100 persen**. Angka ini tergantung ukuran dan jarak
  pelat probe — kalibrasi lewat Serial Monitor (lihat bawah).
- Ambang status: **50 persen** ke atas AMAN, **30–49 persen** WASPADA,
  di bawah **30 persen** RENDAH — buzzer berbunyi (3 bunyi tiap 2 detik)
  dan LED merah menyala. Histeresis **5 persen** mencegah status
  berkedip di dekat ambang.
- LCD 16x2 I2C alamat **0x27** (sebagian modul 0x3F), SDA GPIO21,
  SCL GPIO22.

## Cara kerja

**Baca probe:** tiap 500 ms ESP32 membaca pin sentuh 20 kali, dihitung
rata-ratanya, lalu dipetakan jadi persen antara `KALIB_KOSONG` dan
`KALIB_PENUH`. Karena nilai mentah turun saat oli naik, pemetaannya
dibalik: nilai kosong = 0 persen, nilai penuh = 100 persen.

**Status + alarm:** status ditentukan dari persen dengan histeresis —
turun segera saat melewati ambang, naik hanya bila persen sudah melewati
ambang + 5 persen. Saat RENDAH, buzzer dibunyikan non-blocking (pola 3
bunyi tiap 2 detik, tanpa `delay()` di loop) dan LED merah menyala.
Saat WASPADA, LED menyala tapi buzzer diam.

**Tombol mute:** tekan tombol di GPIO15 untuk mematikan bunyi buzzer
sementara (LED tetap menyala). Mute otomatis batal begitu level kembali
AMAN. LCD menampilkan persen + status di baris 1 dan grafik batang
16 kolom di baris 2; Serial Monitor (115200 baud) mencetak nilai mentah,
persen, dan status tiap 1 detik.

## Wiring

| Komponen | Pin modul | ESP32 / lain |
|---|---|---|
| Probe kapasitif | Pelat ukur | GPIO4 (T0) |
| Probe kapasitif | Pelat lawan | GND |
| LCD 16x2 I2C (0x27) | SDA | GPIO21 |
| LCD 16x2 I2C (0x27) | SCL | GPIO22 |
| LCD 16x2 I2C (0x27) | VCC | 5V (dari VIN) |
| LCD 16x2 I2C (0x27) | GND | GND |
| Buzzer aktif 3-5V | (+) | GPIO25 |
| Buzzer aktif 3-5V | (-) | GND |
| LED merah + resistor 220 ohm | Anoda | GPIO26 |
| LED merah + resistor 220 ohm | Katoda | GND |
| Tombol mute | Satu kaki | GPIO15 |
| Tombol mute | Kaki lain | GND |
| ESP32 | VIN | USB 5V |

Skema lengkap: [schematic.png](schematic.png)

## Konfigurasi

Semua pengaturan ada di bagian atas sketch, tanpa magic number:

- `KALIB_KOSONG` — nilai mentah saat probe di udara (default 72).
- `KALIB_PENUH` — nilai mentah saat probe terendam penuh oli (default 28).
- `JUMLAH_SAMPEL` — 20 sampel per pembacaan.
- `AMBANG_WASPADA` / `AMBANG_RENDAH` — 50 / 30 persen.
- `HISTERESIS` — 5 persen.
- `ALAMAT_LCD` — 0x27 (sebagian modul memakai 0x3F).

## Kalibrasi (wajib sekali)

Nilai mentah tergantung ukuran pelat, jarak antar pelat, dan ketebalan
dinding tangki — jadi kalibrasi dulu sebelum dipakai:

1. Upload sketch, buka Serial Monitor (115200 baud).
2. Dengan tangki **kosong** (probe di udara), catat angka `Mentah`.
3. Dengan tangki **penuh** (probe terendam penuh oli), catat angka `Mentah`.
4. Isi `KALIB_KOSONG` dengan angka kosong dan `KALIB_PENUH` dengan
   angka penuh, lalu upload ulang.

Catatan: probe menempel di **luar** dinding tangki (tidak tercelup oli)
dan hanya bekerja pada tangki berdinding non-logam (plastik/fiberglass).
Jangan pakai alat ini sebagai satu-satunya penanda oli — tetap cek
dipstik secara berkala.

## Compile terverifikasi

Diuji dengan arduino-cli 1.6.0, ESP32 core 4.0.0, board esp32:esp32:esp32:

| | Ukuran |
|---|---|
| Flash | 330.049 byte (25% dari 1.310.720) |
| RAM | 24.936 byte (7% dari 327.680) |

## Library

- LiquidCrystal_I2C 1.1.2 — lihat folder `libraries/` (atau instal dari
  Library Manager Arduino IDE).
