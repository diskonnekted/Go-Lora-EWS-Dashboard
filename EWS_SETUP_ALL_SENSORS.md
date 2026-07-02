# Manual Setup EWS — Semua Jenis Sensor (Orion)

Dokumen ini fokus pada setup lapangan: pemilihan firmware, wiring/power, konfigurasi SoftAP, registrasi device di server, dan validasi data untuk semua jenis sensor yang dipakai pada EWS Orion.

## 1) Alur Setup (Ringkas)

1. Pilih **jenis EWS** (banjir / longsor / kamera / simulator).
2. Rakit **wiring sensor** sesuai panduan (perhatikan voltase & pin ESP32).
3. Upload firmware ke ESP32/ESP8266.
4. Konfigurasi server melalui SoftAP portal (jika firmware mendukung) atau hardcode.
5. Daftarkan `device_id` di **/admin** (wajib agar muncul di monitor).
6. Cek data di:
   - `/api/v1/latest` (ringkas status per device)
   - `/monitor` (card + grafik)
   - `/logs` (audit log minimal 7 hari)

## 2) Standar Pin & Voltase (Wajib Dipahami)

### 2.1 ESP32 (Dev Module 30-pin)
- Logika GPIO ESP32: **3.3V**.
- Hindari memberi **5V ke pin GPIO** langsung.

**Pin yang sebaiknya dihindari untuk sensor (sensitif boot/flash):**
- GPIO0, GPIO2, GPIO12, GPIO15 (boot strap)
- GPIO1/GPIO3 (UART0 untuk upload & serial)
- GPIO6–11 (SPI flash)

**ADC untuk sensor analog (soil):**
- Gunakan ADC1: GPIO32–GPIO39 (terutama GPIO34/35/36/39 input-only) agar tidak bentrok WiFi.
- Hindari ADC2 (GPIO0,2,4,12–15,25–27) saat WiFi aktif.

### 2.2 Voltase modul sensor (rekomendasi aman)
- VL53L1X (ToF): **3.3V** (paling aman)
- MPU6050: **3.3V** (paling aman)
- BMP280: **3.3V**
- BH1750 (GY-302): **3.3V**
- SW1801P / SW-520D: **3.3V** (output DO mengikuti VCC)
- GPS NEO-6M: umumnya board mendukung **5V** (punya regulator), tapi cek label modul
- HC-SR04: **5V** (ECHO perlu pembagi tegangan ke 3.3V)

## 3) Server & Aplikasi Web

### 3.1 Endpoint penting
- Telemetry (device → server): `POST /api/v1/telemetry` (butuh header `X-API-KEY`)
- Latest (publik): `GET /api/v1/latest`
- History per device (publik): `GET /api/v1/history/<device_id>`
- Admin (Basic Auth): `/admin`
- Logs 7 hari (Basic Auth): `/logs`

### 3.2 Registrasi device di /admin (WAJIB)
Monitor mengambil daftar device dari tabel `devices`. Jika device belum didaftarkan, telemetry bisa masuk namun card tidak muncul.

Field penting saat membuat device:
- `device_id`: harus sama persis dengan yang dikirim firmware
- `sensor_types`: berpengaruh pada UI dinamis (misal tampil GPS jika mengandung `Location`/`GPS`)
- `lat/lon`: koordinat lokasi fisik (akan dioverride ke telemetry)

Contoh `sensor_types`:
- Banjir: `Water Level, Vibration`
- Longsor + GPS: `Tilt, Location, Vibration`
- Full sensor: `Water Level, Tilt, Vibration, Location, BMP280, Light`

## 4) Firmware yang Disediakan (Repo Ini)

