# Manual Book — Orion EWS Dashboard (Go + ESP32/ESP8266)

Dokumen ini menjelaskan cara menggunakan, mengelola, dan melakukan deploy aplikasi EWS (Early Warning System) Orion untuk monitoring banjir & longsor.

## 1) Gambaran Umum

**Komponen utama**
- **Backend**: Aplikasi Go (Gin) yang menerima telemetry dan menyajikan API + halaman web.
- **Database**: SQLite (default) atau PostgreSQL.
- **Frontend**: HTML/CSS/JS (Leaflet + Chart.js) yang di-embed (compile-in) ke binary Go.
- **Device**: ESP32/ESP8266 mengirim telemetry via HTTP(S) POST.

**Halaman penting**
- `/` Map Dashboard (peta + status device)
- `/monitor` Monitor semua device (card + grafik)
- `/admin` Admin panel (registrasi device, edit lokasi, dsb) — Basic Auth
- `/logs` Log sensor (JSON/CSV, minimal 7 hari) — Basic Auth

Catatan: Karena halaman HTML di-embed, perubahan file HTML baru aktif setelah **rebuild binary Go** dan server direstart.

## 2) Akun & Keamanan

### 2.1 API Key (untuk device)
Semua request ke endpoint `/api/v1/telemetry` wajib mengirim header:
- `X-API-KEY: <API_KEY>`

Nilai API key diambil dari environment variable:
- `API_KEY` (default fallback: `YOUR_SECURE_KEY`)

### 2.2 Admin Basic Auth
Halaman admin dan logs memakai Basic Auth:
- Username: `ADMIN_USER` (default `admin`)
- Password: `ADMIN_PASS` (default `admin123`)

Rekomendasi: ubah `ADMIN_PASS` di server produksi.

## 3) Struktur Data Telemetry

### 3.1 Endpoint telemetry
- `POST /api/v1/telemetry` (protected API key)

Respons biasanya:
- `202 Accepted` dengan JSON `{"status":"queued","message":"Telemetry received"}`

Artinya request diterima dan penyimpanan DB dilakukan async (non-blocking). Jika data tidak muncul, cek log server untuk error insert DB.

### 3.2 Field telemetry yang didukung
Minimal:
- `device_id` (wajib)
- `lat`, `lon` (akan dioverride oleh koordinat dari tabel `devices` jika device terdaftar)
- `water_level`, `distance_cm`
- `vibration`, `tilt`
- `battery`, `soil_moisture`
- `relay_state`

GPS:
- `gps_lat`, `gps_lon`, `gps_sats`, `gps_hdop`, `gps_alt_m`, `gps_speed_kmh`, `gps_course_deg`, `gps_shift_m`

Lingkungan:
- `bmp_temp_c`, `bmp_pressure_hpa`, `bmp_alt_m`
- `light_lux`

### 3.3 Contoh payload telemetry

```json
{
  "device_id": "EWS-ORION-GPS-001",
  "lat": 0.0,
  "lon": 0.0,
  "water_level": 0.0,
  "distance_cm": 0.0,
  "vibration": 12,
  "tilt": 45,
  "battery": 98,
  "soil_moisture": 0,
  "relay_state": 0,
  "gps_lat": -7.388683,
  "gps_lon": 109.743191,
  "gps_sats": 10,
  "gps_hdop": 0.9
}
```

## 4) Cara Pakai (User)

### 4.1 Halaman Map Dashboard (`/`)
Fungsi utama:
- Melihat semua device pada peta.
- Popup device menampilkan ringkas nilai sensor.
- Pilih basemap (termasuk OSM) dan overlay layer (jika tersedia).

Kepatuhan OSM:
- Tile OSM memakai URL resmi `https://tile.openstreetmap.org/{z}/{x}/{y}.png`
- Attribution OSM ditampilkan.

### 4.2 Halaman Monitor (`/monitor`)
Fungsi utama:
- Semua device tampil sebagai card 2 kolom (full width).
- Tiap card bisa **fullscreen** (klik card atau tombol Fullscreen, keluar pakai Esc).
- Grafik time-series: Water / Vibration / Soil (sesuai desain monitor).
- Komponen GPS/BMP/Lux muncul dinamis sesuai data sensor.

Catatan: Jika GPS belum fix (satelit 0), GPS dapat tampil sebagai “waiting/no-fix” tergantung konfigurasi `sensor_types` dan data yang masuk.

## 5) Cara Pakai (Admin)

### 5.1 Halaman Admin (`/admin`)
Login Basic Auth diperlukan.

