#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <math.h>

static const uint32_t POST_INTERVAL_MS = 5000;
static const uint32_t LOOP_INTERVAL_MS = 50;

static const char* WIFI_SSID = "BARU";
static const char* WIFI_PASSWORD = "12345678";

static const char* SERVER_URL = "https://ews.clasnet.my.id/api/v1/telemetry";
static const char* API_KEY = "YOUR_SECURE_KEY";
static const char* DEVICE_ID = "ORION-NODE-006";

static const bool ENABLE_HCSR04 = false;
static const bool ENABLE_SOIL_ANALOG = false;
static const bool ENABLE_VIB_DIGITAL = false;
static const bool ENABLE_MPU6050 = false;

static const int I2C_SDA_PIN = 4;
static const int I2C_SCL_PIN = 5;

static const int ULTRASONIC_TRIG_PIN = 14;
static const int ULTRASONIC_ECHO_PIN = 12;

static const int VIB_DO_PIN = 13;
static const int SOIL_ADC_PIN = A0;

static const int RELAY_PIN = 16;
static const int LED_PIN = 2;

static const uint32_t VIB_DEBOUNCE_US = 25000;
static volatile uint32_t vibCount = 0;
static volatile uint32_t vibLastUs = 0;

static uint32_t lastLoopMs = 0;
static uint32_t lastPostMs = 0;
static uint32_t lastBlinkMs = 0;
static bool ledOn = false;

static uint32_t wifiLastAttemptMs = 0;
static uint32_t wifiLastStatusPrintMs = 0;
static wl_status_t wifiLastStatus = WL_IDLE_STATUS;
static uint32_t wifiAttemptCount = 0;

#if ENABLE_MPU6050
  #include <Adafruit_MPU6050.h>
  #include <Adafruit_Sensor.h>
  Adafruit_MPU6050 mpu;
  static bool mpuOk = false;
#endif

static void IRAM_ATTR vibIsr() {
  uint32_t us = micros();
  uint32_t last = vibLastUs;
  if ((uint32_t)(us - last) < VIB_DEBOUNCE_US) return;
  vibLastUs = us;
  vibCount++;
}

static float simWave(float base, float amp, float periodMs, float phase) {
  float t = (float)millis() / periodMs;
  return base + amp * sinf(2.0f * 3.1415926f * t + phase);
}

