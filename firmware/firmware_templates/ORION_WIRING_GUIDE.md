# ORION WIRING GUIDE
Dokumentasi penyambungan kabel untuk berbagai perangkat dan sensor dalam ekosistem ORION.

## 1. ESP32 DevKit V1 (30 Pin) & Dev Module

### HC-SR04 (Ultrasonic)
| Sensor | ESP32 Pin | Catatan |
| :--- | :--- | :--- |
| VCC | VIN (5V) | Wajib 5V |
| GND | GND | - |
| TRIG | D5 | GPIO 5 |
| ECHO | D18 | GPIO 18 (Gunakan Resistor 1kΩ/2kΩ disarankan) |

### VL53L1X (LiDAR)
| Sensor | ESP32 Pin | Catatan |
| :--- | :--- | :--- |
| VCC | 3V3 | - |
| GND | GND | - |
| SDA | D21 | GPIO 21 |
| SCL | D22 | GPIO 22 |

### MPU6050 (Gyro)
| Sensor | ESP32 Pin | Catatan |
| :--- | :--- | :--- |
| VCC | 3V3 | - |
| GND | GND | - |
| SDA | D21 | GPIO 21 (Paralel dengan VL53L1X) |
| SCL | D22 | GPIO 22 (Paralel dengan VL53L1X) |

### Vibration (SW-18020P)
| Sensor | ESP32 Pin | Catatan |
| :--- | :--- | :--- |
| VCC | 3V3 | - |
| GND | GND | - |
| DO | D35 | Digital Out (Optional) |
| AO | D34 | Analog Out (Wajib untuk grafik) |

---

## 2. ESP8266 (NodeMCU / Amica)

### HC-SR04
| Sensor | ESP8266 Pin | Catatan |
| :--- | :--- | :--- |
| VCC | VIN (5V) | - |
| GND | GND | - |
| TRIG | D5 | GPIO 14 |
| ECHO | D6 | GPIO 12 |

### I2C Sensors (MPU6050 / VL53L1X)
| Sensor | ESP8266 Pin | Catatan |
| :--- | :--- | :--- |
| SDA | D2 | GPIO 4 |
| SCL | D1 | GPIO 5 |

### Vibration
| Sensor | ESP8266 Pin | Catatan |
| :--- | :--- | :--- |
| AO | A0 | Satu-satunya pin Analog |

---

## 3. ESP32-CAM (AI Thinker)
*Catatan: Pin sangat terbatas karena digunakan untuk Kamera dan SD Card.*

*   **Flash LED**: GPIO 4
*   **Built-in LED**: GPIO 33 (Inverse Logic)
*   **External Sensor**: Gunakan GPIO 12, 13, 14, 15, 16 (Hati-hati konflik dengan SD Card)

### Soil Moisture Sensor (Analog)
**PERHATIAN:** ESP32-CAM memiliki keterbatasan pin Analog. Sebagian besar pin Analog digunakan oleh WiFi (ADC2) atau Kamera (ADC1). Penggunaan sensor Analog bersamaan dengan WiFi dapat menyebabkan pembacaan tidak stabil atau bernilai 0.
| Sensor | ESP32-CAM Pin | Catatan |
| :--- | :--- | :--- |
| VCC | 3.3V / 5V | Cek spesifikasi sensor (biasanya 3.3V aman) |
| GND | GND | - |
| AO (Analog) | GPIO 13 | Bisa konflik dengan SD Card (Data 3) |
| DO (Digital) | GPIO 12 | Opsional (Konflik dengan SD Card Data 2) |

> **Rekomendasi:** Jika hasil pembacaan analog tidak stabil, pertimbangkan menggunakan sensor kelembaban tanah berbasis **Digital (I2C/Capacitive Digital)** atau gunakan ESP32 DevKit terpisah untuk sensor.

## 4. ESP32 Wrover CAM (Freenove)
*   **Camera Pins**: Sudah terintegrasi (lihat skrip `ORION_Universal_Camera.ino` untuk mapping lengkap).
