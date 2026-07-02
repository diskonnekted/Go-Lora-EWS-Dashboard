# Panduan Wiring Freenove ESP32 Wrover CAM + Sensor Getaran

## Komponen
1.  **Board:** Freenove ESP32 Wrover CAM (atau ESP32 Wrover DevKit)
2.  **Sensor:** Modul Sensor Getaran (SW-420, 801S, atau SW-18010P) dengan output Analog (AO) & Digital (DO).

## Keterbatasan Hardware (PENTING!)
ESP32 Wrover CAM menggunakan hampir semua pin GPIO untuk Kamera dan PSRAM.
- **Pin ADC2 (WiFi Conflict):** GPIO 0, 2, 4, 12, 13, 14, 15, 25, 26, 27.
- **Pin ADC1 (Safe for WiFi):** GPIO 32, 33, 34, 35, 36, 39. (Sayangnya, pin ini sering dipakai kamera).

**Solusi yang digunakan di Skrip:**
Kami menggunakan pin yang biasanya "sedikit lebih aman" atau tersedia di header board Freenove.

## Wiring Diagram

| Sensor Getaran | Freenove Wrover Pin | Keterangan |
| :--- | :--- | :--- |
| **VCC** | **3.3V / 5V** | Sesuaikan spec sensor (biasanya 3.3V aman) |
| **GND** | **GND** | Ground |
| **DO (Digital)** | **GPIO 12** | Pin IO12. Output Digital (0/1). Digunakan untuk trigger realtime. |
| **AO (Analog)** | **GPIO 2** | Pin IO2. Output Analog. *Hanya bisa dibaca akurat jika WiFi dimatikan.* |

> **Catatan:** Jika Anda menggunakan **Freenove ESP32 Wrover Kit** (Bukan CAM), Anda bisa menggunakan **GPIO 34** atau **GPIO 35** untuk Analog agar bisa membaca sambil WiFi menyala. Jika menggunakan versi CAM, opsi sangat terbatas.

## Cara Kerja Skrip
1.  **Digital (Realtime):** Skrip memantau Pin 12 terus menerus. Jika sensor mendeteksi getaran (HIGH/RISING), flag `vibrationDetected` aktif.
2.  **Telemetry (1 Detik):** Setiap 1 detik, skrip mengirim status getaran ke server. Jika ada getaran, nilai dikirim `100`, jika tenang `0`.
3.  **Foto (30 Detik):** Mengirim foto ke server secara berkala untuk pemantauan visual.

## Setting Sensitivitas
Putar potensiometer (trimpot) biru pada modul sensor getaran untuk mengatur sensitivitas. Putar sampai lampu indikator di modul *hampir* menyala saat diam, agar sensitif terhadap getaran kecil.
