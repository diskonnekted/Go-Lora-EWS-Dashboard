# ESP32 Longsor (GPS + Vibrasi + Tilt) SoftAP v3 (Auto-baud GPS)

## Wiring
- GPS NEO-6M: TX → RX ESP32, RX → TX ESP32 (opsional), GND → GND, VCC → 5V/3V3
- SW1801P: DO → GPIO27, VCC → 3V3, GND → GND
- SW-520D dual: DO1 → GPIO32, DO2 → GPIO33, VCC → 3V3, GND → GND

Rekomendasi pin GPS (aman dari konflik upload):
- RX ESP32 = GPIO25
- TX ESP32 = GPIO26

## Cara kerja auto-baud
Firmware mencoba baud GPS: 9600 → 38400 → 115200, bergilir sampai mendeteksi stream (byte masuk).

Indikator Serial:
- `gps_baud=...` menunjukkan baud yang sedang dipakai
- `gps_bytes_s=...` harus > 0 bila stream terbaca

## Tilt (latch)
Nilai tilt akan menahan nilai terakhir dan tidak kembali ke 0 saat sensor diam.

Serial debug:
- `tilt_raw` adalah hasil baca saat ini
- `tilt` adalah nilai latch (yang dikirim ke server)

Reset tilt latch:
- kirim `t` lewat Serial

## SoftAP
- SSID portal: ORION-LONGSOR
- IP portal: 192.168.8.8
- BOOT (GPIO0) tahan 3 detik: reset config + buka portal
- Serial:
  - p: buka portal
  - z: reset config + portal
  - a: reset auto-baud (mulai scan lagi)

