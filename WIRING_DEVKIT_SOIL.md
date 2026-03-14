# Wiring Guide: ESP32 DevKit V1 + HC-SR04 + Soil Moisture Sensor

## Komponen
1.  **ESP32 DevKit V1** (30 Pin / 38 Pin)
2.  **HC-SR04** (Ultrasonic)
3.  **Soil Moisture Sensor** (Capacitive / Resistive - Analog)
4.  **Kabel Jumper**

## 1. HC-SR04 (Ultrasonic)
| Sensor | ESP32 Pin | Catatan |
| :--- | :--- | :--- |
| **VCC** | **VIN** (5V) | Jangan gunakan 3.3V |
| **GND** | **GND** | - |
| **TRIG** | **D5** (GPIO 5) | - |
| **ECHO** | **D18** (GPIO 18) | Gunakan resistor pembagi tegangan jika perlu (5V -> 3.3V) |

## 2. Soil Moisture Sensor (Analog)
*Penting: Gunakan pin ADC1 pada ESP32 agar tidak bentrok dengan WiFi.*

| Sensor | ESP32 Pin | Catatan |
| :--- | :--- | :--- |
| **VCC** | **3.3V** | Agar output max 3.3V (aman untuk ESP32) |
| **GND** | **GND** | - |
| **AOUT** | **D34** (GPIO 34) | Pin ADC1_CH6 (Input Only) |

> **Catatan:** Pin D34, D35, D36, D39 adalah pin **Input Only**. Jangan gunakan untuk output (LED/Relay).

## Kalibrasi Sensor Tanah
Dalam kode program (`esp32_devkit_soil_hcsr04.ino`), terdapat nilai kalibrasi:
```cpp
const int SOIL_DRY = 4095; // Nilai saat kering (di udara)
const int SOIL_WET = 1500; // Nilai saat basah (di air)
```
1.  Celupkan sensor ke air -> Catat nilai `Soil Raw` di Serial Monitor -> Masukkan ke `SOIL_WET`.
2.  Biarkan sensor kering di udara -> Catat nilai `Soil Raw` -> Masukkan ke `SOIL_DRY`.
3.  Upload ulang kode setelah kalibrasi.
