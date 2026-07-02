# ESP32 Simulator (Full Sensors) + SoftAP

Firmware ini mengirim simulasi data sensor lengkap ke server tanpa membutuhkan sensor fisik.

## Upload
- Board: ESP32 Dev Module
- Baud: 115200 (Serial Monitor)

## SoftAP Setup
- SSID: ORION-SIM
- IP portal: 192.168.8.8
- BOOT (GPIO0) tahan 3 detik: reset config + buka portal
- Serial:
  - p: buka portal
  - z: reset config + portal

## Simulasi
Data berubah otomatis setiap 2 detik.

Serial command:
- g: toggle GPS fix (aktif/nonaktif)
- h: set home GPS ke posisi saat ini
- 1: toggle alarm high water (distance turun)
- 2: toggle alarm vibration (vibration naik)
- 3: toggle alarm tilt (tilt naik)
- 4: toggle alarm storm (lux turun + hdop naik + sat turun)

## Field yang dikirim
- `water_level`, `distance_cm`, `vibration`, `tilt`, `battery`, `soil_moisture`, `relay_state`
- `gps_lat`, `gps_lon`, `gps_sats`, `gps_hdop`, `gps_alt_m`, `gps_speed_kmh`, `gps_course_deg`, `gps_shift_m`
- `bmp_temp_c`, `bmp_pressure_hpa`, `bmp_alt_m`
- `light_lux`

