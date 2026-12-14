# EWS Banjir — Starter Vercel + Neon

Paket ini menyiapkan backend cloud untuk dashboard EWS Banjir yang sudah ada.

## Arsitektur

- Arduino UNO End Node membaca sensor dan mengirim paket CSV melalui LoRa.
- ESP32 Gateway menerima LoRa, menambahkan RSSI/SNR dan timestamp, lalu mengirim JSON melalui HTTPS POST ke Vercel.
- Vercel Function `api/data.js` menerima POST dari ESP32 dan menyediakan GET untuk dashboard.
- Neon PostgreSQL menyimpan seluruh riwayat pembacaan.
- Dashboard mengambil data dari `/api/data` pada domain Vercel yang sama.

## Struktur folder

```text
api/data.js                       # Satu Vercel Function: GET + POST
index.html                        # Dashboard, diarahkan ke /api/data
app.js
styles.css
LOGO.webp
database/schema.sql               # Jalankan sekali di Neon SQL Editor
firmware/end_node/sketch_dec6a.ino
firmware/gateway/esp32_gateway_vercel.ino
package.json
.env.example
```

## 1. Siapkan repository

1. Buat repository baru di GitHub.
2. Unggah isi folder ini ke repository tersebut. File dashboard sudah berada di root repository agar Vercel dapat menyajikannya sebagai situs statis.
3. Di Vercel pilih **Add New → Project**, lalu import repository GitHub itu.

Struktur teratas minimal harus seperti ini:

```text
api/data.js
index.html
app.js
styles.css
LOGO.webp
package.json
database/schema.sql
```

## 2. Buat database Neon dari Vercel

1. Buka project di Vercel.
2. Buka **Storage / Marketplace** lalu pilih integrasi **Neon**.
3. Buat database baru dengan paket Free.
4. Pastikan environment variable `DATABASE_URL` tersedia untuk Production (tambahkan juga Preview/Development bila diperlukan).
5. Buka Neon Console → SQL Editor.
6. Salin seluruh isi `database/schema.sql`, jalankan sekali, dan pastikan tabel `readings` terbentuk.

## 3. Tambahkan kunci perangkat

Di Vercel buka **Project → Settings → Environment Variables** dan tambahkan:

- Name: `DEVICE_API_KEY`
- Value: buat rahasia acak yang panjang, misalnya 32 karakter atau lebih.
- Environment: Production (dan Preview jika memang akan diuji di Preview).

Jangan menaruh `DEVICE_API_KEY` pada `app.js`, HTML, atau kode frontend. Kunci hanya dipakai ESP32 untuk POST dan disimpan di environment Vercel.

Setelah menambah atau mengubah environment variable, lakukan redeploy agar Function menerima nilai terbaru.

## 4. Deploy dan tes API

Setelah deploy, buka:

```text
https://NAMA-PROJECT.vercel.app/api/data?health=1
```

Hasil yang diharapkan:

```json
{"status":"ok","database":"connected"}
```

Kemudian buka:

```text
https://NAMA-PROJECT.vercel.app/api/data
```

Sebelum ada data, hasilnya berupa `hasData: false` dan `history: []`.

## 5. Hubungkan firmware ESP32

Buka `firmware/gateway/esp32_gateway_vercel.ino`, lalu ubah dua konstanta di bagian konfigurasi:

```cpp
const char *VERCEL_API_URL = "https://NAMA-PROJECT.vercel.app/api/data";
const char *DEVICE_API_KEY = "ISI_DENGAN_NILAI_DEVICE_API_KEY";
```

Nilai `DEVICE_API_KEY` harus sama persis dengan yang disimpan di Vercel. Upload firmware ini ke ESP32 Gateway.

Serial Monitor seharusnya menampilkan pesan seperti:

```text
[CLOUD] Data berhasil dikirim ke Vercel (HTTP 201).
```

Catatan keamanan: firmware ini memakai `client.setInsecure()` untuk mempermudah uji awal. HTTPS tetap mengenkripsi koneksi, tetapi sertifikat server tidak divalidasi. Untuk penggunaan lebih serius, ganti dengan `client.setCACert(root_ca)`.

Catatan reliabilitas: versi awal ini mengirim satu kali setiap menerima paket LoRa. Saat koneksi internet terputus, data yang gagal dikirim belum otomatis diantrekan dan dicoba ulang. Tambahkan antrean/retry setelah alur dasar berhasil diuji.

## 6. Dashboard

Di paket ini `app.js` sudah diarahkan ke URL relatif `/api/data`, sehingga tidak lagi membutuhkan IP lokal Gateway di browser. Interval polling diatur menjadi 15 detik agar pemakaian Function tetap terkendali. File `index.html` juga sudah diarahkan ke `LOGO.webp` sesuai nama aset yang tersedia.

## Endpoint

| Method | URL | Fungsi |
|---|---|---|
| GET | `/api/data` | Mengambil data terbaru dan 20 riwayat terakhir |
| GET | `/api/data?limit=50` | Mengambil maksimal 100 riwayat |
| GET | `/api/data?health=1` | Memeriksa koneksi database |
| POST | `/api/data` | Menerima JSON dari ESP32; wajib header `x-device-key` |

## Bentuk JSON dari Gateway

Endpoint sudah sesuai dengan JSON yang dibuat firmware Gateway saat ini, misalnya:

```json
{
  "seq": 1,
  "jarak_air_m": 0.745,
  "tinggi_air_m": 1.255,
  "jarak_air_cm": 74.5,
  "tinggi_air_cm": 125.5,
  "status": "WASPADA",
  "rssi": -91,
  "snr": 7.25,
  "timestamp": 0
}
```

Jika `timestamp` bernilai `0` karena NTP Gateway belum tersinkronisasi, backend menggunakan waktu server.

## Catatan kuota

Firmware End Node saat ini mengirim setiap 5 detik, sekitar 17.280 data per hari atau 518.400 data per 30 hari. Polling dashboard 15 detik menambah sekitar 172.800 Function request per dashboard per 30 hari. Vercel Hobby mencakup 1 juta Function invocation per bulan; jumlah tampilan dashboard yang banyak dapat menghabiskan kuota lebih cepat. Pantau Usage di Vercel.

Neon Free menyediakan 100 CU-hours per bulan dan 1 GB penyimpanan database per project pada saat dokumentasi harga diperiksa. Pantau penggunaan di Neon Console.

Paket ini adalah starter untuk prototipe akademik, bukan rancangan produksi kritis keselamatan. Sistem peringatan dini sungguhan memerlukan validasi sertifikat TLS, penyimpanan lokal saat internet putus, mekanisme retry/deduplication, pemantauan gateway offline, dan uji failover.