### 4.1 Longsor: GPS + Vibrasi + Tilt (SoftAP + Auto-baud)
- File: [esp32_longsor_gps_vib_tilt_softap_v3_autobaud.ino](file:///d:/xampp/htdocs/esp32/firmware/esp32_longsor_gps_vib_tilt_softap_v3_autobaud/esp32_longsor_gps_vib_tilt_softap_v3_autobaud.ino)
- Catatan:
  - GPS auto-baud scan 9600/38400/115200.
  - Tilt memakai mode “latch” (nilai terakhir tidak kembali 0 saat diam).
  - SoftAP portal IP `192.168.8.8`.

### 4.2 Simulator semua sensor (tanpa hardware sensor)
- File: [esp32_simulator_full_sensors_softap.ino](file:///d:/xampp/htdocs/esp32/firmware/esp32_simulator_full_sensors_softap/esp32_simulator_full_sensors_softap.ino)
- Cocok untuk test server/monitor/logs dan audit dashboard.

### 4.3 Banjir: ToF VL53L1X + MPU6050 (RiverGuard)
- File: [esp32_devkit_soil_hcsr04.ino](file:///d:/xampp/htdocs/esp32/firmware/esp32_devkit_soil_hcsr04/esp32_devkit_soil_hcsr04.ino) (paket sensor ultrasonik + soil)
- File: [vlx-river-mpu.ino](file:///d:/xampp/htdocs/esp32/firmware/vlx-river-mpu/vlx-river-mpu/vlx-river-mpu.ino) (VL53L1X + MPU6050, reverse logic water-level)
- Catatan: sesuaikan kalibrasi `SENSOR_TO_BOTTOM_CM` dan ambang relay jika dipakai.

## 5) Setup Sensor per Jenis

### 5.1 GPS NEO-6M (UART)
**Tujuan**: koordinat, satelit, HDOP, speed, course, shift.

**Wiring umum**
- VCC → 5V (atau 3V3 sesuai modul)
- GND → GND
- TX GPS → RX ESP32 (contoh RX2)
- RX GPS → TX ESP32 (opsional, bisa dilepas kalau hanya baca)

**Rekomendasi pin (aman dari konflik upload)**
- RX ESP32 = GPIO25, TX ESP32 = GPIO26 (UART2)

**Validasi**
- Di Serial Monitor cari indikator byte GPS per detik (mis. `gps_bytes_s` > 0).
- Jika `gps_bytes_s=0`: wiring/baud/power salah.
- Jika `gps_bytes_s>0` tapi `sats=0`: GPS belum fix (uji outdoor 1–5 menit).

### 5.2 SW1801P (Vibration DO)
**Tujuan**: intensitas getaran (event/peak).

**Wiring**
- VCC → 3V3
- GND → GND
- DO → GPIO27

**Kalibrasi fisik**
- Jika modul punya trimpot: putar sampai LED indikator nyaris menyala saat diam, agar sensitif.

### 5.3 SW-520D Dual Channel (Tilt DO1/DO2)
**Tujuan**: arah kemiringan (kanan/kiri/ekstrem).

**Wiring**
- VCC → 3V3
- GND → GND
- DO1 → GPIO32
- DO2 → GPIO33

**Catatan perilaku**
- Beberapa modul tilt mengeluarkan pulsa singkat. Firmware longsor v3 memakai sampling + latch agar nilai tilt stabil di dashboard.

### 5.4 BMP280 (I2C)
**Tujuan**: suhu, tekanan, ketinggian (estimasi).

**Wiring (I2C standar ESP32)**
- VCC → 3V3
- GND → GND
- SDA → GPIO21
- SCL → GPIO22

**Alamat I2C**
- Umum: `0x76` atau `0x77`.

### 5.5 BH1750 / GY-302 (I2C)
**Tujuan**: intensitas cahaya (lux).

**Wiring (sama I2C)**
- VCC → 3V3
- GND → GND
- SDA → GPIO21
- SCL → GPIO22

### 5.6 VL53L1X (ToF) untuk water level
**Tujuan**: jarak ke permukaan air, dikonversi jadi tinggi air.

**Konsep perhitungan**
- `water_level_cm = SENSOR_TO_BOTTOM_CM - distance_cm`
- Semakin kecil `distance_cm` (air makin dekat sensor), `water_level_cm` makin besar.

**Kalibrasi**
- Ukur tinggi sensor dari dasar sungai (cm) lalu set `SENSOR_TO_BOTTOM_CM`.

### 5.7 HC-SR04 (Ultrasonik) untuk water level
Lihat wiring lengkap: [WIRING_DEVKIT_SOIL.md](file:///d:/xampp/htdocs/esp32/WIRING_DEVKIT_SOIL.md)

Penting:
- VCC sensor 5V
- ECHO 5V harus diturunkan ke 3.3V (pembagi resistor) sebelum masuk GPIO ESP32.

### 5.8 Soil Moisture (Analog)
Lihat wiring & kalibrasi: [WIRING_DEVKIT_SOIL.md](file:///d:/xampp/htdocs/esp32/WIRING_DEVKIT_SOIL.md)

Penting:
- Gunakan ADC1 (contoh GPIO34).
- Kalibrasi nilai kering/basah dari Serial Monitor, lalu update konstanta di firmware.

## 6) Checklist Validasi Setelah Install

### 6.1 Validasi server menerima data
- Lihat di device Serial: status POST `202`.
- Cek di server:
  - `GET /api/v1/history/<device_id>` harus berisi data.
  - `GET /api/v1/latest` harus menunjukkan status `Active` untuk device tersebut.

### 6.2 Validasi UI
- `/monitor`: card muncul, nilai berubah, fullscreen bekerja.
- `/logs`: log 7 hari terlihat dan CSV bisa diunduh.

## 7) Troubleshooting Cepat

### 7.1 “Monitor tidak muncul”
- Pastikan device sudah terdaftar di `/admin`.
- Pastikan `device_id` yang dikirim firmware sama persis dengan `device_id` di admin.

### 7.2 “GPS tidak muncul”
- Tambahkan `Location`/`GPS` ke `sensor_types` device di admin.
- Pastikan telemetry menyertakan field GPS (atau minimal stream GPS terbaca di Serial).

### 7.3 “Tilt tidak stabil / kembali 0”
- Gunakan firmware longsor v3 yang sudah memakai latch.
- Pastikan DO1/DO2 memakai pullup (umumnya sudah di firmware).

## 8) Rekomendasi Retensi Log

Minimal audit 7 hari sudah terpenuhi oleh halaman `/logs`. Untuk audit lebih panjang:
- Tambahkan backup `ews.db` harian (mis. 30/90 hari), atau
- Migrasi ke PostgreSQL + backup terjadwal.
