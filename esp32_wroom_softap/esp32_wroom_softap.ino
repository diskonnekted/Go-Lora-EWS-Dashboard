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
  - VL53L1X (by Pololu)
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
#include <Wire.h>
#include <VL53L1X.h>

// --- Default Configuration (Overwritten by Setup) ---
// Hardcoded WiFi for now (Change these!)
const char* ssid = "BARU";
const char* password = "12345678";

char serverUrl[100] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[50]     = "YOUR_SECURE_KEY";
char deviceId[20]   = "MSS05-WROOM";

// Objects
WiFiManager wm; 
Preferences preferences;
VL53L1X sensor;

// Pin Definitions
const int triggerPin = 0; // Flash Button (GPIO 0) to reset settings
const int ledPin = 2;     // Built-in LED

// Variables
bool shouldSaveConfig = false;
unsigned long lastSendTime = 0;
int distanceMM = 0;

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

  // 1b. Initialize I2C for VL53L1X
  Wire.begin();
  Wire.setClock(400000); // 400kHz I2C

  // 1c. Initialize Sensor
  sensor.setTimeout(500);
  if (!sensor.init()) {
    Serial.println("Failed to detect and initialize sensor VL53L1X!");
    // We continue anyway, but distance will be 0
  } else {
    // Increase Timing Budget to 100ms for better accuracy on water/long distance
    sensor.setDistanceMode(VL53L1X::Long);
    sensor.setMeasurementTimingBudget(50000); // 50ms budget
    sensor.startContinuous(50); // Read every 50ms
    Serial.println("VL53L1X Sensor Initialized (Long Mode)");
  }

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

  wm.setClass("invert"); 
  wm.setConfigPortalTimeout(180); 
  wm.setAPStaticIPConfig(IPAddress(192,168,2,1), IPAddress(192,168,2,1), IPAddress(255,255,255,0));

  if (!wm.autoConnect("EWS-GATEWAY")) {
    Serial.println("Failed to connect and hit timeout");
    delay(3000);
    ESP.restart();
  }

  if (shouldSaveConfig) {
    strcpy(serverUrl, custom_server.getValue());
    strcpy(apiKey, custom_api.getValue());
    strcpy(deviceId, custom_device.getValue());

    Serial.println("Saving config...");
    preferences.putString("serverUrl", serverUrl);
    preferences.putString("apiKey", apiKey);
    preferences.putString("deviceId", deviceId);
  }

  /* 
  // Manual WiFi Connection
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  */

  Serial.println("\nConnected to WiFi!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
  
  // Power Saving
  esp_wifi_set_max_tx_power(50); // Save power

  digitalWrite(ledPin, HIGH); // LED ON when connected
}

void loop() {
  // Read Sensor
  // VL53L1X reads distance in mm
  sensor.read();
  
  // Debug output like test script
  // Serial.print("range: ");
  // Serial.print(sensor.ranging_data.range_mm);
  // Serial.print("\tstatus: ");
  // Serial.print(VL53L1X::rangeStatusToString(sensor.ranging_data.range_status));
  // Serial.println();

  if (sensor.timeoutOccurred()) { 
      // Serial.print(" TIMEOUT"); 
      // If timeout, maybe try to re-init or just keep last valid value
  } else {
      distanceMM = sensor.ranging_data.range_mm;
      Serial.print("Distance: "); Serial.print(distanceMM); 
      Serial.print(" mm ("); Serial.print(VL53L1X::rangeStatusToString(sensor.ranging_data.range_status)); Serial.println(")");
  }

  // Handle case where sensor might return 0 if out of range or blocked
  if (distanceMM == 0) distanceMM = 1; // Avoid 0.0 for water_level check hack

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

    // Sensor Data: VL53L1X (Distance in mm) -> Water Level (Logic Terbalik)
    // Semakin dekat sensor (distance kecil) = Air semakin tinggi
    // Semakin jauh sensor (distance besar) = Air semakin surut
    
    // Asumsi tinggi pemasangan sensor dari dasar sungai adalah 500 cm (5 meter)
    // Silakan ubah SENSOR_HEIGHT_CM sesuai kondisi lapangan
    const float SENSOR_HEIGHT_CM = 500.0; 
    
    float distanceCm = distanceMM / 10.0;
    float waterLevelCm = SENSOR_HEIGHT_CM - distanceCm;

    // Koreksi jika hasil negatif (artinya sensor membaca lebih jauh dari tinggi yang diset)
    if (waterLevelCm < 0) waterLevelCm = 0.0;

    // JSON Payload
    String requestBody = "{";
    requestBody += "\"device_id\":\"" + String(deviceId) + "\",";
    requestBody += "\"lat\":0.0,";
    requestBody += "\"lon\":0.0,";
    requestBody += "\"water_level\":" + String(waterLevelCm, 2) + ","; 
    requestBody += "\"vibration\":0.0,";     // Dummy
    requestBody += "\"tilt\":0.0,";          // Dummy
    requestBody += "\"battery\":100.0";      // Dummy
    requestBody += "}";

    Serial.print("Payload: "); Serial.println(requestBody); // Debugging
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
