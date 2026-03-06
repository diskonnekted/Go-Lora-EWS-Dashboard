# Troubleshooting "404 Page Not Found"

Error `404 Page Not Found` pada aplikasi Go ini biasanya berarti aplikasi **tidak bisa menemukan file** `index.html` atau folder `data`.

## 1. Pastikan Struktur Folder Benar

Pastikan Anda berada di folder yang sama dengan file-file tersebut saat menjalankan aplikasi.

Struktur di server harus seperti ini:
```text
/home/u1234567/public_html/ews/
├── ews-app-linux-sqlite  (Aplikasi)
├── index.html            (File Dashboard)
├── admin.html            (File Admin)
├── data/                 (Folder)
│   ├── optimized/
│   │   ├── kontur-banjarnegara.geojson
│   │   └── ...
└── .htaccess
```

## 2. Cara Menjalankan yang Benar

Jangan jalankan aplikasi dari luar folder. Anda harus **masuk dulu** ke foldernya:

**SALAH:**
```bash
# Menjalankan dari home directory
./public_html/ews/ews-app-linux-sqlite
```
*(Aplikasi akan mencari index.html di home directory, bukan di public_html/ews)*

**BENAR:**
```bash
cd public_html/ews
export DB_DRIVER=sqlite
export DB_FILE=ews.db
export PORT=3012
export GIN_MODE=release

nohup ./ews-app-linux-sqlite > app.log 2>&1 &
```

## 3. Cek Permission File

Pastikan file bisa dibaca oleh aplikasi:
```bash
chmod 644 index.html admin.html
chmod 755 data
chmod 644 data/*.geojson
```

## 4. Test Manual

Coba akses file statis langsung via browser (jika .htaccess dimatikan sementara):
`http://ews.clasnet.my.id:3012/index.html`

Jika ini bisa dibuka tapi halaman utama (root) 404, berarti ada masalah di routing Go. (Saya sudah memperbaiki kode untuk menggunakan path relatif yang lebih aman, silakan upload ulang binary).