static float readWaterLevelCm() {
  if (!ENABLE_HCSR04) {
    float v = simWave(240.0f, 4.0f, 65000.0f, 0.4f) + simWave(0.0f, 1.0f, 14000.0f, 2.1f);
    if (v < 0) v = 0;
    return v;
  }

  digitalWrite(ULTRASONIC_TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(ULTRASONIC_TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(ULTRASONIC_TRIG_PIN, LOW);

  uint32_t duration = pulseIn(ULTRASONIC_ECHO_PIN, HIGH, 25000);
  if (duration == 0) return NAN;
  float distanceCm = (float)duration * 0.0343f / 2.0f;
  float waterLevel = 1000.0f - distanceCm;
  if (waterLevel < 0) waterLevel = 0;
  return waterLevel;
}

static float readSoilMoisturePct() {
  if (!ENABLE_SOIL_ANALOG) {
    float v = simWave(42.0f, 1.2f, 90000.0f, 1.7f) + simWave(0.0f, 0.6f, 17000.0f, 0.3f);
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    return v;
  }

  int raw = analogRead(SOIL_ADC_PIN);
  const int dryRaw = 850;
  const int wetRaw = 450;
  float pct = 0.0f;
  if (dryRaw != wetRaw) {
    pct = (float)(dryRaw - raw) * 100.0f / (float)(dryRaw - wetRaw);
  }
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  return pct;
}

static float readTiltDeg() {
  if (!ENABLE_MPU6050) {
    float v = simWave(2.5f, 0.25f, 80000.0f, 0.9f) + simWave(0.0f, 0.10f, 12000.0f, 2.2f);
    if (v < 0) v = 0;
    return v;
  }

#if ENABLE_MPU6050
  if (!mpuOk) return NAN;
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);
  float x = a.acceleration.x;
  float y = a.acceleration.y;
  float z = a.acceleration.z;
  float t = atan2f(sqrtf(x * x + y * y), z) * 180.0f / 3.1415926f;
  if (t < 0) t = 0;
  return t;
#else
  return NAN;
#endif
}

static float readTemperatureC() {
  float v = simWave(28.2f, 0.25f, 110000.0f, 0.1f) + simWave(0.0f, 0.15f, 22000.0f, 1.3f);
  return v;
}

static float readBatteryPct() {
  float v = simWave(92.0f, 0.4f, 300000.0f, 2.6f);
  if (v < 0) v = 0;
  if (v > 100) v = 100;
  return v;
}

static float readVibrationValue() {
  if (!ENABLE_VIB_DIGITAL) {
    float v = simWave(0.0f, 0.25f, 9000.0f, 0.2f);
    if (v < 0) v = 0;
    return v;
  }

  noInterrupts();
  uint32_t c = vibCount;
  vibCount = 0;
  interrupts();
  return (float)c;
}

static String buildPayload(float waterLevel, float vibration, float tilt, float battery, float soil, float tempC) {
  StaticJsonDocument<256> doc;
  doc["device_id"] = DEVICE_ID;
  doc["lat"] = 0.0;
  doc["lon"] = 0.0;
  if (isfinite(waterLevel)) doc["water_level"] = waterLevel;
  if (isfinite(vibration)) doc["vibration"] = vibration;
  if (isfinite(tilt)) doc["tilt"] = tilt;
  if (isfinite(battery)) doc["battery"] = battery;
  if (isfinite(soil)) doc["soil_moisture"] = soil;
  if (isfinite(tempC)) doc["temperature"] = tempC;
  String out;
  serializeJson(doc, out);
  return out;
}

static const char* wifiStatusText(wl_status_t st) {
  switch (st) {
    case WL_IDLE_STATUS: return "idle";
    case WL_NO_SSID_AVAIL: return "no-ssid";
    case WL_SCAN_COMPLETED: return "scan-done";
    case WL_CONNECTED: return "connected";
    case WL_CONNECT_FAILED: return "failed";
    case WL_CONNECTION_LOST: return "lost";
    case WL_DISCONNECTED: return "disconnected";
    default: return "unknown";
  }
}

static void wifiKick(uint32_t now) {
  wifiLastAttemptMs = now;
  wifiAttemptCount++;
  WiFi.disconnect();
  delay(50);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("wifi: connect ssid=");
  Serial.print(WIFI_SSID);
  Serial.print(" attempt=");
  Serial.println(wifiAttemptCount);
}

static void wifiTick(uint32_t now) {
  wl_status_t st = WiFi.status();
  if (st != wifiLastStatus) {
    wifiLastStatus = st;
    Serial.print("wifi: status=");
    Serial.println(wifiStatusText(st));
    if (st == WL_CONNECTED) {
      Serial.print("wifi: ip=");
      Serial.print(WiFi.localIP());
      Serial.print(" rssi=");
      Serial.println(WiFi.RSSI());
    }
  }

  if (st == WL_CONNECTED) return;

  if ((uint32_t)(now - wifiLastAttemptMs) >= 10000) {
    wifiKick(now);
    return;
  }

  if ((uint32_t)(now - wifiLastStatusPrintMs) >= 5000) {
    wifiLastStatusPrintMs = now;
    Serial.print("wifi: waiting status=");
    Serial.println(wifiStatusText(st));
  }
}

static void postToServer(const String& payload) {
  if (WiFi.status() != WL_CONNECTED) return;
  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(15000);
  HTTPClient http;
  if (!http.begin(client, SERVER_URL)) return;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-API-KEY", API_KEY);
  int code = http.POST(payload);
  Serial.print("post: ");
  Serial.print(code);
  Serial.print(" dev=");
  Serial.print(DEVICE_ID);
  Serial.print(" ip=");
  Serial.println(WiFi.localIP());
  http.end();
}

void setup() {
  Serial.begin(115200);
  Serial.setDebugOutput(false);
  delay(200);
  Serial.println();
  Serial.println("ORION NODE 006 SIMULATOR");
  Serial.println("serial_baud=115200");
  Serial.println();
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);

  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);

  pinMode(ULTRASONIC_TRIG_PIN, OUTPUT);
  pinMode(ULTRASONIC_ECHO_PIN, INPUT);

  pinMode(VIB_DO_PIN, INPUT_PULLUP);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);

#if ENABLE_MPU6050
  mpuOk = mpu.begin();
#endif

  if (ENABLE_VIB_DIGITAL) {
    attachInterrupt(digitalPinToInterrupt(VIB_DO_PIN), vibIsr, FALLING);
  }

  wifiKick(millis());
}

void loop() {
  uint32_t now = millis();
  if ((uint32_t)(now - lastLoopMs) < LOOP_INTERVAL_MS) return;
  lastLoopMs = now;

  wifiTick(now);

  if ((uint32_t)(now - lastBlinkMs) >= 1000) {
    lastBlinkMs = now;
    ledOn = !ledOn;
    digitalWrite(LED_PIN, ledOn ? LOW : HIGH);
  }

  if ((uint32_t)(now - lastPostMs) < POST_INTERVAL_MS) return;
  lastPostMs = now;

  float waterLevel = readWaterLevelCm();
  float vibration = readVibrationValue();
  float tilt = readTiltDeg();
  float battery = readBatteryPct();
  float soil = readSoilMoisturePct();
  float tempC = readTemperatureC();

  Serial.print("sim: water=");
  Serial.print(isfinite(waterLevel) ? waterLevel : -1.0f, 1);
  Serial.print(" soil=");
  Serial.print(isfinite(soil) ? soil : -1.0f, 1);
  Serial.print(" tilt=");
  Serial.print(isfinite(tilt) ? tilt : -1.0f, 2);
  Serial.print(" batt=");
  Serial.print(isfinite(battery) ? battery : -1.0f, 1);
  Serial.print(" temp=");
  Serial.print(isfinite(tempC) ? tempC : -100.0f, 1);
  Serial.print(" wifi=");
  Serial.println(WiFi.status() == WL_CONNECTED ? "up" : "down");

  String payload = buildPayload(waterLevel, vibration, tilt, battery, soil, tempC);
  postToServer(payload);
}

