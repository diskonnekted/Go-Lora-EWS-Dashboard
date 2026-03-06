# Keterangan Proyek: ESP32 Water Level (VL53L1X + SoftAP)

Skrip ini digunakan untuk sensor ketinggian air menggunakan sensor jarak laser (ToF) VL53L1X.

### Fitur Utama
1.  **Sensor VL53L1X**: Mengukur jarak dengan presisi tinggi (hingga 4 meter).
2.  **SoftAP Config**: Membuat Hotspot WiFi `EWS-GATEWAY` (IP 192.168.2.1) untuk pengaturan SSID, Password, dan Server tanpa perlu coding ulang.
3.  **Anti-Brownout**: Fitur kestabilan daya untuk mencegah restart saat WiFi aktif.

### Wiring
*   **VL53L1X SDA** -> GPIO 21
*   **VL53L1X SCL** -> GPIO 22
*   **VCC** -> 3.3V
*   **GND** -> GND
