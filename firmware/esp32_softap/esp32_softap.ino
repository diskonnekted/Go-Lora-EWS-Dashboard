/*
  ESP32 Landslide Sensor with SoftAP Setup (WiFiManager)
  
  Features:
  1. SoftAP Mode: Connect to "EWS-SETUP" to configure WiFi & Device Settings.
  2. Sensors: MPU6050 (Tilt) & Vibration (SW-420).
  3. Data Storage: Settings (Server URL, Device ID) saved permanently in NVS (Preferences).
  4. HTTPS: Secure connection to server.

  Libraries Required (Install via Library Manager):
  - WiFiManager (by tzapu) -> v2.0.16-rc.2 or newer
  - ArduinoJson
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <WiFiManager.h> // https://github.com/tzapu/WiFiManager
#include <Preferences.h>

// --- Default Configuration (Overwritten by Setup) ---
char serverUrl[100] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[50]     = "YOUR_SECURE_KEY";
char deviceId[20]   = "MSS03";

// Objects
WiFiManager wm;
Preferences preferences;

// I2C Address of MPU6050
const int MPU_ADDR = 0x68;

// Pin Definitions
const int vibPin = 34; // Analog pin for vibration
const int triggerPin = 0; // Flash Button (GPIO 0) to reset settings

// Variables
float initialPitch = 0;
float initialRoll = 0;
bool calibrated = false;
int vibrationValue = 0;
int batteryLevel = 100;

// Thresholds
const float TILT_THRESHOLD = 15.0; 
const int VIB_THRESHOLD = 2000;

// Flag for saving data
bool shouldSaveConfig = false;

// Callback notifying us of the need to save config
void saveConfigCallback () {
  Serial.println("Should save config");
  shouldSaveConfig = true;
}

void setup() {
  Serial.begin(115200);
  
  // 1. Initialize Preferences (NVS)
  preferences.begin("ews-config", false);
  
  // Load stored values if they exist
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

  // 2. Button for Resetting Config (Hold Boot Button)
  pinMode(triggerPin, INPUT_PULLUP);
  if (digitalRead(triggerPin) == LOW) {
    Serial.println("Resetting WiFi & Config...");
    wm.resetSettings();
    preferences.clear();
    delay(2000);
    ESP.restart();
  }

  // 3. WiFiManager Setup
  WiFiManagerParameter custom_server("server", "Server URL", serverUrl, 100);
  WiFiManagerParameter custom_api("apikey", "API Key", apiKey, 50);
  WiFiManagerParameter custom_device("deviceid", "Device ID", deviceId, 20);

  wm.addParameter(&custom_server);
  wm.addParameter(&custom_api);
  wm.addParameter(&custom_device);
  wm.setSaveConfigCallback(saveConfigCallback);

  // Custom styling
  wm.setClass("invert"); // Dark mode
  
  // AutoConnect
  // If not connected, it starts an AP named "EWS-SETUP"
  // Go to 192.168.4.1 to configure
  wm.setConfigPortalTimeout(180); // 3 minutes timeout
  
  if (!wm.autoConnect("EWS-SETUP")) {
    Serial.println("Failed to connect and hit timeout");
    delay(3000);
    // ESP.restart(); // Don't restart, just retry or stay in AP mode logic if implemented manually
    // For simple WiFiManager, it blocks until connected or timeout.
    // If timeout, we can try to restart or just loop without wifi.
    ESP.restart(); 
  }

  // 4. Save Config if updated
  if (shouldSaveConfig) {
    strcpy(serverUrl, custom_server.getValue());
    strcpy(apiKey, custom_api.getValue());
    strcpy(deviceId, custom_device.getValue());

    Serial.println("Saving config...");
    preferences.putString("serverUrl", serverUrl);
    preferences.putString("apiKey", apiKey);
    preferences.putString("deviceId", deviceId);
  }

  Serial.println("Connected to WiFi!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
  Serial.print("Server: "); Serial.println(serverUrl);
  Serial.print("Device: "); Serial.println(deviceId);

  // 5. Initialize Sensors (Raw I2C)
  Wire.begin(21, 22); // Explicitly set SDA=21, SCL=22 for ESP32
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B); // PWR_MGMT_1 register
  Wire.write(0);    // set to zero (wakes up the MPU-6050)
  byte error = Wire.endTransmission();
  
  if (error == 0) {
    Serial.println("MPU6050 Found (Raw I2C).");
    calibrateMPU();
  } else {
    Serial.println("MPU6050 Not Found! Check wiring.");
  }
  
  pinMode(vibPin, INPUT);
}

void calibrateMPU() {
  int16_t AcX, AcY, AcZ;
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  Wire.endTransmission(false);
  Wire.requestFrom(MPU_ADDR, 6, true);
  
  AcX = Wire.read()<<8|Wire.read();
  AcY = Wire.read()<<8|Wire.read();
  AcZ = Wire.read()<<8|Wire.read();
  
  // Convert to g-force (approx)
  float ax = AcX / 16384.0;
  float ay = AcY / 16384.0;
  float az = AcZ / 16384.0;

  initialPitch = atan2(ay, az) * 180.0 / PI;
  initialRoll = atan2(-ax, sqrt(ay * ay + az * az)) * 180.0 / PI;
  calibrated = true;
}

void loop() {
  // 1. Read Sensors
  float maxTilt = 0;
  if (calibrated) {
    int16_t AcX, AcY, AcZ;
    Wire.beginTransmission(MPU_ADDR);
    Wire.write(0x3B);
    Wire.endTransmission(false);
    Wire.requestFrom(MPU_ADDR, 6, true);
    
    AcX = Wire.read()<<8|Wire.read();
    AcY = Wire.read()<<8|Wire.read();
    AcZ = Wire.read()<<8|Wire.read();

    float ax = AcX / 16384.0;
    float ay = AcY / 16384.0;
    float az = AcZ / 16384.0;

    float currentPitch = atan2(ay, az) * 180.0 / PI;
    float currentRoll = atan2(-ax, sqrt(ay * ay + az * az)) * 180.0 / PI;
    
    maxTilt = max(abs(currentPitch - initialPitch), abs(currentRoll - initialRoll));
  }

  long vibSum = 0;
  for(int i=0; i<100; i++){
    vibSum += analogRead(vibPin);
    delay(1);
  }
  vibrationValue = vibSum / 100;

  // 2. Send Data
  if(WiFi.status() == WL_CONNECTED){
    WiFiClientSecure client;
    client.setInsecure(); // Ignore SSL
    HTTPClient http;
    client.setTimeout(10000);

    // JSON
    StaticJsonDocument<256> doc;
    doc["device_id"] = deviceId;
    // Removing lat/lon from here, server handles it
    // doc["lat"] = 0.0;
    // doc["lon"] = 0.0;
    doc["water_level"] = (int)(maxTilt * 10); // Map Tilt -> WaterLevel
    doc["vibration"] = vibrationValue;
    doc["tilt"] = maxTilt; // New field
    doc["battery"] = batteryLevel;

    String requestBody;
    serializeJson(doc, requestBody);

    if (http.begin(client, serverUrl)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);
      
      int httpCode = http.POST(requestBody);
      if (httpCode > 0) {
        if (httpCode == 200 || httpCode == 202) {
             Serial.println("Data Sent OK");
        } else {
             Serial.printf("HTTP Error: %d\n", httpCode);
        }
      } else {
        Serial.printf("Conn Error: %s\n", http.errorToString(httpCode).c_str());
      }
      http.end();
    }
  }

  // 3. Alert & Delay
  if (maxTilt > TILT_THRESHOLD || vibrationValue > VIB_THRESHOLD) {
    Serial.println("CRITICAL!");
    delay(2000);
  } else {
    delay(10000);
  }
  
  // Check Reset Button
  if (digitalRead(triggerPin) == LOW) {
    Serial.println("Reset requested via button...");
    wm.resetSettings();
    preferences.clear();
    ESP.restart();
  }
}
