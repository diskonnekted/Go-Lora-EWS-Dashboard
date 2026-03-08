/*
 * ORION SENSOR FIRMWARE (ESP32 DevKit V1)
 * =======================================
 * Features:
 * 1. Water Level Monitoring (HC-SR04)
 * 2. Soil Moisture Monitoring (Analog Sensor)
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

// ==========================================
// 1. CONFIGURATION
// ==========================================

// --- WiFi Settings ---
const char* ssid     = "BARU";
const char* password = "12345678";

// --- Server Settings ---
const char* serverUrl = "https://ews.clasnet.my.id/api/v1/telemetry";
const char* apiKey    = "YOUR_SECURE_KEY";
const char* deviceId  = "ORION_SOIL_01"; // Ganti ID Device di sini

// --- Pin Definitions ---
// HC-SR04
#define TRIG_PIN  5   // D5
#define ECHO_PIN  18  // D18

// Soil Moisture
// Gunakan pin Analog yang aman (ADC1) agar tidak konflik dengan WiFi
// Pilihan: GPIO 32, 33, 34, 35, 36 (VP), 39 (VN)
#define SOIL_PIN  34  // Analog Input (ADC1_CH6)

// --- Calibration ---
const int SENSOR_HEIGHT_CM = 1000; // Tinggi sensor ultrasonic dari dasar (cm)
// Kalibrasi Soil Moisture (Sesuaikan dengan pembacaan serial monitor)
const int SOIL_DRY = 4095; // Nilai saat kering (di udara)
const int SOIL_WET = 1500; // Nilai saat basah (di air)

// Variables
float waterLevel = 0;
int soilRaw = 0;
int soilPercent = 0;

void setup() {
  Serial.begin(115200);

  // --- Init Pins ---
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(SOIL_PIN, INPUT);

  // --- Init WiFi ---
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
}

void loop() {
  // 1. Read HC-SR04 (Water Level)
  digitalWrite(TRIG_PIN, LOW); delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  
  long duration = pulseIn(ECHO_PIN, HIGH);
  float distance = duration * 0.034 / 2;
  
  waterLevel = SENSOR_HEIGHT_CM - distance;
  if (waterLevel < 0) waterLevel = 0;

  // 2. Read Soil Moisture
  soilRaw = analogRead(SOIL_PIN);
  
  // Convert to Percentage (Map inverted: High value = Dry, Low value = Wet)
  soilPercent = map(soilRaw, SOIL_DRY, SOIL_WET, 0, 100);
  
  // Clamp percentage 0-100
  if (soilPercent < 0) soilPercent = 0;
  if (soilPercent > 100) soilPercent = 100;

  // Debug Print
  Serial.print("Dist: "); Serial.print(distance);
  Serial.print("cm | WaterLvl: "); Serial.print(waterLevel);
  Serial.print(" | Soil Raw: "); Serial.print(soilRaw);
  Serial.print(" | Soil %: "); Serial.println(soilPercent);

  // 3. Send to Server
  if (WiFi.status() == WL_CONNECTED) {
    WiFiClientSecure client;
    client.setInsecure(); // Skip SSL Validation
    HTTPClient http;

    StaticJsonDocument<200> doc;
    doc["device_id"] = deviceId;
    doc["water_level"] = waterLevel;
    doc["soil_moisture"] = soilPercent; // Kirim persentase
    doc["soil_raw"] = soilRaw;          // Kirim nilai mentah (opsional, bisa disimpan di field lain jika perlu)
    doc["battery"] = 100;
    
    // Kirim koordinat 0 agar server pakai data dari DB
    doc["lat"] = 0.0;
    doc["lon"] = 0.0;

    String requestBody;
    serializeJson(doc, requestBody);

    if (http.begin(client, serverUrl)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);
      
      int httpCode = http.POST(requestBody);
      if (httpCode > 0) {
        Serial.printf("Sent OK (%d)\n", httpCode);
      } else {
        Serial.printf("Send Failed: %s\n", http.errorToString(httpCode).c_str());
      }
      http.end();
    }
  } else {
    Serial.println("WiFi Disconnected. Reconnecting...");
    WiFi.reconnect();
  }

  delay(5000); // Kirim setiap 5 detik
}
