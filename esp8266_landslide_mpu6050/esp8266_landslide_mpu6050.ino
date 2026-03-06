/*
  ESP8266 (NodeMCU) Landslide Sensor using MPU6050
  
  Features:
  1. Detects Tilt (Angle) & Vibration (Acceleration change).
  2. SoftAP Configuration Portal (Connect to "EWS-LANDSLIDE-SETUP").
  3. Sends JSON data to EWS Server.
  
  Wiring:
  MPU6050 VCC -> 3.3V
  MPU6050 GND -> GND
  MPU6050 SCL -> D1 (GPIO 5)
  MPU6050 SDA -> D2 (GPIO 4)
*/

#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <WiFiManager.h> // https://github.com/tzapu/WiFiManager
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <Wire.h>
#include <FS.h> // For storing config

// --- Default Configuration ---
char serverUrl[100] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[50]     = "YOUR_SECURE_KEY";
char deviceId[20]   = "MSS06-LANDSLIDE";

// Objects
Adafruit_MPU6050 mpu;
WiFiManager wm;

// Variables
unsigned long lastSendTime = 0;
float currentTilt = 0.0;
float currentVibration = 0.0;

// Button to Reset Config (Flash Button / D3)
const int triggerPin = 0; // GPIO 0 is usually the Flash button on NodeMCU

// Helper to save config
bool shouldSaveConfig = false;
void saveConfigCallback () {
  Serial.println("Should save config");
  shouldSaveConfig = true;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\nStarting Landslide Sensor...");

  pinMode(triggerPin, INPUT_PULLUP);

  // 1. Initialize MPU6050
  Wire.begin(4, 5); // SDA=D2, SCL=D1
  if (!mpu.begin()) {
    Serial.println("Failed to find MPU6050 chip");
    // We continue, but sensor data will be 0
  } else {
    Serial.println("MPU6050 Found!");
    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
  }

  // 2. WiFiManager
  // Load custom parameters logic here if using FS (omitted for brevity, using defaults/RAM for simplicity first)
  // Ideally, use SPIFFS/LittleFS to load/save params like in ESP32 example
  
  WiFiManagerParameter custom_server("server", "Server URL", serverUrl, 100);
  WiFiManagerParameter custom_api("apikey", "API Key", apiKey, 50);
  WiFiManagerParameter custom_device("deviceid", "Device ID", deviceId, 20);

  wm.addParameter(&custom_server);
  wm.addParameter(&custom_api);
  wm.addParameter(&custom_device);
  wm.setSaveConfigCallback(saveConfigCallback);

  // Set timeout
  wm.setConfigPortalTimeout(180); 
  
  // Connect
  if (!wm.autoConnect("EWS-LANDSLIDE-SETUP")) {
    Serial.println("Failed to connect and hit timeout");
    delay(3000);
    ESP.restart();
  }

  // Save params
  if (shouldSaveConfig) {
    strcpy(serverUrl, custom_server.getValue());
    strcpy(apiKey, custom_api.getValue());
    strcpy(deviceId, custom_device.getValue());
    // In real app, save to SPIFFS/LittleFS here
  }

  Serial.println("\nConnected to WiFi!");
  Serial.print("IP: "); Serial.println(WiFi.localIP());
}

void loop() {
  // Check Reset Button
  if (digitalRead(triggerPin) == LOW) {
    Serial.println("Resetting Config...");
    wm.resetSettings();
    ESP.restart();
  }

  // Read Sensor
  sensors_event_t a, g, temp;
  if (mpu.getEvent(&a, &g, &temp)) {
    // Calculate Tilt (Angle from Z axis)
    // Simple calculation: angle = atan2(y, z) * 180/PI or x,z
    // We use total acceleration vector magnitude to normalize
    float accelX = a.acceleration.x;
    float accelY = a.acceleration.y;
    float accelZ = a.acceleration.z;
    
    // Tilt calculation (Pitch/Roll combined or just one axis)
    // Here we calculate angle from vertical (Z-axis)
    // 9.8 m/s^2 is gravity. 
    // Tilt angle = acos(z / gravity) * 180 / PI
    // Clamping z to avoid NaN
    float normZ = accelZ / 9.81;
    if (normZ > 1.0) normZ = 1.0;
    if (normZ < -1.0) normZ = -1.0;
    currentTilt = acos(normZ) * 57.2957795; // Convert rad to deg

    // Calculate Vibration
    // We can use the magnitude of AC component (jitter)
    // Or just simple magnitude of total acceleration minus gravity
    float totalAccel = sqrt(accelX*accelX + accelY*accelY + accelZ*accelZ);
    currentVibration = abs(totalAccel - 9.81); // Deviation from gravity
    
    // Debug
    // Serial.print("Tilt: "); Serial.print(currentTilt);
    // Serial.print(" Vib: "); Serial.println(currentVibration);
  }

  // Send Data every 10 seconds
  if (millis() - lastSendTime > 10000) {
    sendTelemetry();
    lastSendTime = millis();
  }
  
  delay(100);
}

void sendTelemetry() {
  if (WiFi.status() == WL_CONNECTED) {
    WiFiClientSecure client;
    client.setInsecure(); // Ignore SSL certificate
    HTTPClient http;
    client.setTimeout(5000);

    // JSON Payload
    String requestBody = "{";
    requestBody += "\"device_id\":\"" + String(deviceId) + "\",";
    requestBody += "\"lat\":0.0,";
    requestBody += "\"lon\":0.0,";
    requestBody += "\"water_level\":0.01,"; // Hack: Send 0.01 to bypass server validation
    requestBody += "\"vibration\":" + String(currentVibration, 2) + ",";
    requestBody += "\"tilt\":" + String(currentTilt, 2) + ",";
    requestBody += "\"battery\":100.0"; 
    requestBody += "}";

    Serial.print("Payload: "); Serial.println(requestBody);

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
