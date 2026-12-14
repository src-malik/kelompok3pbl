#include <SPI.h>
#include <LoRa.h>

// ==========================================
// 1. KONFIGURASI PIN SESUAI REVISI END NODE
// ==========================================
// SPI Otomatis Uno: MOSI = 11, MISO = 12, SCK = 13
#define LORA_SS    10     // NSS ke pin 10
#define LORA_RST   8      // RST ke pin 8
#define LORA_DIO0  9      // DIO0 ke pin 9
#define LORA_FREQ  433E6  // Frekuensi 433 MHz

// Jalur Sensor Ultrasonik Waterproof SR04M-2
#define TRIG_PIN   3      // Tersambung ke pin RX pada modul SR04M-2
#define ECHO_PIN   4      // Tersambung ke pin TX pada modul SR04M-2

// ==========================================
// 2. KALIBRASI TINGGI SENSOR & AMBANG BATAS (METER)
// ==========================================
const float TINGGI_SENSOR_DARI_DASAR_M = 2.000;
const float BATAS_WASPADA_M = 1.000;  // >= 1.00 m masuk WASPADA
const float BATAS_BAHAYA_M  = 1.500;  // >= 1.50 m masuk BAHAYA

const unsigned long INTERVAL_KIRIM_MS = 5000;
unsigned long lastSendTime = 0;

void setup() {
  Serial.begin(9600);
  while (!Serial);

  Serial.println(F("=== INISIALISASI END NODE EWS BANJIR (ARDUINO UNO) ==="));

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  digitalWrite(TRIG_PIN, LOW);

  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);

  if (!LoRa.begin(LORA_FREQ)) {
    Serial.println(F("[ERROR] Gagal memulai LoRa Ra-02! Cek kabel SPI, Converter & 3.3V."));
    while (true);
  }

  // Samakan parameter radio & CRC dengan ESP32 Gateway
  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.setSyncWord(0x12);
  LoRa.enableCrc();
  LoRa.setTxPower(17);

  Serial.println(F("[OK] LoRa Ra-02 & Sensor SR04M-2 Siap Beroperasi!"));
}

void loop() {
  unsigned long currentMillis = millis();

  if (currentMillis - lastSendTime >= INTERVAL_KIRIM_MS) {
    lastSendTime = currentMillis;

    float jarak_m = bacaJarakMeterStabil();

    if (jarak_m <= 0.0) {
      Serial.println(F("[WARN] Sensor SR04M-2 tidak merespons / di luar jangkauan!"));
      return;
    }

    float tinggi_m = TINGGI_SENSOR_DARI_DASAR_M - jarak_m;
    if (tinggi_m < 0.0) {
      tinggi_m = 0.0;
    }

    String status = "AMAN";
    if (tinggi_m >= BATAS_BAHAYA_M) {
      status = "BAHAYA";
    } else if (tinggi_m >= BATAS_WASPADA_M) {
      status = "WASPADA";
    }

    String payload = String(jarak_m, 3) + "," + String(tinggi_m, 3) + "," + status;

    Serial.print(F("[KIRIM LORA] "));
    Serial.println(payload);

    LoRa.beginPacket();
    LoRa.print(payload);
    LoRa.endPacket();
  }
}

float bacaSatuSampelMeter() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(5);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(15);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 35000);
  if (duration == 0) {
    return -1.0;
  }

  float distance_cm = (duration * 0.0343) / 2.0;
  return distance_cm / 100.0;
}

float bacaJarakMeterStabil() {
  const int JUMLAH_SAMPEL = 5;
  float sampel[JUMLAH_SAMPEL];
  int validCount = 0;

  for (int i = 0; i < JUMLAH_SAMPEL; i++) {
    float val = bacaSatuSampelMeter();
    if (val > 0.15 && val < 5.00) {
      sampel[validCount] = val;
      validCount++;
    }
    delay(60);
  }

  if (validCount == 0) {
    return -1.0;
  }

  for (int i = 0; i < validCount - 1; i++) {
    for (int j = 0; j < validCount - i - 1; j++) {
      if (sampel[j] > sampel[j + 1]) {
        float temp = sampel[j];
        sampel[j] = sampel[j + 1];
        sampel[j + 1] = temp;
      }
    }
  }

  return sampel[validCount / 2];
}