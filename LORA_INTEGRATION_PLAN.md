# Rencana Integrasi LoRa untuk EWS Banjarnegara

Integrasi LoRa (Long Range) sangat ideal untuk EWS di daerah pegunungan seperti Banjarnegara yang mungkin minim sinyal seluler/WiFi.

## 1. Arsitektur Sistem (LoRa Star Topology)

```mermaid
graph TD
    S1[Sensor Node 1 (LoRa)] -->|915/433 MHz| GW[LoRa Gateway (ESP32 + WiFi)]
    S2[Sensor Node 2 (LoRa)] -->|915/433 MHz| GW
    S3[Sensor Node 3 (LoRa)] -->|915/433 MHz| GW
    GW -->|HTTPS/WiFi| SERVER[Server EWS (Dashboard)]
```

*   **Sensor Node**: Hanya mengirim data via gelombang radio LoRa (Hemat baterai, jangkauan 2-10 KM). Tidak perlu kartu SIM/WiFi.
*   **LoRa Gateway**: Satu alat pusat yang menerima data dari banyak sensor, lalu meneruskannya ke Server EWS via WiFi/Internet.

## 2. Kebutuhan Hardware

### A. Untuk Sensor Node (Pengirim)
1.  **Microcontroller**:
    *   **ESP32 LoRa (Heltec / TTGO)**: Pilihan terbaik, sudah built-in layar OLED dan modul LoRa SX1276/SX1262.
    *   *Atau* **Arduino Pro Mini + Modul RFM95W**: Lebih hemat daya (sleep mode < 10uA), cocok untuk baterai tahan lama.
2.  **Antena**: Antena eksternal 915MHz (Indonesia pakai frekuensi AS923 atau 915MHz) untuk jangkauan maksimal.

### B. Untuk Gateway (Penerima)
1.  **ESP32 LoRa (Heltec / TTGO)**: Berfungsi sebagai penerima sinyal radio sekaligus terkoneksi ke WiFi.

## 3. Library yang Diperlukan

Untuk pemrograman di Arduino IDE, gunakan library standar industri:

1.  **sandeepmistry/arduino-LoRa**: Library paling populer dan mudah digunakan untuk komunikasi *Point-to-Point* sederhana.
2.  **RadioHead**: Library alternatif yang lebih canggih (support mesh networking, reliable datagram), tapi lebih rumit.

**Rekomendasi**: Gunakan `sandeepmistry/arduino-LoRa` untuk tahap awal.

## 4. Konsep Data Packet
Karena LoRa memiliki bandwidth kecil, kirim data sepadat mungkin (byte array), bukan JSON string panjang.

**Contoh Struktur Paket (12 Bytes):**
*   `Byte 0`: Device ID (misal 0x01)
*   `Byte 1-4`: Water Level (Float)
*   `Byte 5-8`: Vibration (Float)
*   `Byte 9-12`: Tilt (Float)

## 5. Langkah Persiapan
1.  Beli 2 unit **ESP32 LoRa (TTGO T-Beam atau Heltec WiFi LoRa 32)**. Pastikan frekuensi **915 MHz** (standar Asia/Indo).
2.  Pelajari contoh coding `LoRaSender` dan `LoRaReceiver`.
3.  Modifikasi `LoRaReceiver` di Gateway agar saat terima data, langsung `HTTP POST` ke server EWS kita.

## 6. Keuntungan
*   **Jangkauan Luas**: Bisa tembus bukit/hutan hingga beberapa KM (Line of Sight).
*   **Hemat Biaya**: Hanya perlu 1 koneksi internet di Gateway, sensor lain "nebeng" kirim data gratis.
*   **Hemat Baterai**: Sensor node bisa bertahan berbulan-bulan dengan baterai 18650 jika menggunakan *Deep Sleep*.
