# Deployment Guide for EWS Banjarnegara

Panduan ini menjelaskan cara mengupload dan menjalankan aplikasi EWS di server Linux (VPS) Anda (`ews.clasnet.my.id`).

## 1. Persiapan File (Lokal)

Saya telah menyiapkan file binary yang siap dijalankan di Linux (`ews-app-linux`) dan file service (`ews.service`).

Anda perlu mengupload file-file berikut ke server Anda (misalnya ke folder `/var/www/ews`):

1.  `ews-app-linux` (Binary aplikasi)
2.  `index.html` (Frontend Dashboard)
3.  `admin.html` (Frontend Admin)
4.  Folder `data/` (Berisi file GeoJSON yang **sudah dioptimasi**)
5.  `ews.service` (File konfigurasi systemd)

## 2. Setup Server (SSH ke Server)

Login ke server Anda via SSH:
```bash
ssh user@ews.clasnet.my.id
```

### A. Install PostgreSQL (Database)
Jika belum terinstall:
```bash
sudo apt update
sudo apt install postgresql postgresql-contrib
```

### B. Buat Database dan User
Masuk ke console Postgres:
```bash
sudo -u postgres psql
```

Jalankan perintah SQL berikut (ganti `password_rahasia` dengan password pilihan Anda):
```sql
CREATE DATABASE ews_db;
CREATE USER ews_user WITH ENCRYPTED PASSWORD 'password_rahasia';
GRANT ALL PRIVILEGES ON DATABASE ews_db TO ews_user;
\c ews_db
-- Paste isi file devices.sql di sini untuk membuat tabel devices --
CREATE TABLE IF NOT EXISTS devices (
    id SERIAL PRIMARY KEY,
    device_id VARCHAR(50) UNIQUE NOT NULL,
    name VARCHAR(100) NOT NULL,
    lat DOUBLE PRECISION NOT NULL,
    lon DOUBLE PRECISION NOT NULL,
    sensor_types VARCHAR(100),
    description TEXT,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
\q
```

### C. Setup Folder Aplikasi
```bash
# Buat folder
sudo mkdir -p /var/www/ews

# Upload file dari komputer lokal ke server (gunakan FileZilla atau SCP)
# Pastikan struktur folder seperti ini:
# /var/www/ews/
# ├── ews-app-linux
# ├── index.html
# ├── admin.html
# └── data/
#     └── optimized/
#         ├── kontur-banjarnegara.geojson
#         └── ... (file geojson lainnya)

# Beri izin eksekusi
sudo chmod +x /var/www/ews/ews-app-linux
```

## 3. Konfigurasi Service (Systemd)

Edit file `ews.service` sebelum diaktifkan. Sesuaikan password database dengan yang Anda buat tadi.

```bash
# Copy file service ke systemd
sudo cp /var/www/ews/ews.service /etc/systemd/system/

# Edit jika perlu (ganti password DB)
sudo nano /etc/systemd/system/ews.service
# Pastikan Environment="DB_PASSWORD=password_rahasia" sesuai

# Reload dan Jalankan Service
sudo systemctl daemon-reload
sudo systemctl enable ews
sudo systemctl start ews

# Cek Status
sudo systemctl status ews
```

## 4. Setup Nginx (Reverse Proxy)

Agar bisa diakses via `http://ews.clasnet.my.id` (port 80) tanpa mengetik port 9999.

Install Nginx:
```bash
sudo apt install nginx
```

Buat konfigurasi baru:
```bash
sudo nano /etc/nginx/sites-available/ews
```

Isi dengan:
```nginx
server {
    listen 80;
    server_name ews.clasnet.my.id;

    location / {
        proxy_pass http://localhost:9999;
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
    }
}
```

Aktifkan konfigurasi:
```bash
sudo ln -s /etc/nginx/sites-available/ews /etc/nginx/sites-enabled/
sudo nginx -t
sudo systemctl restart nginx
```

## Selesai!
Aplikasi Anda sekarang seharusnya bisa diakses di `http://ews.clasnet.my.id`.
