# ESP32 Longsor (GPS + Vibrasi + Tilt) SoftAP v3 (Auto-baud GPS)

## Wiring
- GPS NEO-6M: TX→GPIO16, RX→GPIO17, GND→GND, VCC→5V/3V3
- SW1801P: DO→GPIO27, VCC→3V3, GND→GND
- SW-520D dual: DO1→GPIO32, DO2→GPIO33, VCC→3V3, GND→GND

## Cara kerja auto-baud
Firmware akan mencoba baud GPS: 9600 → 38400 → 115200, bergilir sampai mendeteksi stream (byte masuk).

Indikator Serial:
- gps_baud=... menunjukkan baud yang sedang dipakai
- gps_bytes_s=... harus > 0 bila stream terbaca

## SoftAP
- SSID portal: ORION-LONGSOR
- IP portal: 192.168.8.8
- BOOT (GPIO0) tahan 3 detik: reset config + buka portal
- Serial:
  - p: buka portal
  - z: reset config + portal
  - a: reset auto-baud (mulai scan lagi)

