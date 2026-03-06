# Troubleshooting "502 Bad Gateway"

Error `502 Bad Gateway` berarti Nginx (server web) tidak bisa menghubungi aplikasi Go kita. Ini biasanya karena:
1.  Aplikasi **belum berjalan**.
2.  Aplikasi **crash** (mati mendadak).
3.  Aplikasi berjalan di **port yang salah**.

## Langkah 1: Cek Log Error (WAJIB)

Masuk ke SSH dan jalankan perintah ini untuk melihat kenapa aplikasi gagal start:

```bash
cd public_html/ews
cat app.log
```

Jika file `app.log` kosong atau tidak ada, coba jalankan aplikasi secara manual (tanpa `nohup`) untuk melihat error langsung di layar:

```bash
export DB_DRIVER=sqlite
export DB_FILE=ews.db
export PORT=3012
export GIN_MODE=release

./ews-app-linux-sqlite
```

**Kemungkinan Error & Solusinya:**

*   **`permission denied`**: Anda lupa `chmod +x ews-app-linux-sqlite`.
*   **`bind: address already in use`**: Port 3012 sedang dipakai. Coba ganti port lain, misal `export PORT=10000` lalu jalankan lagi.
*   **`panic: ...`**: Ada bug di kode atau database corrupt. Kirimkan pesan errornya ke saya.
*   **`GLIBC_... not found`**: Versi Linux server terlalu tua. (Saya sudah compile ulang dengan mode statis untuk mengatasi ini, coba upload file binary terbaru).

## Langkah 2: Pastikan Port Benar

Jika aplikasi jalan normal (muncul pesan `[GIN-debug] Listening and serving HTTP on :3012`), jangan tutup terminalnya.

Buka browser dan coba akses:
`http://ews.clasnet.my.id:3012`

Jika masih tidak bisa dibuka, berarti **Firewall Hosting** memblokir port 3012. Anda harus:
1.  Minta support hosting untuk membuka port 3012 (Inbound & Outbound).
2.  Atau coba port standar lain seperti 8080, 3000, 8000.

## Langkah 3: Setup via .htaccess (Alternatif Port Tertutup)

Jika hosting Anda mendukung `.htaccess` dan `mod_proxy` (biasanya di cPanel), pastikan file `.htaccess` di folder `public_html/ews` isinya benar:

```apache
DirectoryIndex disabled
RewriteEngine On
RewriteRule ^$ http://127.0.0.1:3012/ [P,L]
RewriteRule ^(.*)$ http://127.0.0.1:3012/$1 [P,L]
```

**Penting:** URL `http://127.0.0.1:3012` harus sesuai dengan PORT yang Anda set di aplikasi.
