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
static const char* DEVICE_ID = "ORION-NODE-007";

static const bool ENABLE_BMP280 = false;
static const bool ENABLE_MPU6050 = false;
static const bool ENABLE_VL53L1X = false;
static const bool ENABLE_ROTARY = false;

static const int I2C_SDA_PIN = 4;
static const int I2C_SCL_PIN = 5;

static const int VL53_XSHUT_PIN = 16;

static const int ENC_A_PIN = 14;
static const int ENC_B_PIN = 12;
static const int ENC_SW_PIN = 13;
static const uint32_t ENC_DEBOUNCE_US = 1500;
static const uint32_t ENC_SW_DEBOUNCE_MS = 250;
static const int ENC_PPR = 20;
static const float WHEEL_CIRC_MM = 100.0f;

static const int LED_PIN = 2;

static uint32_t lastLoopMs = 0;
static uint32_t lastPostMs = 0;
static uint32_t lastBlinkMs = 0;
static bool ledOn = false;

static uint32_t wifiLastAttemptMs = 0;
static uint32_t wifiLastStatusPrintMs = 0;
static wl_status_t wifiLastStatus = WL_IDLE_STATUS;
static uint32_t wifiAttemptCount = 0;

static volatile int32_t encCount = 0;
static volatile uint32_t encLastUs = 0;
static volatile uint8_t encLastA = 1;
static int32_t encZeroOffset = 0;
static uint32_t lastZeroMs = 0;

#if ENABLE_BMP280
  #include <Adafruit_BMP280.h>
  Adafruit_BMP280 bmp;
  static bool bmpOk = false;
#endif

#if ENABLE_MPU6050
  #include <Adafruit_MPU6050.h>
  #include <Adafruit_Sensor.h>
  Adafruit_MPU6050 mpu;
  static bool mpuOk = false;
#endif

#if ENABLE_VL53L1X
  #include <Adafruit_VL53L1X.h>
  Adafruit_VL53L1X vl53;
  static bool vl53Ok = false;
#endif

