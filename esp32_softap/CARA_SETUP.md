# Cara Menghubungkan ESP32 ke Server (Via SoftAP)

Fitur **SoftAP (Software Access Point)** memungkinkan Anda mengatur koneksi WiFi ESP32 tanpa perlu mengubah kode (coding ulang). Ini sangat berguna untuk pemasangan di lapangan.

### Langkah-langkah:

1.  **Nyalakan ESP32**
    *   Pastikan ESP32 sudah diflash dengan skrip `esp32_softap.ino`.
    *   Tunggu beberapa detik. Jika ESP32 belum pernah disetting atau gagal connect ke WiFi tersimpan, dia akan memancarkan WiFi sendiri.

2.  **Hubungkan HP/Laptop ke WiFi ESP32**
    *   Cari WiFi bernama: **`EWS-SETUP`**
    *   Password: *(Tidak ada / Open)* atau coba `password` jika diminta (tergantung library default, biasanya open).

3.  **Buka Halaman Konfigurasi**
    *   Biasanya HP akan otomatis membuka halaman "Sign in to network" (Captive Portal).
    *   Jika tidak muncul, buka browser (Chrome/Safari) dan ketik alamat IP:
        **`192.168.4.1`**

4.  **Isi Pengaturan**
    *   Klik **Configure WiFi**.
    *   Pilih nama WiFi (SSID) yang ingin digunakan (misal: WiFi Rumah/Kantor).
    *   Masukkan **Password WiFi** tersebut.
    *   Isi kolom tambahan:
        *   **Server URL**: `https://ews.clasnet.my.id/api/v1/telemetry` (Jangan diubah jika sudah benar)
        *   **API Key**: `YOUR_SECURE_KEY`
        *   **Device ID**: Masukkan ID unik, misal `MSS03-LANDSLIDE`

5.  **Simpan & Restart**
    *   Klik tombol **Save**.
    *   ESP32 akan menyimpan pengaturan dan restart otomatis.
    *   ESP32 akan mencoba connect ke WiFi yang Anda pilih tadi.

6.  **Verifikasi**
    *   Jika berhasil, WiFi `EWS-SETUP` akan hilang.
    *   Cek di **Serial Monitor** Arduino IDE (jika tercolok ke PC) untuk melihat status "Connected".
    *   Cek di **Website Monitor** (`https://ews.clasnet.my.id/monitor`) apakah data sudah masuk.

### Troubleshooting:

*   **Ingin Reset Setting?**
    *   Jika Anda salah memasukkan password WiFi atau ingin memindahkannya ke lokasi baru:
    *   Tekan dan **TAHAN tombol BOOT** (GPIO 0) pada ESP32 selama 5 detik saat menyala.
    *   Atau tekan tombol Reset (EN) sekali jika kode memiliki logika reset saat boot tertentu.
    *   ESP32 akan menghapus settingan lama dan memancarkan WiFi `EWS-SETUP` lagi.

*   **Tidak Bisa Connect ke Server?**
    *   Pastikan WiFi yang digunakan memiliki koneksi internet.
    *   Pastikan Server URL diawali dengan `https://` (bukan http).
