# Deployment Guide (User-Space / Tanpa Root)

Jika Anda menggunakan Shared Hosting atau VPS di mana Anda tidak memiliki akses `root` (tidak bisa `sudo`), ikuti panduan ini. Kita akan menggunakan **SQLite** sebagai database agar tidak perlu menginstall PostgreSQL.

## 1. Persiapan File (Lokal)

Upload file-file berikut ke folder hosting Anda (misalnya: `/home/u1234567/public_html/ews`):

1.  `ews-app-linux-sqlite` (Binary aplikasi khusus SQLite)
2.  `index.html`
3.  `admin.html`
4.  Folder `data/` (Berisi GeoJSON)

**Catatan:** Tidak perlu upload `ews.service` jika Anda tidak punya akses ke `/etc/systemd/system`.

## 2. Menjalankan Aplikasi

Login via SSH ke akun hosting Anda:
```bash
ssh u1234567@ews.clasnet.my.id
```

Masuk ke folder aplikasi:
```bash
cd public_html/ews
chmod +x ews-app-linux-sqlite
```

Jalankan aplikasi di background (gunakan `nohup` agar tetap jalan saat SSH disconnect):

```bash
# Set environment variable untuk menggunakan SQLite
export DB_DRIVER=sqlite
export DB_FILE=ews.db
export PORT=3012
export GIN_MODE=release

# Jalankan
nohup ./ews-app-linux-sqlite > app.log 2>&1 &
```

Cek apakah sudah jalan:
```bash
tail -f app.log
```
Anda akan melihat pesan: `Using SQLite database: ews.db`.

## 3. Setup Akses Web (Tanpa Nginx Root)

Jika Anda tidak bisa setting Nginx (reverse proxy), Anda punya dua opsi:

### Opsi A: Menggunakan .htaccess (Jika server menggunakan Apache/LiteSpeed)
Buat file `.htaccess` di folder `public_html/ews`:

```apache
DirectoryIndex disabled
RewriteEngine On
RewriteRule ^$ http://127.0.0.1:3012/ [P,L]
RewriteRule ^(.*)$ http://127.0.0.1:3012/$1 [P,L]
```
*(Catatan: Ini memerlukan modul mod_proxy aktif di hosting Anda. Tanyakan support hosting jika gagal).*

### Opsi B: Akses Langsung Port
Jika firewall hosting mengizinkan, Anda bisa akses langsung:
`http://ews.clasnet.my.id:3012`

## 4. Troubleshooting

-   **Database Error**: Pastikan folder `ews` memiliki izin tulis (`chmod 755 .`) karena SQLite perlu membuat file `ews.db`.
-   **Port In Use**: Jika port 9999 terpakai, ganti `export PORT=10000` dan coba lagi.

---

### Perintah Berguna

**Matikan Aplikasi:**
```bash
pkill ews-app-linux
```

**Lihat Log:**
```bash
tail -n 50 app.log
```
