# ESP32 38-pin + BME280 (I2C) Wiring

## Koneksi

Gunakan mode I2C (bukan SPI).

| BME280 | ESP32 DevKit 38-pin |
|---|---|
| VCC / VIN | 3V3 |
| GND | GND |
| SDA | GPIO 21 |
| SCL | GPIO 22 |
| CSB / CS | 3V3 |
| SDO | GND (alamat 0x76) atau 3V3 (alamat 0x77) |

## Catatan

- Jangan pakai 5V pada VCC/VIN bila modul tidak punya regulator level-shifter. Paling aman: 3.3V.
- Mayoritas modul BME280 sudah punya pull-up I2C. Jika tidak stabil, tambah pull-up 4.7k ke 3.3V pada SDA dan SCL.
- Jika sensor tidak terdeteksi, ubah SDO (alamat I2C) atau cek jalur SDA/SCL.

## SoftAP / Konfigurasi

- Saat pertama kali dinyalakan (atau WiFi gagal), ESP32 membuka portal konfigurasi SSID: `ORION-BME280-XXXX`.
- Setelah tersambung, isi:
  - Server URL: `https://ews.clasnet.my.id/api/v1/telemetry` (hindari 301 redirect)
  - API Key: harus sama dengan `API_KEY` di server
  - Device ID: harus sama dengan device yang terdaftar di dashboard
  - Sea Level Pressure (hPa): default `1013.25`

Catatan: jangan copy URL dengan tanda backtick.
