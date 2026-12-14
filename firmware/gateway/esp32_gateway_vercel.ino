#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LoRa.h>
#include <SPI.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

// ==========================================
// 1. KONFIGURASI WI-FI & SERVER LOKAL
// ==========================================
const char *WIFI_SSID = "dp";
const char *WIFI_PASSWORD = "12345678";

WebServer server(80);

// Konfigurasi backend cloud Vercel.
// Ganti URL dan API key setelah project Vercel dibuat.
const char *VERCEL_API_URL = "https://GANTI-NAMA-PROJECT.vercel.app/api/data";
const char *DEVICE_API_KEY = "GANTI_DENGAN_DEVICE_API_KEY";

// ==========================================
// 2. KONFIGURASI PIN SPI LORA RA-02 (ESP32)
// ==========================================
#define LORA_SCK 18
#define LORA_MISO 19
#define LORA_MOSI 22
#define LORA_SS 5
#define LORA_RST 14
#define LORA_DIO0 26
#define LORA_FREQ 433E6 // Frekuensi 433 MHz

// Konfigurasi NTP untuk Timestamp Epoch (WIB = GMT+7)
const char *ntpServer = "pool.ntp.org";
const long gmtOffset_sec = 7 * 3600;
const int daylightOffset_sec = 0;

// ==========================================
// 3. PENYIMPANAN DATA TERBARU & RIWAYAT (RAM)
// ==========================================
struct Reading {
  unsigned long seq;
  float jarak_m;
  float tinggi_m;
  float jarak_cm;
  float tinggi_cm;
  String status;
  int rssi;
  float snr;
  long timestamp;
  unsigned long receivedAtMs;
};

const int HISTORY_CAPACITY = 20;
Reading historyBuffer[HISTORY_CAPACITY];
int historyCount = 0;
int historyHead = 0;
unsigned long packetSeq = 0;
unsigned long lastWiFiRetryMs = 0;

void setup() {
  Serial.begin(115200);
  delay(200);

  Serial.println("\n=== INISIALISASI GATEWAY EWS BANJIR (ESP32 + LORA) ===");

  // 1. Hubungkan ke Wi-Fi
  connectWiFi();

  // 2. Sinkronisasi Waktu NTP
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);

  // 3. Inisialisasi Modul LoRa Ra-02
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_SS);
  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);

  if (!LoRa.begin(LORA_FREQ)) {
    Serial.println(
        "[ERROR] Gagal memulai modul LoRa Ra-02! Cek kabel SPI & 3.3V.");
    while (true) {
      delay(1000);
    }
  }

  // Samakan parameter radio dengan End Node + aktifkan CRC anti-noise
  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.setSyncWord(0x12);
  LoRa.enableCrc();

  // 4. Jalankan HTTP API Server Lokal di ESP32
  setupHttpServer();

  Serial.println("[OK] LoRa Ra-02 433 MHz Siap Menerima Data dari End Node...");
}

void loop() {
  server.handleClient();

  if (WiFi.status() != WL_CONNECTED && millis() - lastWiFiRetryMs >= 10000) {
    lastWiFiRetryMs = millis();
    connectWiFi();
  }

  int packetSize = LoRa.parsePacket();
  if (packetSize) {
    String incomingData = "";
    while (LoRa.available()) {
      incomingData += (char)LoRa.read();
    }
    incomingData.trim();

    // Abaikan paket kosong / noise lantai dasar (-164 dBm)
    if (incomingData.length() == 0) {
      return;
    }

    int rssi = LoRa.packetRssi();
    float snr = LoRa.packetSnr();

    Serial.println("\n----------------------------------------");
    Serial.print("[LORA MASUK] Payload Mentah: ");
    Serial.println(incomingData);
    Serial.printf("[SINYAL] RSSI: %d dBm | SNR: %.2f dB\n", rssi, snr);

    processIncomingPacket(incomingData, rssi, snr);
  }
}

