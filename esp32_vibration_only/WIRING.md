# Panduan Wiring Sensor Getar SW-18010P (Modul PCB) ke Freenove ESP32 Wrover CAM

Anda menggunakan sensor yang sudah terpasang di modul PCB (biasanya warna biru dengan potensiometer dan 3 pin). Ini adalah cara yang paling direkomendasikan karena lebih stabil dan sensitivitasnya bisa diatur.

### 1. Pin pada Modul Sensor
Modul sensor biasanya memiliki 4 pin:
*   **VCC** : Power Supply
*   **GND** : Ground
*   **DO**  : Digital Output (Mengeluarkan sinyal LOW saat ada getaran)
*   **AO**  : Analog Output (Mengeluarkan tegangan sesuai intensitas getaran)

### 2. Koneksi ke Freenove ESP32 Wrover CAM

| Pin Sensor | Pin ESP32 Wrover CAM | Catatan |
| :--- | :--- | :--- |
| **VCC** | **3.3V** | Jangan ke 5V jika tidak yakin, 3.3V lebih aman untuk ESP32. |
| **GND** | **GND** | Ground harus tersambung. |
| **DO** | **GPIO 13** | Pin ini ada di header samping board Freenove. |
| **AO** | **GPIO 34** | Pin Analog Input Only (biasanya dekat pin 35/39/VN/VP). |

> **PENTING:** Pastikan Anda menghubungkan ke **GPIO 13** (Digital) dan **GPIO 34** (Analog). GPIO 34 adalah pin khusus input (tidak bisa output), cocok untuk sensor analog.

### 3. Pengaturan Sensitivitas (Kalibrasi)
Di atas modul sensor terdapat **Potensiometer** (komponen kotak biru dengan baut obeng plus).

1.  Sambungkan kabel dan nyalakan ESP32.
2.  Lihat lampu LED indikator di modul sensor (biasanya ada 2: Power & Signal).
3.  Dalam keadaan **DIAM** (tidak ada getaran), putar potensiometer perlahan sampai **LED Signal MATI**.
4.  Ketuk sensor perlahan. **LED Signal harus MENYALA (kedip)** sesaat saat diketuk.
5.  Jika LED Signal menyala terus walau diam, putar ke arah sebaliknya sampai mati.
6.  Jika LED Signal susah menyala saat diketuk, putar ke arah sebaliknya agar lebih sensitif.

### 4. Upload Program
Gunakan skrip `esp32_vibration_only.ino` yang sudah dibuat sebelumnya. Skrip ini membaca pin GPIO 13.

### 5. Troubleshooting
*   **Data selalu 0?** -> Cek apakah kabel DO kendor, atau sensitivitas kurang (LED di sensor tidak pernah kedip).
*   **Data selalu tinggi (Alert terus)?** -> Sensitivitas terlalu tinggi (LED nyala terus), putar potensiometer untuk mengurangi.
*   **WiFi Error?** -> Pastikan antena ESP32 terpasang (jika pakai antena luar) karena Wrover CAM butuh sinyal kuat.
