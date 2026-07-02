# ESP32 38-pin + Soil Moisture (Analog) Wiring

## Koneksi (sensor analog)

| Sensor Soil | ESP32 DevKit 38-pin |
|---|---|
| VCC | 3V3 |
| GND | GND |
| AO | GPIO 36 (VP / ADC1) |

## Koneksi (sensor getaran SW-18010P)

### Jika memakai modul SW-18010P (ada DO)

| Modul SW-18010P | ESP32 DevKit 38-pin |
|---|---|
| VCC | 3V3 |
| GND | GND |
| DO | GPIO 27 |

### Jika memakai sensor SW-18010P tanpa modul (switch)

| SW-18010P | ESP32 DevKit 38-pin |
|---|---|
| Kaki 1 | GPIO 27 |
| Kaki 2 | GND |

## Koneksi (Extensometer Rotary Encoder)

### Rotary encoder modul (CLK/DT/SW)

| Rotary Encoder | ESP32 DevKit 38-pin |
|---|---|
| VCC | 3V3 |
| GND | GND |
| CLK / A | GPIO 32 |
| DT / B | GPIO 33 |
| SW | GPIO 25 |

## Catatan penting

- ESP32 tidak punya pin “A0” seperti Arduino UNO. Untuk 38-pin DevKit, yang aman untuk ADC input adalah GPIO 36/39/34/35 (ADC1). Di firmware ini dipakai GPIO 36.
- Tegangan maksimal ADC ESP32 adalah 3.3V. Pastikan output AO sensor tidak 5V.
- Untuk kalibrasi, isi nilai:
  - `Soil Dry Raw (air)` = pembacaan saat sensor kering di udara
  - `Soil Wet Raw (water)` = pembacaan saat sensor dicelup air
- Getaran dibaca sebagai jumlah trigger per interval kirim (default 5 detik) dan dikirim sebagai field `vibration`.
- Extensometer dikirim sebagai field `distance_cm` (panjang tarikan dalam cm).
- Nilai extensometer dihitung: `distance_cm = encoder_count * wheel_circumference_mm / pulses_per_rev / 10`.

## SoftAP / Konfigurasi

- Saat pertama kali dinyalakan (atau WiFi gagal), ESP32 membuka portal konfigurasi SSID: `ORION-SOIL-XXXX`.
- Isi:
  - Server URL: `https://ews.clasnet.my.id/api/v1/telemetry` (hindari 301 redirect)
  - API Key: harus sama dengan `API_KEY` di server
  - Device ID: harus sama dengan device yang terdaftar di dashboard
  - Encoder Pulses/Rev: default `20`
  - Wheel Circumference (mm): default `100.0`
  - Encoder Invert (0/1): default `0`

Catatan: jangan copy URL dengan tanda backtick.
