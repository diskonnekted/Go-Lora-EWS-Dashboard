# Orion RiverGuard V.2 — Manual

Manual ini untuk perangkat Early Warning System (EWS) **Orion RiverGuard V.2** berbasis ESP32 dengan sensor:
- GPS NEO-6M
- Sensor vibrasi SW1801P
- Sensor tilt dual channel SW-520D (Tilt Switch Module)

Perangkat mengirim data berkala ke server lokal melalui endpoint:
- `/sungai/api/ews/push`

## 1) Ringkasan Fungsi

Orion RiverGuard V.2 digunakan untuk pemantauan indikasi **tanah longsor** berbasis kombinasi:
- Perubahan/aktifnya tilt switch (indikasi kemiringan/gerakan),
- Tingkat vibrasi (indikasi getaran),
- Data GPS (lokasi, satelit, akurasi/HDOP, kecepatan) untuk pelacakan posisi.

Output utama yang dikirim ke server:
- `type`: `"landslide"`
- `value`: skor longsor (0–90)
- `sensors`: detail tilt/vibrasi dan metadata GPS

## 2) Spesifikasi

### 2.1 Hardware
- MCU: ESP32 Dev Module (30 pin)
- WiFi: 2.4GHz (mode STA)
- GPS: NEO-6M (UART, default 9600 baud)
- Vibrasi: SW1801P (digital pulse)
- Tilt: SW-520D dual channel (dua input digital)
- Tegangan kerja:
  - ESP32: 3.3V logic
  - Modul sensor mengikuti modul masing-masing (umumnya 3.3V/5V untuk GPS, 3.3V untuk SW1801P/SW-520D)

### 2.2 Firmware (parameter bawaan)
- Interval kirim data: 5000 ms
- Window vibrasi: 1000 ms
- Skor:
  - `vibrationScore` berbasis jumlah pulse per window (di-EMA)
  - `tiltScore` 30 poin per channel yang aktif (2 channel max 60)
  - Total skor dikunci pada 0–90

### 2.3 Format Data (Payload)

Contoh payload yang dikirim:

```json
{
  "id": "EWS-GPS-VIB-TILT-001",
  "type": "landslide",
  "value": 45.0,
  "sensors": {
    "tiltDeg": 45.0,
    "tiltA": true,
    "tiltB": false,
    "vibration": 12.5,
    "gps": {
      "lat": -7.123456,
      "lng": 109.123456,
      "altM": 125.3,
      "speedKmh": 0.0,
      "hdop": 1.2,
      "sats": 7
    }
  },
  "battery": 100,
  "wifi": -45
}
```

## 3) Wiring (ESP32 30 Pin)

### 3.1 GPS NEO-6M (UART)
- GPS TX → ESP32 GPIO16 (RX)
- GPS RX → ESP32 GPIO17 (TX)
- GPS GND → ESP32 GND
- GPS VCC → 5V atau 3V3 sesuai modul GPS

Catatan:
- Banyak modul NEO-6M aman diberi 5V karena ada regulator onboard, tapi sinyal TX/RX tetap TTL. Jika ragu gunakan 3V3.

### 3.2 SW1801P (Vibration)
- SW1801P DO → ESP32 GPIO27
- SW1801P GND → ESP32 GND
- SW1801P VCC → ESP32 3V3

### 3.3 SW-520D Dual Channel (Tilt)
- Tilt DO1 → ESP32 GPIO32
- Tilt DO2 → ESP32 GPIO33
- Tilt GND → ESP32 GND
- Tilt VCC → ESP32 3V3

## 4) Cara Instalasi Firmware

### 4.1 File firmware
Gunakan file:
- `public/firmware/ews_gps_sw1801p_sw520d_esp32.ino`

### 4.2 Library Arduino
Pastikan terpasang:
- `TinyGPSPlus`

### 4.3 Konfigurasi yang perlu disesuaikan
Di bagian atas firmware:
- `WIFI_SSID` dan `WIFI_PASS`
- `SERVER_URL`
- `DEVICE_ID`