void connectWiFi() {
  Serial.print("Menghubungkan ke Wi-Fi: ");
  Serial.println(WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  int retry = 0;
  while (WiFi.status() != WL_CONNECTED && retry < 30) {
    delay(500);
    Serial.print(".");
    retry++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n[OK] Wi-Fi Terhubung!");
    Serial.print("IP Address Gateway: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\n[WARN] Gagal terhubung ke Wi-Fi, akan dicoba ulang...");
  }
}

void sendCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.sendHeader("Access-Control-Allow-Private-Network", "true");
  server.sendHeader("Cache-Control", "no-store");
}

void handleOptions() {
  sendCorsHeaders();
  server.send(204);
}

String readingToJson(const Reading &r, unsigned long nowMs) {
  StaticJsonDocument<384> doc;
  doc["seq"] = r.seq;
  doc["jarak_air_m"] = serialized(String(r.jarak_m, 3));
  doc["tinggi_air_m"] = serialized(String(r.tinggi_m, 3));
  doc["jarak_air_cm"] = serialized(String(r.jarak_cm, 1));
  doc["tinggi_air_cm"] = serialized(String(r.tinggi_cm, 1));
  doc["status"] = r.status;
  doc["rssi"] = r.rssi;
  doc["snr"] = serialized(String(r.snr, 2));
  doc["timestamp"] = r.timestamp;
  doc["age_ms"] = (unsigned long)(nowMs - r.receivedAtMs);

  String out;
  serializeJson(doc, out);
  return out;
}

void handleRoot() {
  sendCorsHeaders();
  String json =
      "{\"status\":\"ok\",\"device\":\"EWS Banjir Gateway ESP32\",\"ip\":\"" +
      WiFi.localIP().toString() +
      "\",\"hasData\":" + (historyCount > 0 ? "true" : "false") +
      ",\"endpoints\":[\"/api/data\",\"/api/latest\"]}";
  server.send(200, "application/json", json);
}

void handleLatest() {
  sendCorsHeaders();
  if (historyCount == 0) {
    server.send(200, "application/json", "{\"hasData\":false}");
    return;
  }
  int latestIdx = (historyHead - 1 + HISTORY_CAPACITY) % HISTORY_CAPACITY;
  unsigned long nowMs = millis();
  String body = "{\"hasData\":true,\"latest\":" +
                readingToJson(historyBuffer[latestIdx], nowMs) + "}";
  server.send(200, "application/json", body);
}

void handleData() {
  sendCorsHeaders();
  unsigned long nowMs = millis();
  String json;
  json.reserve(4096);

  json += "{\"hasData\":";
  json += (historyCount > 0 ? "true" : "false");
  json += ",\"ip\":\"";
  json += WiFi.localIP().toString();
  json += "\",\"uptime_s\":";
  json += String(nowMs / 1000);

  if (historyCount > 0) {
    int latestIdx = (historyHead - 1 + HISTORY_CAPACITY) % HISTORY_CAPACITY;
    json += ",\"latest\":";
    json += readingToJson(historyBuffer[latestIdx], nowMs);
    json += ",\"history\":[";

    int startIdx =
        (historyHead - historyCount + HISTORY_CAPACITY) % HISTORY_CAPACITY;
    for (int i = 0; i < historyCount; i++) {
      if (i > 0)
        json += ",";
      int idx = (startIdx + i) % HISTORY_CAPACITY;
      json += readingToJson(historyBuffer[idx], nowMs);
    }
    json += "]";
  } else {
    json += ",\"latest\":null,\"history\":[]";
  }

  json += "}";
  server.send(200, "application/json", json);
}

void setupHttpServer() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/", HTTP_OPTIONS, handleOptions);
  server.on("/api/latest", HTTP_GET, handleLatest);
  server.on("/api/latest", HTTP_OPTIONS, handleOptions);
  server.on("/api/data", HTTP_GET, handleData);
  server.on("/api/data", HTTP_OPTIONS, handleOptions);

  server.onNotFound([]() {
    if (server.method() == HTTP_OPTIONS) {
      handleOptions();
    } else {
      sendCorsHeaders();
      server.send(404, "application/json", "{\"error\":\"Not found\"}");
    }
  });

  server.begin();
  Serial.print("[OK] HTTP Server lokal aktif di http://");
  Serial.println(WiFi.localIP());
}

