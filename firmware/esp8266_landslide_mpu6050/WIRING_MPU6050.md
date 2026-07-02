# Panduan Wiring MPU6050 (Landslide Sensor) ke NodeMCU Amica (ESP8266)

Sensor MPU6050 adalah accelerometer + gyroscope yang sangat presisi untuk mendeteksi pergeseran (tilt) dan getaran (vibration) pada tanah longsor.

### 1. Komponen
*   **NodeMCU Amica / ESP8266**
*   **Modul MPU6050**
*   Kabel Jumper

### 2. Tabel Koneksi (Wiring)

| Pin MPU6050 | Pin NodeMCU (ESP8266) | Keterangan |
| :--- | :--- | :--- |
| **VCC** | **3.3V (3V3)** | Power Supply (MPU6050 umumnya support 3.3V-5V, tapi 3.3V lebih stabil) |
| **GND** | **GND** | Ground |
| **SCL** | **D1 (GPIO 5)** | Pin Clock I2C Default ESP8266 |
| **SDA** | **D2 (GPIO 4)** | Pin Data I2C Default ESP8266 |
| **INT** | - | Tidak dipakai (Opsional) |

### 3. Library yang Dibutuhkan
Install library berikut lewat **Library Manager** di Arduino IDE:
*   **Adafruit MPU6050** (by Adafruit)
*   **Adafruit Unified Sensor** (by Adafruit)
*   **Adafruit BusIO** (by Adafruit)
*   **WiFiManager** (by tzapu) -> Versi terbaru
*   **ArduinoJson** (by Benoit Blanchon)

### 4. Catatan Instalasi
*   Pastikan sensor terpasang datar saat inisialisasi awal.
*   Jika MPU6050 tidak terdeteksi, coba cek kabel atau alamat I2C (default 0x68, kadang 0x69 jika AD0 dihubungkan ke VCC).