Fitur:
- Tambah device baru (device_id, name, village, sensor_types, description).
- Set lokasi device dengan klik peta.
- Edit/Remove device.

**Catatan penting**
- Monitor `/monitor` mengambil daftar device dari tabel `devices`. Jika device_id belum didaftarkan di admin, card device tidak akan muncul meskipun telemetry masuk.
- Untuk menampilkan GPS di monitor, pastikan `sensor_types` mengandung kata `Location` atau `GPS`.
  - Contoh: `Tilt, Location, Vibration`

### 5.2 Halaman Logs (`/logs`)
Login Basic Auth diperlukan.

Fitur:
- Menampilkan log sensor minimal 7 hari terakhir (default).
- Filter berdasarkan device.
- Download CSV untuk audit.

Endpoint log:
- JSON: `GET /api/v1/logs?days=7&device_id=<id>&limit=2000&offset=0`
- CSV: `GET /api/v1/logs.csv?days=7&device_id=<id>&limit=50000&offset=0`

## 6) Deploy di Server (Ubuntu + Nginx, tanpa sudo/pm2)

### 6.1 File yang harus diupload
Karena HTML di-embed, upload yang benar adalah:
- **Binary Go Linux** terbaru: `ews-app-linux-sqlite`
- Folder runtime bila berubah: `data/` dan `download/`

Jangan menimpa:
- `ews.db` kecuali Anda memang ingin mengganti database.

### 6.2 Build (di komputer lokal)
Di Windows PowerShell:

```powershell
cd d:\xampp\htdocs\esp32
go test ./...
$env:CGO_ENABLED="0"
$env:GOOS="linux"
$env:GOARCH="amd64"
go build -trimpath -ldflags "-s -w" -o ews-app-linux-sqlite .
```

### 6.3 Restart proses tanpa sudo
Contoh pola `nohup`:

```bash
pkill -f ews-app-linux-sqlite || true
chmod +x ./ews-app-linux-sqlite
export DB_DRIVER=sqlite
export DB_FILE=ews.db
export API_KEY=YOUR_SECURE_KEY
export PORT=3012
export GIN_MODE=release
nohup ./ews-app-linux-sqlite > app.log 2>&1 & echo $! > app.pid
tail -n 50 app.log
```

Validasi cepat dari server:
- `curl -i http://127.0.0.1:3012/logs`
  - Jika route ada, responsnya biasanya `401 Unauthorized` (karena Basic Auth), bukan 404.

## 7) Firmware ESP32/ESP8266

### 7.1 SoftAP (WiFiManager)
Firmware tertentu menyediakan portal konfigurasi:
- SSID portal umumnya: `ORION-LONGSOR` / `ORION-SIM`
- IP portal: `192.168.8.8`

Reset portal:
- Tahan BOOT (GPIO0) selama 3 detik, atau
- Perintah Serial tertentu (`p` buka portal, `z` reset config) tergantung firmware.

### 7.2 GPS tidak muncul (troubleshooting cepat)
Jika serial menunjukkan `gps_bytes_s=0`:
- ESP32 tidak menerima NMEA dari GPS (wiring/baud/power).
- Pastikan TX GPS -> RX ESP32 (pin RX yang dipakai firmware).

Jika `gps_bytes_s>0` tetapi `sats=0`:
- GPS hidup tapi belum fix (uji outdoor 1–5 menit).

### 7.3 Tilt SW-520D
Untuk beberapa modul tilt, output DO dapat “pulse” atau tidak stabil.
Firmware dapat menggunakan mode:
- sampling beberapa kali + latch nilai terakhir agar tidak kembali 0 saat diam.

## 8) Backup & Audit

### 8.1 Snapshot aplikasi
Rekomendasi snapshot:
- Backup binary sebelum overwrite (mis. `ews-app-linux-sqlite.bak-YYYYMMDD-HHMM`)
- Backup `ews.db` berkala (minimal harian) untuk audit 7 hari.

### 8.2 Export log untuk analisa
Gunakan `/logs` atau download CSV:
- `GET /api/v1/logs.csv?days=7&device_id=<id>&limit=50000&offset=0`

## 9) Daftar URL Cepat

- Dashboard: `/`
- Monitor: `/monitor`
- Admin: `/admin` (Basic Auth)
- Logs: `/logs` atau `/logs.html` (Basic Auth)
- Latest: `/api/v1/latest`
- Devices list: `/api/v1/devices`
- History per device: `/api/v1/history/<device_id>`

## Lampiran

- Manual setup semua jenis sensor: [EWS_SETUP_ALL_SENSORS.md](file:///d:/xampp/htdocs/esp32/EWS_SETUP_ALL_SENSORS.md)

