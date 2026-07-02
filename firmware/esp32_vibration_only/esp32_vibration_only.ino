/*
  ESP32 Vibration Sensor Only (SW-18010P)
  Board: Freenove ESP32 Wrover CAM (or standard ESP32 Dev Module)
  
  Sensor: SW-18010P (High Sensitivity Vibration Switch)
  Type: Digital (ON/OFF) - Not Analog
  
  Logic:
  - Detects vibration pulses.
  - Counts pulses within a time window (e.g., 100ms) to determine intensity.
  - Sends alert to server if threshold exceeded.
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

// --- Configuration ---
const char* ssid = "BARU";
const char* password = "12345678";

// Server Configuration
const char* serverUrl = "https://ews.clasnet.my.id/api/v1/telemetry"; 
const char* apiKey = "YOUR_SECURE_KEY";
const char* deviceId = "MSS04-VIB"; // Unique ID for this device

// Pin Definitions for Freenove ESP32 Wrover CAM
// DO (Digital Out) -> GPIO 13 (Available on most Wrover layouts)
// AO (Analog Out) -> GPIO 34 (Input Only, Analog capable)
const int vibPinD = 13; 
const int vibPinA = 34; // Analog pin for more precise intensity

// Thresholds
const int VIB_THRESHOLD_ANALOG = 2000; // Adjust based on sensitivity (0-4095)

// Variables
int batteryLevel = 100;
unsigned long lastSendTime = 0;

void setup() {
  Serial.begin(115200);

  // Initialize Pins
  pinMode(vibPinD, INPUT_PULLUP); // Digital Pulse
  pinMode(vibPinA, INPUT);        // Analog Intensity

  // WiFi Connection
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected to WiFi");
}

void loop() {
  // 1. Read Vibration (Hybrid Method)
  // We can use Analog reading for intensity directly
  
  // Read Analog value (0-4095 on ESP32)
  // The module's AO outputs voltage proportional to vibration intensity (or sensitivity setting)
  int analogVal = analogRead(vibPinA);
  
  // Also check digital for quick triggers
  int digitalVal = digitalRead(vibPinD);

  // Use Analog value as primary intensity indicator
  // Map 0-4095 to 0-1024 for backend compatibility if needed, or send raw
  // Assuming higher analog value = higher vibration (depends on module logic, sometimes inverted)
  // Usually AO follows the potentiometer offset. Let's send raw first to calibrate.
  int vibrationIntensity = map(analogVal, 0, 4095, 0, 1024);

  // Debug
  // Serial.printf("A: %d, D: %d\n", analogVal, digitalVal);

  // 2. Alert Logic
  bool isAlert = false;
  
  // Trigger if Analog exceeds threshold OR Digital goes LOW (active)
  if (analogVal > VIB_THRESHOLD_ANALOG || digitalVal == LOW) {
     isAlert = true;
     Serial.printf("VIBRATION! A:%d D:%d\n", analogVal, digitalVal);
  }

  // 3. Send Data (Periodic Heartbeat OR Immediate Alert)
  if (isAlert || (millis() - lastSendTime > 10000)) { 
    sendTelemetry(vibrationIntensity);
    lastSendTime = millis();
    // Debounce to prevent flooding
    if(isAlert) delay(1000); 
  }
  
  delay(100);
}

void sendTelemetry(int vibValue) {
  if(WiFi.status() == WL_CONNECTED){
    WiFiClientSecure client;
    client.setInsecure(); // Ignore SSL
    HTTPClient http;
    client.setTimeout(5000);

    // JSON
    StaticJsonDocument<256> doc;
    doc["device_id"] = deviceId;
    doc["water_level"] = 0; // Not used
    doc["vibration"] = vibValue;
    doc["tilt"] = 0.0;
    doc["battery"] = batteryLevel;

    String requestBody;
    serializeJson(doc, requestBody);

    if (http.begin(client, serverUrl)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);
      
      int httpCode = http.POST(requestBody);
      if (httpCode > 0) {
        Serial.printf("Sent: %d. Response: %d\n", vibValue, httpCode);
      } else {
        Serial.printf("Error: %s\n", http.errorToString(httpCode).c_str());
      }
      http.end();
    }
  } else {
    Serial.println("WiFi Disconnected, reconnecting...");
    WiFi.reconnect();
  }
}
