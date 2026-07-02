# Manual Setup EWS — Semua Jenis Sensor (Orion)

Dokumen ini fokus pada setup lapangan: pemilihan firmware, wiring/power, konfigurasi SoftAP, registrasi device di server, dan validasi data untuk semua jenis sensor yang dipakai pada EWS Orion.

## 1) Alur Setup (Ringkas)

1. Pilih jenis EWS (banjir / longsor / kamera / simulator).
2. Rakit wiring sensor sesuai panduan (perhatikan voltase & pin ESP32).
3. Upload firmware ke ESP32/ESP8266.
4. Konfigurasi server melalui SoftAP portal (jika firmware mendukung) atau hardcode.
5. Daftarkan `device_id` di /admin (wajib agar muncul di monitor).
6. Cek data di:
   - `/api/v1/latest` (ringkas status per device)
   - `/monitor` (card + grafik)
   - `/logs` (audit log minimal 7 hari)

## 2) Standar Pin & Voltase (Wajib Dipahami)

### 2.1 ESP32 (Dev Module 30-pin)
- Logika GPIO ESP32: 3.3V.
- Hindari memberi 5V ke pin GPIO langsung.

Pin yang sebaiknya dihindari untuk sensor (sensitif boot/flash):
- GPIO0, GPIO2, GPIO12, GPIO15 (boot strap)
- GPIO1/GPIO3 (UART0 untuk upload & serial)
- GPIO6–11 (SPI flash)

ADC untuk sensor analog (soil):
- Gunakan ADC1: GPIO32–GPIO39 (terutama GPIO34/35/36/39 input-only) agar tidak bentrok WiFi.
- Hindari ADC2 (GPIO0,2,4,12–15,25–27) saat WiFi aktif.

### 2.2 Voltase modul sensor (rekomendasi aman)
- VL53L1X (ToF): 3.3V
- MPU6050: 3.3V
- BMP280: 3.3V
- BH1750 (GY-302): 3.3V
- SW1801P / SW-520D: 3.3V
- GPS NEO-6M: umumnya board mendukung 5V (cek label modul)
- HC-SR04: 5V (ECHO perlu pembagi tegangan ke 3.3V)

## 3) Server & Aplikasi Web

### 3.1 Endpoint penting
- Telemetry: `POST /api/v1/telemetry` (X-API-KEY)
- Latest: `GET /api/v1/latest`
- History: `GET /api/v1/history/<device_id>`
- Admin: `/admin` (Basic Auth)
- Logs: `/logs` (Basic Auth)
- Manual: `/manual/` (public)

### 3.2 Registrasi device di /admin (WAJIB)
Monitor mengambil daftar device dari tabel `devices`. Jika device belum didaftarkan, telemetry bisa masuk namun card tidak muncul.

Field penting:
- `device_id`: harus sama persis dengan yang dikirim firmware
- `sensor_types`: berpengaruh pada UI dinamis (misal tampil GPS jika mengandung `Location`/`GPS`)
- `lat/lon`: koordinat lokasi fisik (akan dioverride ke telemetry)

Contoh `sensor_types`:
- Banjir: `Water Level, Vibration`
- Longsor + GPS: `Tilt, Location, Vibration`
- Full sensor: `Water Level, Tilt, Vibration, Location, BMP280, Light`

## 4) Firmware (Pilihan Cepat)

### 4.1 Longsor: GPS + Vibrasi + Tilt (SoftAP + Auto-baud)
- Firmware: [ESP32_LONGSOR_GPS_V3_AUTObaud.md](ESP32_LONGSOR_GPS_V3_AUTObaud.md)

### 4.2 Simulator semua sensor (tanpa hardware sensor)
- Firmware: [ESP32_SIMULATOR_FULL_SENSORS.md](ESP32_SIMULATOR_FULL_SENSORS.md)

### 4.3 Soil + HC-SR04
- Wiring: [WIRING_DEVKIT_SOIL.md](WIRING_DEVKIT_SOIL.md)

## 5) Setup Sensor per Jenis

### 5.1 GPS NEO-6M (UART)
Tujuan: koordinat, satelit, HDOP, speed, course, shift.

Wiring:
- VCC → 5V/3V3 sesuai modul
- GND → GND
- TX GPS → RX ESP32 (pin RX yang dipakai firmware)
- RX GPS → TX ESP32 (opsional)

Rekomendasi pin aman:
- RX ESP32 = GPIO25, TX ESP32 = GPIO26 (UART2)

Validasi:
- `gps_bytes_s` harus > 0 bila NMEA terbaca.
- Jika `gps_bytes_s=0`: wiring/baud/power salah.
- Jika `gps_bytes_s>0` tapi `sats=0`: belum fix (uji outdoor 1–5 menit).

### 5.2 SW1801P (Vibration DO)
Wiring:
- VCC → 3V3
- GND → GND
- DO → GPIO27

### 5.3 SW-520D Dual Channel (Tilt)
Wiring:
- VCC → 3V3
- GND → GND
- DO1 → GPIO32
- DO2 → GPIO33

Catatan:
- Banyak modul tilt menghasilkan pulsa singkat. Gunakan firmware tilt yang memakai latch agar nilai stabil.

### 5.4 BMP280 (I2C)
Wiring:
- VCC → 3V3
- GND → GND
- SDA → GPIO21
- SCL → GPIO22

Alamat I2C umum: 0x76 / 0x77.

### 5.5 BH1750 / GY-302 (I2C)
Wiring:
- VCC → 3V3
- GND → GND
- SDA → GPIO21
- SCL → GPIO22

### 5.6 HC-SR04
Wiring & catatan pembagi tegangan: [WIRING_DEVKIT_SOIL.md](WIRING_DEVKIT_SOIL.md)

### 5.7 Soil Moisture (Analog)
Gunakan ADC1 (mis. GPIO34). Kalibrasi dry/wet dari Serial Monitor.

## 6) Checklist Validasi

- Device sudah terdaftar di /admin.
- `/api/v1/history/<device_id>` ada data.
- `/monitor` card tampil dan nilai berubah.
- `/logs` menampilkan minimal 7 hari dan CSV bisa diunduh.