static float simWave(float base, float amp, float periodMs, float phase) {
  float t = (float)millis() / periodMs;
  return base + amp * sinf(2.0f * 3.1415926f * t + phase);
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

static void IRAM_ATTR encIsr() {
  uint32_t us = micros();
  if ((uint32_t)(us - encLastUs) < ENC_DEBOUNCE_US) return;
  encLastUs = us;
  uint8_t a = (uint8_t)digitalRead(ENC_A_PIN);
  uint8_t b = (uint8_t)digitalRead(ENC_B_PIN);
  if (a == encLastA) return;
  encLastA = a;
  int dir = (a == b) ? -1 : 1;
  encCount += dir;
}

static float readDistanceCm() {
  int32_t cnt;
  noInterrupts();
  cnt = encCount;
  interrupts();
  float mm = ((float)(cnt - encZeroOffset) * WHEEL_CIRC_MM / (float)ENC_PPR);
  return mm / 10.0f;
}

static float readTiltDeg() {
  if (!ENABLE_MPU6050) {
    float v = simWave(2.3f, 0.18f, 90000.0f, 0.4f) + simWave(0.0f, 0.10f, 14000.0f, 2.1f);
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

static float readWaterLevelCm() {
  if (!ENABLE_VL53L1X) {
    float v = simWave(235.0f, 3.0f, 70000.0f, 1.0f) + simWave(0.0f, 1.2f, 16000.0f, 2.6f);
    if (v < 0) v = 0;
    return v;
  }

#if ENABLE_VL53L1X
  if (!vl53Ok) return NAN;
  if (!vl53.dataReady()) return NAN;
  int16_t mm = vl53.distance();
  vl53.clearInterrupt();
  if (mm <= 0) return NAN;
  float distCm = (float)mm / 10.0f;
  float level = 1000.0f - distCm;
  if (level < 0) level = 0;
  return level;
#else
  return NAN;
#endif
}

static float readBatteryPct() {
  float v = simWave(92.0f, 0.5f, 300000.0f, 2.2f);
  if (v < 0) v = 0;
  if (v > 100) v = 100;
  return v;
}

static float readSoilMoisturePct() {
  float v = simWave(42.0f, 1.2f, 90000.0f, 1.7f) + simWave(0.0f, 0.6f, 17000.0f, 0.3f);
  if (v < 0) v = 0;
  if (v > 100) v = 100;
  return v;
}

static float readTemperatureC() {
  float v = simWave(28.2f, 0.25f, 110000.0f, 0.1f) + simWave(0.0f, 0.15f, 22000.0f, 1.3f);
  return v;
}

static void readBMP(float& outTempC, float& outPressureHpa, float& outAltM) {
  if (!ENABLE_BMP280) {
    outTempC = simWave(28.0f, 0.2f, 140000.0f, 0.6f);
    outPressureHpa = simWave(1008.0f, 0.8f, 180000.0f, 1.4f);
    outAltM = simWave(250.0f, 0.4f, 200000.0f, 0.2f);
    return;
  }

#if ENABLE_BMP280
  if (!bmpOk) {
    outTempC = NAN;
    outPressureHpa = NAN;
    outAltM = NAN;
    return;
  }
  float t = bmp.readTemperature();
  float p = bmp.readPressure() / 100.0f;
  float a = bmp.readAltitude(1013.25f);
  outTempC = t;
  outPressureHpa = p;
  outAltM = a;
#else
  outTempC = NAN;
  outPressureHpa = NAN;
  outAltM = NAN;
#endif
}

static String buildPayload(float waterLevel, float vibration, float tilt, float battery, float soil, float tempC, float distanceCm, float bmpTempC, float bmpPressureHpa, float bmpAltM) {
  StaticJsonDocument<384> doc;
  doc["device_id"] = DEVICE_ID;
  doc["lat"] = 0.0;
  doc["lon"] = 0.0;
  if (isfinite(waterLevel)) doc["water_level"] = waterLevel;
  if (isfinite(vibration)) doc["vibration"] = vibration;
  if (isfinite(tilt)) doc["tilt"] = tilt;
  if (isfinite(battery)) doc["battery"] = battery;
  if (isfinite(soil)) doc["soil_moisture"] = soil;
  if (isfinite(tempC)) doc["temperature"] = tempC;
  if (isfinite(distanceCm)) doc["distance_cm"] = distanceCm;
  if (isfinite(bmpTempC)) doc["bmp_temp_c"] = bmpTempC;
  if (isfinite(bmpPressureHpa)) doc["bmp_pressure_hpa"] = bmpPressureHpa;
  if (isfinite(bmpAltM)) doc["bmp_alt_m"] = bmpAltM;
  String out;
  serializeJson(doc, out);
  return out;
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
  Serial.println("ORION NODE 007 SIMULATOR (BMP+MPU+VL53+ROTARY)");
  Serial.println("serial_baud=115200");
  Serial.println();

  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);

  pinMode(ENC_A_PIN, INPUT_PULLUP);
  pinMode(ENC_B_PIN, INPUT_PULLUP);
  pinMode(ENC_SW_PIN, INPUT_PULLUP);
  encLastA = (uint8_t)digitalRead(ENC_A_PIN);

  if (ENABLE_ROTARY) {
    attachInterrupt(digitalPinToInterrupt(ENC_A_PIN), encIsr, CHANGE);
  }

#if ENABLE_BMP280
  bmpOk = bmp.begin(0x76) || bmp.begin(0x77);
#endif

#if ENABLE_MPU6050
  mpuOk = mpu.begin();
#endif

#if ENABLE_VL53L1X
  pinMode(VL53_XSHUT_PIN, OUTPUT);
  digitalWrite(VL53_XSHUT_PIN, HIGH);
  delay(20);
  vl53Ok = vl53.begin(0x29, &Wire);
  if (vl53Ok) {
    vl53.startRanging();
  }
#endif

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

  if (ENABLE_ROTARY && digitalRead(ENC_SW_PIN) == LOW && (uint32_t)(now - lastZeroMs) >= ENC_SW_DEBOUNCE_MS) {
    lastZeroMs = now;
    noInterrupts();
    encZeroOffset = encCount;
    interrupts();
    Serial.println("rotary: set zero");
  }

  if ((uint32_t)(now - lastPostMs) < POST_INTERVAL_MS) return;
  lastPostMs = now;

  float distanceCm = ENABLE_ROTARY ? readDistanceCm() : (simWave(0.0f, 0.7f, 15000.0f, 0.3f) + simWave(0.0f, 0.2f, 60000.0f, 1.2f));
  float waterLevel = readWaterLevelCm();
  float tilt = readTiltDeg();
  float battery = readBatteryPct();
  float soil = readSoilMoisturePct();
  float tempC = readTemperatureC();
  float bmpTempC, bmpPressureHpa, bmpAltM;
  readBMP(bmpTempC, bmpPressureHpa, bmpAltM);
  float vibration = 0.0f;

  Serial.print("sim: wl=");
  Serial.print(isfinite(waterLevel) ? waterLevel : -1.0f, 1);
  Serial.print(" shift_cm=");
  Serial.print(isfinite(distanceCm) ? distanceCm : -1.0f, 2);
  Serial.print(" tilt=");
  Serial.print(isfinite(tilt) ? tilt : -1.0f, 2);
  Serial.print(" bmpT=");
  Serial.print(isfinite(bmpTempC) ? bmpTempC : -1.0f, 2);
  Serial.print(" bmpP=");
  Serial.print(isfinite(bmpPressureHpa) ? bmpPressureHpa : -1.0f, 1);
  Serial.print(" wifi=");
  Serial.println(WiFi.status() == WL_CONNECTED ? "up" : "down");

  String payload = buildPayload(waterLevel, vibration, tilt, battery, soil, tempC, distanceCm, bmpTempC, bmpPressureHpa, bmpAltM);
  postToServer(payload);
}
