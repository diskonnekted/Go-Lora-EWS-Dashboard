# Panduan Update Server EWS

Karena kita baru saja melakukan perbaikan pada tampilan Dashboard, Anda perlu meng-upload file berikut ke server (hosting/VPS) Anda:

### 1. File Utama (Wajib)
*   [**index.html**](file:///d:/xampp/htdocs/esp32/index.html)
*   [**about.html**](file:///d:/xampp/htdocs/esp32/about.html)
*   [**ews-app-linux-sqlite**](file:///d:/xampp/htdocs/esp32/ews-app-linux-sqlite) (Binary Aplikasi Backend yang sudah diupdate)

### 2. Folder Tambahan (Wajib)
*   Folder **`download/`** (Upload folder ini beserta isinya ke server).
    *   Berisi file firmware .zip untuk sensor.

### 3. Cara Upload (via cPanel / File Manager)
1.  Login ke cPanel / FTP Server Anda.
2.  Masuk ke folder `public_html` (atau folder tempat aplikasi EWS berada).
3.  **Upload** file `index.html`, `about.html`, dan binary `ews-app-linux-sqlite`.
4.  **Upload** folder `download` (bisa di-zip dulu jadi `download.zip` lalu ekstrak di server).
5.  **Restart Aplikasi**:
    *   Masuk ke Terminal / SSH.
    *   Matikan proses lama: `pkill ews-app-linux`
    *   Jalankan ulang: `nohup ./ews-app-linux-sqlite > app.log 2>&1 &`

**Catatan Penting:**
Anda **HARUS** mengupload ulang file binary `ews-app-linux-sqlite` dan merestart aplikasi agar halaman `about.html` dan link download bisa diakses. Jika tidak, akan tetap muncul error 404.
