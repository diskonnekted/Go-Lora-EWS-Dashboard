# Wiring Guide: ESP32 DevKit V1 + HC-SR04

Berikut adalah panduan penyambungan kabel untuk modul **ORION32V1R4**.

## Komponen yang Dibutuhkan
1.  **ESP32 DevKit V1** (Microcontroller)
2.  **HC-SR04** (Ultrasonic Sensor)
3.  **Kabel Jumper** (Female-to-Male atau sesuai kebutuhan)
4.  **Breadboard** (Opsional)

## Skema Pin (Wiring)

| HC-SR04 Pin | ESP32 Pin | Keterangan |
| :--- | :--- | :--- |
| **VCC** | **VIN** (atau 5V) | HC-SR04 membutuhkan 5V agar akurat. Jangan gunakan 3.3V. |
| **GND** | **GND** | Ground (Masa) |
| **TRIG** | **D5** (GPIO 5) | Pin Trigger (Output dari ESP32) |
| **ECHO** | **D18** (GPIO 18) | Pin Echo (Input ke ESP32) |

> **Catatan Penting:** 
> HC-SR04 bekerja pada logika 5V, sedangkan ESP32 bekerja pada 3.3V. Meskipun seringkali aman menghubungkan ECHO langsung ke D18, disarankan menggunakan **Voltage Divider (Pembagi Tegangan)** untuk melindungi pin ESP32 jika digunakan jangka panjang.
>
> **Opsi Voltage Divider (Disarankan):**
> *   ECHO (HC-SR04) --> Resistor 1kΩ --> Pin D18 (ESP32)
> *   Pin D18 (ESP32) --> Resistor 2kΩ --> GND

## Kode Warna Kabel (Saran)
*   **Merah**: VCC / 5V
*   **Hitam**: GND
*   **Kuning/Hijau**: Data (TRIG/ECHO)

## Instalasi Software
1.  Buka **Arduino IDE**.
2.  Pastikan Board dipilih: **DOIT ESP32 DEVKIT V1**.
3.  Buka file `esp32_orion32v1r4.ino`.
4.  Upload kode ke ESP32.

## Kalibrasi Ketinggian Air
Pada kode program, terdapat konstanta:
```cpp
const int SENSOR_HEIGHT_CM = 1000; 
```
Nilai `1000` (cm) adalah asumsi tinggi sensor dari dasar sungai.
*   **Water Level** dihitung dengan rumus: `Tinggi Sensor - Jarak Terukur`.
*   Jika jarak terukur 200cm, maka Water Level = 1000 - 200 = 800cm.
*   Sesuaikan nilai ini dengan kondisi lapangan agar data akurat.
