## Pinout (NodeMCU / Wemos D1 Mini)

| Sensor/Modul | Fungsi | ESP8266 |
|---|---|---|
| I2C (BMP280 / MPU6050 / VL53L1X) | SDA | D2 (GPIO4) |
| I2C (BMP280 / MPU6050 / VL53L1X) | SCL | D1 (GPIO5) |
| VL53L1X | XSHUT (opsional) | D0 (GPIO16) |
| Rotary Encoder | A/CLK | D5 (GPIO14) |
| Rotary Encoder | B/DT | D6 (GPIO12) |
| Rotary Encoder | SW | D7 (GPIO13) |
| Built-in LED | LED | D4 (GPIO2) |

## Catatan

- BMP280 address biasanya 0x76 atau 0x77.
- MPU6050 address biasanya 0x68.
- VL53L1X address default 0x29.
- Rotary encoder dihitung sebagai `distance_cm`. Tombol SW digunakan untuk Set Zero.

