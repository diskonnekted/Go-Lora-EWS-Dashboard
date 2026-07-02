/*
  ESP32 Landslide Sensor (Sensor Tanah Longsor)
  Sensors:
  1. MPU6050 (Gyro/Accelerometer) - Detects Tilt/Pergerakan Tanah
  2. Vibration Sensor (SW-420 or Piezo) - Detects Getaran
  
  Libraries Required (Install via Library Manager):
  - Adafruit MPU6050
  - Adafruit Unified Sensor
  - ArduinoJson
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <Wire.h>

// --- Configuration ---
const char* ssid = "BARU";
const char* password = "12345678";

// Server Configuration
const char* serverUrl = "https://ews.clasnet.my.id/api/v1/telemetry"; 
const char* apiKey = "YOUR_SECURE_KEY";

// Device ID
const char* deviceId = "MSS03-LANDSLIDE";

// Pin Definitions
const int vibPin = 34; // Analog pin for vibration sensor (A0)

// MPU6050 Object
Adafruit_MPU6050 mpu;

// Variables
float initialPitch = 0;
float initialRoll = 0;
bool calibrated = false;
int vibrationValue = 0;
int batteryLevel = 100;

// Thresholds for Alert
const float TILT_THRESHOLD = 15.0; // Degrees
const int VIB_THRESHOLD = 2000;    // Analog value (adjust based on sensor)

void setup() {
  Serial.begin(115200);

  // Initialize I2C for MPU6050 (SDA=21, SCL=22 default on ESP32)
  if (!mpu.begin()) {
    Serial.println("Failed to find MPU6050 chip");
    while (1) {
      delay(10);
    }
  }
  Serial.println("MPU6050 Found!");

  // Configure MPU6050
  mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
  mpu.setGyroRange(MPU6050_RANGE_500_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);

  // Initialize Vibration Pin
  pinMode(vibPin, INPUT);

  // WiFi Connection
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected to WiFi");

  // Calibrate MPU (Take initial reading as 'zero')
  calibrateMPU();
}

void calibrateMPU() {
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);
  
  // Calculate Pitch & Roll from Accelerometer
  initialPitch = atan2(a.acceleration.y, a.acceleration.z) * 180.0 / PI;
  initialRoll = atan2(-a.acceleration.x, sqrt(a.acceleration.y * a.acceleration.y + a.acceleration.z * a.acceleration.z)) * 180.0 / PI;
  
  calibrated = true;
  Serial.print("Calibrated. Pitch: "); Serial.print(initialPitch);
  Serial.print(" Roll: "); Serial.println(initialRoll);
}

void loop() {
  // 1. Read MPU6050 (Tilt)
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  float currentPitch = atan2(a.acceleration.y, a.acceleration.z) * 180.0 / PI;
  float currentRoll = atan2(-a.acceleration.x, sqrt(a.acceleration.y * a.acceleration.y + a.acceleration.z * a.acceleration.z)) * 180.0 / PI;

  // Calculate deviation from initial state
  float deltaPitch = abs(currentPitch - initialPitch);
  float deltaRoll = abs(currentRoll - initialRoll);
  float maxTilt = max(deltaPitch, deltaRoll);

  // 2. Read Vibration
  // Read multiple times to catch peaks
  long vibSum = 0;
  for(int i=0; i<100; i++){
    vibSum += analogRead(vibPin);
    delay(1);
  }
  vibrationValue = vibSum / 100;

  // 3. Map Data to Backend Format
  // Since backend expects 'water_level', we map 'Tilt Angle' to it temporarily
  // Water Level field will act as "Tilt Angle (Degrees) * 10" to keep precision
  int mappedTilt = (int)(maxTilt * 10); 

  // 4. Create JSON Payload
  StaticJsonDocument<256> doc;
  doc["device_id"] = deviceId;
  doc["lat"] = 0.0; // Server will overwrite
  doc["lon"] = 0.0; // Server will overwrite
  
  // MAPPING: water_level = Tilt Angle (x10)
  doc["water_level"] = mappedTilt; 
  doc["vibration"] = vibrationValue;
  doc["battery"] = batteryLevel;

  String requestBody;
  serializeJson(doc, requestBody);

  // 5. Send HTTP POST
  if(WiFi.status() == WL_CONNECTED){
    WiFiClientSecure client;
    client.setInsecure(); // Ignore SSL
    HTTPClient http;

    client.setTimeout(10000);
    
    if (http.begin(client, serverUrl)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);

      int httpCode = http.POST(requestBody);
      
      if (httpCode > 0) {
        Serial.printf("[HTTP] Code: %d\n", httpCode);
        if (httpCode == 200 || httpCode == 202) {
             String payload = http.getString();
             Serial.println(payload);
        }
      } else {
        Serial.printf("[HTTP] Error: %s\n", http.errorToString(httpCode).c_str());
      }
      http.end();
    }
  } else {
    Serial.println("WiFi Disconnected");
    WiFi.reconnect();
  }

  // 6. Alert Logic
  if (maxTilt > TILT_THRESHOLD || vibrationValue > VIB_THRESHOLD) {
    Serial.println("CRITICAL: LANDSLIDE RISK DETECTED!");
    // You could add a buzzer or LED here
    delay(2000); // Faster updates
  } else {
    delay(10000); // Normal updates
  }
  
  // Simulate battery drain
  batteryLevel--;
  if(batteryLevel < 0) batteryLevel = 100;
}
