# Keterangan Proyek: ESP32 Landslide Sensor (SoftAP Version)

Skrip ini adalah versi awal untuk sensor tanah longsor (Landslide) yang mendukung konfigurasi lewat WiFi (SoftAP).

### Fitur Utama
1.  **WiFiManager**: Konfigurasi WiFi lewat HP (Connect ke `EWS-SETUP`).
2.  **MPU6050**: Membaca kemiringan (Tilt).
3.  **Vibration**: Membaca getaran tanah.

### Wiring
*   **MPU6050 SDA** -> GPIO 21
*   **MPU6050 SCL** -> GPIO 22
*   **Vibration** -> GPIO 34
