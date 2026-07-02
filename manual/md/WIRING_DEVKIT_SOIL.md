# Wiring Guide: ESP32 DevKit V1 + HC-SR04 + Soil Moisture Sensor

## Komponen
1. ESP32 DevKit V1 (30 Pin / 38 Pin)
2. HC-SR04 (Ultrasonic)
3. Soil Moisture Sensor (Capacitive / Resistive - Analog)
4. Kabel Jumper

## 1. HC-SR04 (Ultrasonic)
| Sensor | ESP32 Pin | Catatan |
| :--- | :--- | :--- |
| VCC | VIN (5V) | Jangan gunakan 3.3V |
| GND | GND | - |
| TRIG | D5 (GPIO 5) | - |
| ECHO | D18 (GPIO 18) | Gunakan resistor pembagi tegangan jika perlu (5V -> 3.3V) |

## 2. Soil Moisture Sensor (Analog)
Penting: gunakan pin ADC1 pada ESP32 agar tidak bentrok dengan WiFi.

| Sensor | ESP32 Pin | Catatan |
| :--- | :--- | :--- |
| VCC | 3.3V | Agar output max 3.3V (aman untuk ESP32) |
| GND | GND | - |
| AOUT | D34 (GPIO 34) | ADC1_CH6 (Input Only) |

Catatan: D34, D35, D36, D39 adalah pin input only.

## Kalibrasi Sensor Tanah
Di firmware soil, sesuaikan nilai dry/wet:

```cpp
const int SOIL_DRY = 4095;
const int SOIL_WET = 1500;
```

Langkah:
- Celupkan sensor ke air → catat `Soil Raw` → set sebagai `SOIL_WET`
- Keringkan sensor → catat `Soil Raw` → set sebagai `SOIL_DRY`
- Upload ulang firmware

