/*
 * ORION UNIVERSAL SENSOR FIRMWARE (ESP32)
 * =======================================
 * Compatible Boards: 
 * - ESP32 DevKit V1 (30 Pin)
 * - ESP32 Dev Module
 * 
 * Supported Sensors (Enable/Disable in Configuration):
 * - HC-SR04 (Ultrasonic Water Level)
 * - VL53L1X (LiDAR Distance)
 * - MPU6050 (Accelerometer/Gyroscope/Tilt)
 * - SW-18020P (Vibration - Digital/Analog)
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <Wire.h>

// ==========================================
// 1. CONFIGURATION
// ==========================================

// --- WiFi Settings ---
const char* ssid     = "BARU";
const char* password = "12345678";

// --- Server Settings ---
const char* serverUrl = "https://ews.clasnet.my.id/api/v1/telemetry";
const char* apiKey    = "YOUR_SECURE_KEY";
const char* deviceId  = "ORION_ESP32_01"; // Ganti sesuai Device ID di Admin Panel

// --- Sensor Enablers (Set to true to enable) ---
#define ENABLE_HCSR04    true   // Ultrasonic
#define ENABLE_VL53L1X   false  // LiDAR
#define ENABLE_MPU6050   false  // Gyro/Accel
#define ENABLE_VIBRATION false  // SW-18020P

// --- Pin Definitions (ESP32 DevKit V1) ---
// HC-SR04
#define TRIG_PIN  5
#define ECHO_PIN  18

// Vibration
#define VIB_PIN_A 34 // Analog Input
#define VIB_PIN_D 35 // Digital Input (Optional)

// I2C (MPU6050 & VL53L1X)
#define SDA_PIN   21
#define SCL_PIN   22

// --- Calibration ---
const int SENSOR_HEIGHT_CM = 1000; // Tinggi sensor dari dasar (untuk Water Level)

// ==========================================
// LIBRARIES & OBJECTS
// ==========================================

#if ENABLE_MPU6050
  #include <Adafruit_MPU6050.h>
  #include <Adafruit_Sensor.h>
  Adafruit_MPU6050 mpu;
#endif

#if ENABLE_VL53L1X
  #include <VL53L1X.h>
  VL53L1X lidar;
#endif

// Variables
float waterLevel = 0;
float vibration = 0;
float tilt = 0;
int battery = 100;

void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN);

  // --- Init WiFi ---
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected!");

  // --- Init HC-SR04 ---
  #if ENABLE_HCSR04
    pinMode(TRIG_PIN, OUTPUT);
    pinMode(ECHO_PIN, INPUT);
    Serial.println("HC-SR04 Initialized");
  #endif

  // --- Init Vibration ---
  #if ENABLE_VIBRATION
    pinMode(VIB_PIN_A, INPUT);
    Serial.println("Vibration Sensor Initialized");
  #endif

  // --- Init MPU6050 ---
  #if ENABLE_MPU6050
    if (!mpu.begin()) {
      Serial.println("Failed to find MPU6050 chip");
    } else {
      Serial.println("MPU6050 Found!");
      mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
      mpu.setGyroRange(MPU6050_RANGE_500_DEG);
      mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
    }
  #endif

  // --- Init VL53L1X ---
  #if ENABLE_VL53L1X
    lidar.setTimeout(500);
    if (!lidar.init()) {
      Serial.println("Failed to detect and initialize VL53L1X!");
    } else {
      lidar.setDistanceMode(VL53L1X::Long);
      lidar.startContinuous(50);
      Serial.println("VL53L1X Initialized");
    }
  #endif
}

void loop() {
  // 1. Read Sensors
  
  // -- HC-SR04 --
  #if ENABLE_HCSR04
    digitalWrite(TRIG_PIN, LOW); delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);
    long duration = pulseIn(ECHO_PIN, HIGH);
    float distance = duration * 0.034 / 2;
    waterLevel = SENSOR_HEIGHT_CM - distance;
    if (waterLevel < 0) waterLevel = 0;
  #endif

  // -- VL53L1X (Alternative Water Level) --
  #if ENABLE_VL53L1X
    float lidarDist = lidar.read() / 10.0; // mm to cm
    // If both enabled, average or prioritize one? Here we overwrite if enabled.
    waterLevel = SENSOR_HEIGHT_CM - lidarDist;
    if (waterLevel < 0) waterLevel = 0;
  #endif

  // -- Vibration --
  #if ENABLE_VIBRATION
    vibration = analogRead(VIB_PIN_A);
  #endif

  // -- MPU6050 (Tilt) --
  #if ENABLE_MPU6050
    sensors_event_t a, g, temp;
    mpu.getEvent(&a, &g, &temp);
    // Calculate simple tilt angle from Z-axis
    // 9.8m/s^2 is approx 1g. 
    // Tilt calculation is complex, simplified estimation:
    float x = a.acceleration.x;
    float y = a.acceleration.y;
    float z = a.acceleration.z;
    // Angle relative to Z-axis
    tilt = atan2(sqrt(x*x + y*y), z) * 180 / PI;
  #endif

  // Debug Print
  Serial.printf("Water: %.2f | Vib: %.2f | Tilt: %.2f\n", waterLevel, vibration, tilt);

  // 2. Send to Server
  if (WiFi.status() == WL_CONNECTED) {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;

    StaticJsonDocument<200> doc;
    doc["device_id"] = deviceId;
    doc["water_level"] = waterLevel;
    doc["vibration"] = vibration;
    doc["tilt"] = tilt;
    doc["battery"] = battery;
    doc["lat"] = 0.0; // Use DB coords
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
    WiFi.reconnect();
  }

  delay(5000);
}
