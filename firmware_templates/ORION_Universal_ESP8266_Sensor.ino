/*
 * ORION UNIVERSAL SENSOR FIRMWARE (ESP8266)
 * =========================================
 * Compatible Boards: 
 * - NodeMCU V3 (Lolin/Amica)
 * - Wemos D1 Mini
 * 
 * Supported Sensors:
 * - HC-SR04 (Ultrasonic)
 * - VL53L1X (LiDAR)
 * - MPU6050 (Gyro/Accel)
 * - Vibration (Analog A0)
 */

#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <Wire.h>

// ==========================================
// CONFIGURATION
// ==========================================
const char* ssid     = "BARU";
const char* password = "12345678";
const char* serverUrl = "https://ews.clasnet.my.id/api/v1/telemetry";
const char* apiKey    = "YOUR_SECURE_KEY";
const char* deviceId  = "ORION_ESP8266_01";

#define ENABLE_HCSR04    true
#define ENABLE_MPU6050   false
#define ENABLE_VIBRATION false

// --- Pin Definitions (NodeMCU/Wemos) ---
// D1 = GPIO 5, D2 = GPIO 4 (I2C)
#define SDA_PIN 4 
#define SCL_PIN 5

// D5 = GPIO 14, D6 = GPIO 12
#define TRIG_PIN 14 
#define ECHO_PIN 12

// A0 = Analog Input (Only 1 on ESP8266)
#define VIB_PIN A0

const int SENSOR_HEIGHT_CM = 1000;

// ==========================================
// LIBRARIES
// ==========================================
#if ENABLE_MPU6050
  #include <Adafruit_MPU6050.h>
  #include <Adafruit_Sensor.h>
  Adafruit_MPU6050 mpu;
#endif

void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected");

  #if ENABLE_HCSR04
    pinMode(TRIG_PIN, OUTPUT);
    pinMode(ECHO_PIN, INPUT);
  #endif

  #if ENABLE_MPU6050
    if (!mpu.begin()) Serial.println("MPU6050 Error");
    else mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
  #endif
}

void loop() {
  float waterLevel = 0;
  float vibration = 0;
  float tilt = 0;

  #if ENABLE_HCSR04
    digitalWrite(TRIG_PIN, LOW); delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);
    long duration = pulseIn(ECHO_PIN, HIGH);
    waterLevel = SENSOR_HEIGHT_CM - (duration * 0.034 / 2);
    if (waterLevel < 0) waterLevel = 0;
  #endif

  #if ENABLE_VIBRATION
    vibration = analogRead(VIB_PIN);
  #endif

  #if ENABLE_MPU6050
    sensors_event_t a, g, temp;
    mpu.getEvent(&a, &g, &temp);
    float x = a.acceleration.x;
    float y = a.acceleration.y;
    float z = a.acceleration.z;
    tilt = atan2(sqrt(x*x + y*y), z) * 180 / PI;
  #endif

  if (WiFi.status() == WL_CONNECTED) {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;

    StaticJsonDocument<200> doc;
    doc["device_id"] = deviceId;
    doc["water_level"] = waterLevel;
    doc["vibration"] = vibration;
    doc["tilt"] = tilt;
    doc["battery"] = 100;
    doc["lat"] = 0.0;
    doc["lon"] = 0.0;

    String requestBody;
    serializeJson(doc, requestBody);

    if (http.begin(client, serverUrl)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);
      http.POST(requestBody);
      http.end();
    }
  }
  delay(5000);
}