void processIncomingPacket(String rawPayload, int rssi, float snr) {
  int firstComma = rawPayload.indexOf(',');
  int secondComma = rawPayload.indexOf(',', firstComma + 1);

  if (firstComma == -1 || secondComma == -1) {
    Serial.println("[WARN] Format payload LoRa tidak sesuai! Paket diabaikan.");
    return;
  }

  float jarak_m = rawPayload.substring(0, firstComma).toFloat();
  float tinggi_m = rawPayload.substring(firstComma + 1, secondComma).toFloat();
  float jarak_cm = jarak_m * 100.0f;
  float tinggi_cm = tinggi_m * 100.0f;

  String status = rawPayload.substring(secondComma + 1);
  status.trim();
  status.toUpperCase();
  if (status != "AMAN" && status != "WASPADA" && status != "BAHAYA") {
    status = (tinggi_cm >= 150.0f)   ? "BAHAYA"
             : (tinggi_cm >= 100.0f) ? "WASPADA"
                                     : "AMAN";
  }

  time_t now;
  time(&now);
  long validTimestamp = (now >= 1700000000) ? (long)now : 0;

  Reading r;
  r.seq = ++packetSeq;
  r.jarak_m = jarak_m;
  r.tinggi_m = tinggi_m;
  r.jarak_cm = jarak_cm;
  r.tinggi_cm = tinggi_cm;
  r.status = status;
  r.rssi = rssi;
  r.snr = snr;
  r.timestamp = validTimestamp;
  r.receivedAtMs = millis();

  historyBuffer[historyHead] = r;
  historyHead = (historyHead + 1) % HISTORY_CAPACITY;
  if (historyCount < HISTORY_CAPACITY) {
    historyCount++;
  }

  String jsonString = readingToJson(r, millis());
  Serial.print("[JSON] ");
  Serial.println(jsonString);

  sendCloudReading(jsonString);
}

void sendCloudReading(const String &payload) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[CLOUD] Wi-Fi belum terhubung; data ini belum terkirim ke cloud.");
    return;
  }

  if (String(VERCEL_API_URL).indexOf("GANTI-NAMA-PROJECT") >= 0 ||
      String(DEVICE_API_KEY).indexOf("GANTI_") >= 0) {
    Serial.println("[CLOUD] Isi VERCEL_API_URL dan DEVICE_API_KEY terlebih dahulu.");
    return;
  }

  WiFiClientSecure client;
  // Untuk uji prototipe: HTTPS terenkripsi, tetapi sertifikat server belum divalidasi.
  // Untuk penggunaan jangka panjang, ganti dengan client.setCACert(root_ca).
  client.setInsecure();

  HTTPClient http;
  http.setConnectTimeout(4000);
  http.setTimeout(4000);

  if (!http.begin(client, VERCEL_API_URL)) {
    Serial.println("[CLOUD] Gagal membuka koneksi HTTPS ke Vercel.");
    return;
  }

  http.addHeader("Content-Type", "application/json");
  http.addHeader("x-device-key", DEVICE_API_KEY);
  int httpCode = http.POST(payload);

  if (httpCode >= 200 && httpCode < 300) {
    Serial.printf("[CLOUD] Data berhasil dikirim ke Vercel (HTTP %d).\n", httpCode);
  } else if (httpCode > 0) {
    Serial.printf("[CLOUD] Vercel menolak data (HTTP %d): %s\n", httpCode,
                  http.getString().c_str());
  } else {
    Serial.printf("[CLOUD] Gagal mengirim: %s\n", http.errorToString(httpCode).c_str());
  }

  http.end();
}