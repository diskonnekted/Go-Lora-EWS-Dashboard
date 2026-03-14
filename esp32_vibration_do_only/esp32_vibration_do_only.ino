/*
  ESP32 Wroom 32E SoftAP Setup & EWS Connection
  
  Features:
  1. SoftAP Mode: Connect to "EWS-GATEWAY" to configure WiFi & Device Settings.
  2. IP Address: SoftAP default IP is 192.168.2.1 (as requested).
  3. Data Storage: Settings (Server URL, Device ID, API Key) saved in NVS (Preferences).
  4. Connection: Sends telemetry data to EWS Dashboard.
  5. Stability: Includes Brownout protection disable & WiFi Power management.

  Libraries Required:
  - WiFiManager (by tzapu) -> v2.0.16-rc.2 or newer
  - ArduinoJson
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFiManager.h> // https://github.com/tzapu/WiFiManager
#include <Preferences.h>
#include "esp_wifi.h"
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

// --- Default Configuration (Overwritten by Setup) ---
char serverUrl[100] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[50]     = "YOUR_SECURE_KEY";
char deviceId[20]   = "MSS05-WROOM";

// Objects
WiFiManager wm;
Preferences preferences;

// Pin Definitions
const int triggerPin = 0; // Flash Button (GPIO 0) to reset settings
const int ledPin = 2;     // Built-in LED
 const int vibDoPin = 35; // Digital vibration input (adjust if needed)

// Variables
bool shouldSaveConfig = false;
unsigned long lastSendTime = 0;
 
 volatile unsigned long eventCount = 0;
 unsigned long prevEventCount = 0;
 const int BUCKETS = 10;
 uint16_t bucket[BUCKETS] = {0};
 int bucketIdx = 0;
 unsigned long lastBucketMs = 0;
 const int BUCKET_MS = 100;
 const int SUM_MAX = 40;
 int idleLevel = HIGH;

// Callback notifying us of the need to save config
void saveConfigCallback () {
  Serial.println("Should save config");
  shouldSaveConfig = true;
}

void setup() {
  // 1. Disable brownout detector to prevent loop
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); 
  
  Serial.begin(115200);
  delay(2000); // Safety delay

  pinMode(triggerPin, INPUT_PULLUP);
  pinMode(ledPin, OUTPUT);
  digitalWrite(ledPin, LOW);
   pinMode(vibDoPin, INPUT_PULLUP);
   int highCount = 0;
   for (int i = 0; i < 40; i++) { if (digitalRead(vibDoPin) == HIGH) highCount++; delay(5); }
   idleLevel = (highCount >= 20) ? HIGH : LOW;

  // 2. Initialize Preferences
  preferences.begin("ews-config", false);
  
  // Load stored values
  if (preferences.getString("serverUrl", "").length() > 0) {
    String s = preferences.getString("serverUrl", "");
    s.toCharArray(serverUrl, 100);
  }
  if (preferences.getString("apiKey", "").length() > 0) {
    String s = preferences.getString("apiKey", "");
    s.toCharArray(apiKey, 50);
  }
  if (preferences.getString("deviceId", "").length() > 0) {
    String s = preferences.getString("deviceId", "");
    s.toCharArray(deviceId, 20);
  }

  // 3. Check Reset Button (Hold Boot during startup to reset)
  if (digitalRead(triggerPin) == LOW) {
    Serial.println("Resetting WiFi & Config...");
    digitalWrite(ledPin, HIGH); // Blink LED
    delay(100);
    digitalWrite(ledPin, LOW);
    delay(100);
    digitalWrite(ledPin, HIGH);
    
    wm.resetSettings();
    preferences.clear();
    delay(2000);
    ESP.restart();
  }

  // 4. WiFiManager Setup
  WiFiManagerParameter custom_server("server", "Server URL", serverUrl, 100);
  WiFiManagerParameter custom_api("apikey", "API Key", apiKey, 50);
  WiFiManagerParameter custom_device("deviceid", "Device ID", deviceId, 20);

  wm.addParameter(&custom_server);
  wm.addParameter(&custom_api);
  wm.addParameter(&custom_device);
  wm.setSaveConfigCallback(saveConfigCallback);

  // Custom styling
  wm.setClass("invert"); 
  wm.setConfigPortalTimeout(180); // 3 minutes timeout

  // --- SET AP STATIC IP TO 192.168.2.1 ---
  wm.setAPStaticIPConfig(IPAddress(192,168,2,1), IPAddress(192,168,2,1), IPAddress(255,255,255,0));

  // AutoConnect
  // SSID: EWS-GATEWAY, No Password (Open)
  if (!wm.autoConnect("EWS-GATEWAY")) {
    Serial.println("Failed to connect and hit timeout");
    delay(3000);
    ESP.restart();
  }

  // 5. Save Config if updated
  if (shouldSaveConfig) {
    strcpy(serverUrl, custom_server.getValue());
    strcpy(apiKey, custom_api.getValue());
    strcpy(deviceId, custom_device.getValue());

    Serial.println("Saving config...");
    preferences.putString("serverUrl", serverUrl);
    preferences.putString("apiKey", apiKey);
    preferences.putString("deviceId", deviceId);
  }

  Serial.println("\nConnected to WiFi!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
  
  // Power Saving
  esp_wifi_set_max_tx_power(50); // Save power

  digitalWrite(ledPin, HIGH); // LED ON when connected
}

void loop() {
  unsigned long now = millis();
  int dig = digitalRead(vibDoPin);
  static unsigned long lastEdgeMs = 0;
  static unsigned long lastVibMs = 0;
  if (dig != idleLevel) { if (now - lastEdgeMs >= 40) { eventCount++; lastVibMs = now; lastEdgeMs = now; } }
  if (now - lastBucketMs >= BUCKET_MS) {
    unsigned long delta = eventCount - prevEventCount;
    prevEventCount = eventCount;
    bucketIdx = (bucketIdx + 1) % BUCKETS;
    bucket[bucketIdx] = (uint16_t)delta;
    lastBucketMs = now;
  }
 
  // Send Data every 10 seconds
  if (millis() - lastSendTime > 10000) {
    sendTelemetry();
    lastSendTime = millis();
  }

  // Check Reset Button Runtime
  if (digitalRead(triggerPin) == LOW) {
    Serial.println("Reset requested via button...");
    wm.resetSettings();
    preferences.clear();
    ESP.restart();
  }
}

void sendTelemetry() {
  if(WiFi.status() == WL_CONNECTED){
    WiFiClientSecure client;
    client.setInsecure(); // Ignore SSL
    HTTPClient http;
    client.setTimeout(5000);

    int sum = 0;
    for (int i = 0; i < BUCKETS; i++) sum += bucket[i];
    int vibIntensity = map(sum, 0, SUM_MAX, 0, 100);
    if (vibIntensity < 0) vibIntensity = 0;
    if (vibIntensity > 100) vibIntensity = 100;
 
    String requestBody = "{";
    requestBody += "\"device_id\":\"" + String(deviceId) + "\",";
    requestBody += "\"lat\":0.0,";
    requestBody += "\"lon\":0.0,";
    requestBody += "\"water_level\":0.01,"; // Dummy
    requestBody += "\"vibration\":" + String(vibIntensity) + ",";     // Digital->Analog mapped %
    requestBody += "\"tilt\":0.0,";          // Dummy
    requestBody += "\"battery\":100.0";      // Dummy
    requestBody += "}";

    Serial.print("Sending to " + String(serverUrl) + " : ");
    // Serial.println(requestBody);

    if (http.begin(client, serverUrl)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);
      
      int httpCode = http.POST(requestBody);
      if (httpCode > 0) {
        Serial.printf("Response: %d\n", httpCode);
      } else {
        Serial.printf("Error: %s\n", http.errorToString(httpCode).c_str());
      }
      http.end();
    }
  } else {
    Serial.println("WiFi Disconnected");
  }
}
