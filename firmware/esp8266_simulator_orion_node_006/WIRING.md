## Pinout (NodeMCU / Wemos D1 Mini)

| Fungsi | ESP8266 | Catatan |
|---|---|---|
| I2C SDA | D2 (GPIO4) | Untuk MPU6050 / sensor I2C lain |
| I2C SCL | D1 (GPIO5) | Untuk MPU6050 / sensor I2C lain |
| Ultrasonic TRIG | D5 (GPIO14) | Untuk HC-SR04 |
| Ultrasonic ECHO | D6 (GPIO12) | Untuk HC-SR04 |
| Vibration DO | D7 (GPIO13) | Untuk SW-420 / modul getaran DO |
| Soil Analog | A0 | 0–1V (butuh divider bila sensor 3.3V) |
| Relay Out | D0 (GPIO16) | Output relay/driver |
| LED Built-in | D4 (GPIO2) | Aktif LOW |

## Power

| Modul | ESP8266 |
|---|---|
| VCC | 3V3 |
| GND | GND |

## Catatan koneksi sensor

- HC-SR04 umumnya butuh 5V. Pastikan ECHO diturunkan ke 3.3V (level shifter/divider) sebelum masuk ESP8266.
- A0 ESP8266 maksimum 1V. Jika sensor soil output 3.3V, wajib pakai pembagi tegangan.
- SW-18010P tanpa modul bisa dipakai sebagai switch: satu kaki ke D7, satu kaki ke GND, dengan `INPUT_PULLUP`.

## Telemetry yang dikirim (simulasi riak kecil)

- `device_id`: `ORION-NODE-006`
- `water_level` (cm)
- `vibration`
- `tilt` (derajat)
- `battery` (%)
- `soil_moisture` (%)
- `temperature` (°C)

