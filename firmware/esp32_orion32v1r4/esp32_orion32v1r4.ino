#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

// ==========================================
// CONFIGURATION (Device: ORION32V1R4)
// ==========================================

// 1. WiFi Credentials
const char* ssid = "BARU";
const char* password = "12345678";

// 2. Server Settings
const char* serverUrl = "https://ews.clasnet.my.id/api/v1/telemetry";
const char* apiKey = "YOUR_SECURE_KEY"; // Harus sama dengan di main.go

// 3. Device Info
const char* deviceId = "ORION32V1R4";

// 4. Pin Definitions (HC-SR04)
const int TRIG_PIN = 5;  // D5
const int ECHO_PIN = 18; // D18

// 5. Sensor Configuration
// Tinggi sensor dari dasar sungai/tanah (dalam cm)
// Digunakan untuk menghitung Water Level = Tinggi Sensor - Jarak Terukur
const int SENSOR_HEIGHT_CM = 1000; 

// Variables
long duration;
float distanceCm;
float waterLevel;

void setup() {
  Serial.begin(115200);
  
  // Initialize Pins
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  // WiFi Connection
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("");
  Serial.println("WiFi connected");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
}

void loop() {
  // 1. Read Distance from HC-SR04
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  
  duration = pulseIn(ECHO_PIN, HIGH);
  
  // Calculate distance in cm
  distanceCm = duration * 0.034 / 2;
  
  // Calculate Water Level (invert logic)
  // Semakin kecil jarak (air naik), semakin tinggi level air
  waterLevel = SENSOR_HEIGHT_CM - distanceCm;
  if (waterLevel < 0) waterLevel = 0; // Prevent negative values

  Serial.print("Distance: ");
  Serial.print(distanceCm);
  Serial.print(" cm | Water Level: ");
  Serial.println(waterLevel);

  // 2. Send Data to Server
  if (WiFi.status() == WL_CONNECTED) {
    WiFiClientSecure client;
    client.setInsecure(); // Skip certificate validation
    
    HTTPClient http;
    
    // Create JSON Payload
    // Format harus sesuai dengan TelemetryData di main.go
    StaticJsonDocument<200> doc;
    doc["device_id"] = deviceId;
    doc["water_level"] = waterLevel;
    doc["vibration"] = 0; // Tidak ada sensor getaran
    doc["tilt"] = 0;      // Tidak ada sensor kemiringan
    doc["battery"] = 100; // Power langsung (anggap 100%)
    
    // Optional: Kirim koordinat 0 agar server menggunakan data dari database
    doc["lat"] = 0.0;
    doc["lon"] = 0.0;

    String requestBody;
    serializeJson(doc, requestBody);

    // Send POST Request
    if (http.begin(client, serverUrl)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);

      int httpResponseCode = http.POST(requestBody);

      if (httpResponseCode > 0) {
        String response = http.getString();
        Serial.print("Server Response: ");
        Serial.println(httpResponseCode);
        Serial.println(response);
      } else {
        Serial.print("Error sending POST: ");
        Serial.println(httpResponseCode);
      }
      http.end();
    } else {
      Serial.println("Unable to connect to server");
    }
  } else {
    Serial.println("WiFi Disconnected");
    WiFi.reconnect();
  }

  // Interval pengiriman (5 detik)
  delay(5000);
}