Contoh untuk server lokal di laptop/PC:
- `SERVER_URL = "http://192.168.1.16:3000/sungai/api/ews/push"`

Catatan penting:
- Jika tanpa port `:3000`, perangkat akan menembak port 80 dan sering gagal.

## 5) Cara Penggunaan (Uji Lokal)

### 5.1 Jalankan server lokal
Di folder project web:
- Jalankan dev server yang bisa diakses dari jaringan (LAN):
  - `npm run dev -- --hostname 0.0.0.0 --port 3000`

Pastikan dari HP yang terhubung WiFi yang sama bisa membuka:
- `http://192.168.1.16:3000/sungai/`

### 5.2 Upload firmware ke ESP32
- Pilih Board: ESP32 Dev Module
- Baud Serial Monitor: 115200

### 5.3 Verifikasi koneksi
Di Serial Monitor akan muncul log seperti:
- `post: 200 -> http://192.168.1.16:3000/sungai/api/ews/push`
- `resp: {"success":true}`

### 5.4 Melihat data di dashboard
- Buka `http://192.168.1.16:3000/sungai`
- Masuk ke tampilan monitor
- Pilih node dengan ID sesuai `DEVICE_ID`

## 6) Interpretasi Data

- `tiltA` dan `tiltB`:
  - `true` biasanya menandakan switch aktif (posisi miring/terpicu).
- `vibration`:
  - nilai berbasis hitungan pulsa, dismoothing dengan EMA.
- `value` (skor longsor):
  - mendekati 0: stabil
  - meningkat: indikasi tilt/vibrasi meningkat
  - 0–90: dibatasi untuk memudahkan visualisasi.

Rekomendasi lapangan:
- Tentukan ambang internal organisasi (mis. 30=waspada, 60=bahaya) berdasarkan uji lokasi.

## 7) Troubleshooting

### 7.1 WiFi tersambung tapi POST gagal
Gejala:
- `wifi=up` tapi `post: -1` atau `err: connection refused`

Penyebab umum dan solusi:
- SERVER_URL tanpa port (harus `:3000` untuk dev server)
- Server hanya listen di localhost
  - Jalankan: `npm run dev -- --hostname 0.0.0.0 --port 3000`
- Firewall Windows memblok port 3000
  - Izinkan Node.js/port 3000 di Private Network

### 7.2 `post: 404` atau `post: 500`
- 404: path salah. Pastikan endpoint:
  - `/sungai/api/ews/push`
- 500: backend error. Cek log terminal Next.js, dan coba buka:
  - `http://<ip>:3000/sungai/api/ews/push` (GET)

### 7.3 Data tidak muncul di dashboard atau statis
- Pastikan `post: 200` muncul berkala.
- Pastikan Anda membuka dashboard di host yang sama (IP yang sama) dengan server yang menerima push.
- Di dashboard, cek indikator “Update Xs”:
  - Jika “stale”, berarti tidak ada push baru.

### 7.4 GPS tidak mendapat fix
Gejala:
- `lat/lng` menjadi `null` pada payload

Solusi:
- Pastikan GPS berada di area terbuka (langit terlihat), tunggu 1–3 menit.
- Cek wiring TX/RX tidak tertukar.
- Pastikan baud GPS 9600 sesuai modul.

### 7.5 Vibrasi/tilt terlalu sensitif atau kurang sensitif
Solusi (ubah parameter firmware):
- Kurangi/naikkan `VIB_COUNT_TO_SCORE`
- Kurangi/naikkan `TILT_SCORE_PER_CHANNEL`
- Ubah `VIB_EMA_ALPHA` untuk smoothing (lebih kecil = lebih halus)

## 8) Identitas Perangkat

Nama produk: **Orion RiverGuard V.2**

Untuk membedakan unit di lapangan:
- Set `DEVICE_ID` unik, misalnya:
  - `ORION-RG2-LS-001`
  - `ORION-RG2-LS-002`

