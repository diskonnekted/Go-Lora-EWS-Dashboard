# Keterangan Proyek: ESP32 Vibration Sensor (Digital Only)

Skrip ini khusus untuk sensor getaran (Vibration) menggunakan modul SW-18010P atau SW-420 dengan output Digital.

### Fitur Utama
1.  **Deteksi Getaran**: Menghitung jumlah pulsa getaran dalam rentang waktu tertentu.
2.  **Optimasi Daya**: Mengatur TX Power WiFi agar hemat energi dan stabil.
3.  **Brownout Detector Disabled**: Mencegah bootloop akibat lonjakan arus saat kirim data.

### Wiring
*   **Sensor DO (Digital Out)** -> GPIO 13
*   **VCC** -> 3.3V
*   **GND** -> GND
