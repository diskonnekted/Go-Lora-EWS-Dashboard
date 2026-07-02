#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <Wire.h>
#include <math.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BMP280.h>
#include <BH1750.h>
#include <VL53L1X.h>
#include <U8g2lib.h>

static const int I2C_SDA_PIN = 21;
static const int I2C_SCL_PIN = 22;

static const int VIB_DO_PIN = 27;
static const int TRIGGER_PIN = 0;
static const uint32_t TRIGGER_HOLD_MS = 3000;

static const uint32_t LOOP_INTERVAL_MS = 50;
static const uint32_t POST_INTERVAL_MS = 5000;
static const uint32_t SOFTAP_RETRY_MS = 30UL * 60UL * 1000UL;
static const bool SERIAL_DEBUG = true;

static const unsigned long vibDebounceUs = 20000;
static volatile unsigned long vibEventCount = 0;
static volatile unsigned long vibLastEdgeUs = 0;
static unsigned long vibPrevLoopEventCount = 0;
static unsigned long vibPrevPostEventCount = 0;

static uint32_t lastLoopMs = 0;
static uint32_t lastPostMs = 0;
static uint32_t lastOkMs = 0;
static uint32_t lastSerialMs = 0;

static float pitch0 = 0.0f;
static float roll0 = 0.0f;
static bool baselineValid = false;

static float pitchEma = 0.0f;
static float rollEma = 0.0f;
static const float ORI_EMA_ALPHA = 0.2f;

Preferences preferences;
static bool shouldSaveConfig = false;

char serverUrl[140] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[80] = "YOUR_SECURE_KEY";
char deviceId[40] = "EWS-ESP32-38PIN-001";

Adafruit_MPU6050 mpu;
static bool mpuOk = false;

Adafruit_BMP280 bmp;
static bool bmpOk = false;

BH1750 lightMeter;
static bool lightOk = false;

VL53L1X tof;
static bool tofOk = false;

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, I2C_SCL_PIN, I2C_SDA_PIN);

static void saveConfigCallback() { shouldSaveConfig = true; }

static void sanitizeText(char* buf, size_t buflen) {
  String s(buf);
  s.trim();
  s.replace("`", "");
  s.replace("\"", "");
  s.replace("'", "");
  s.replace("“", "");
  s.replace("”", "");
  s.replace("‘", "");
  s.replace("’", "");
  s.trim();
  s.toCharArray(buf, buflen);
}

static void sanitizeUrl(char* buf, size_t buflen) {
  sanitizeText(buf, buflen);
  String s(buf);
  int idx = s.indexOf("http://");
  if (idx < 0) idx = s.indexOf("https://");
  if (idx > 0) s = s.substring(idx);
  s.trim();
  s.toCharArray(buf, buflen);
}

static bool startConfigPortal(bool force) {
  static uint32_t lastAttemptMs = 0;
  uint32_t now = millis();
  if (!force && (now - lastAttemptMs) < 10000) return false;
  lastAttemptMs = now;

  WiFiManager wmPortal;
  wmPortal.setSaveConfigCallback(saveConfigCallback);
  wmPortal.setConfigPortalTimeout(300);
  wmPortal.setClass("invert");
  wmPortal.setAPStaticIPConfig(IPAddress(192, 168, 8, 8), IPAddress(192, 168, 8, 8), IPAddress(255, 255, 255, 0));

  WiFiManagerParameter p_server("server", "Server URL", serverUrl, sizeof(serverUrl));
  WiFiManagerParameter p_api("apikey", "API Key", apiKey, sizeof(apiKey));
  WiFiManagerParameter p_device("deviceid", "Device ID", deviceId, sizeof(deviceId));

  wmPortal.addParameter(&p_server);
  wmPortal.addParameter(&p_api);
  wmPortal.addParameter(&p_device);

  bool ok = wmPortal.startConfigPortal("ORION-38PIN");
  if (!ok) return false;

  if (shouldSaveConfig) {
    strcpy(serverUrl, p_server.getValue());
    strcpy(apiKey, p_api.getValue());
    strcpy(deviceId, p_device.getValue());
    sanitizeUrl(serverUrl, sizeof(serverUrl));
    sanitizeText(apiKey, sizeof(apiKey));
    sanitizeText(deviceId, sizeof(deviceId));
    preferences.putString("serverUrl", serverUrl);
    preferences.putString("apiKey", apiKey);
    preferences.putString("deviceId", deviceId);
    shouldSaveConfig = false;
  }

  WiFi.softAPdisconnect(true);
  if (WiFi.status() == WL_CONNECTED) lastOkMs = millis();
  return true;
}

static bool wifiEnsureConnected() {
  if (WiFi.status() == WL_CONNECTED) return true;
  WiFi.reconnect();
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < 8000) {
    delay(250);
  }
  if (WiFi.status() == WL_CONNECTED) lastOkMs = millis();
  return WiFi.status() == WL_CONNECTED;
}

static void postToServer(const String& payload) {
  if (WiFi.status() != WL_CONNECTED) return;
  String url(serverUrl);
  url.trim();
  url.replace("`", "");
  url.replace("\"", "");
  url.replace("'", "");
  url.replace("“", "");
  url.replace("”", "");
  url.replace("‘", "");
  url.replace("’", "");
  url.trim();

  if (url.startsWith("https://")) {
    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(8000);
    HTTPClient http;
    http.begin(client, url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-API-KEY", apiKey);
    http.setTimeout(8000);
    int code = http.POST(payload);
    if (SERIAL_DEBUG) {
      Serial.print("post: ");
      Serial.print(code);
      Serial.print(" url=");
      Serial.println(url);
    }
    http.end();
    return;
  }

  WiFiClient client;
  client.setTimeout(8000);
  HTTPClient http;
  http.begin(client, url);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-API-KEY", apiKey);
  http.setTimeout(8000);
  int code = http.POST(payload);
  if (SERIAL_DEBUG) {
    Serial.print("post: ");
    Serial.print(code);
    Serial.print(" url=");
    Serial.println(url);
  }
  http.end();
}

void IRAM_ATTR onVibEdge() {
  unsigned long nowUs = micros();
  unsigned long lastUs = vibLastEdgeUs;
  if (nowUs - lastUs < vibDebounceUs) return;
  vibLastEdgeUs = nowUs;
  vibEventCount++;
}

static void readMpu(float& outPitchDeg, float& outRollDeg) {
  outPitchDeg = 0.0f;
  outRollDeg = 0.0f;
  if (!mpuOk) return;

  sensors_event_t a, g, t;
  mpu.getEvent(&a, &g, &t);
  float ax = a.acceleration.x;
  float ay = a.acceleration.y;
  float az = a.acceleration.z;

  float roll = atan2f(ay, az) * 180.0f / (float)PI;
  float pitch = atan2f(-ax, sqrtf(ay * ay + az * az)) * 180.0f / (float)PI;

  if (!baselineValid) {
    pitch0 = pitch;
    roll0 = roll;
    baselineValid = true;
    pitchEma = 0.0f;
    rollEma = 0.0f;
  }

  float dp = pitch - pitch0;
  float dr = roll - roll0;

  pitchEma = pitchEma + ORI_EMA_ALPHA * (dp - pitchEma);
  rollEma = rollEma + ORI_EMA_ALPHA * (dr - rollEma);

  outPitchDeg = pitchEma;
  outRollDeg = rollEma;
}

static void drawTilt(float pitchDeg, float rollDeg, float vibHz, bool wifiOk) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x12_tf);

  int16_t cx = 64;
  int16_t cy = 32;
  int16_t halfLen = 52;

  float roll = rollDeg;
  if (roll > 45.0f) roll = 45.0f;
  if (roll < -45.0f) roll = -45.0f;
  float pitch = pitchDeg;
  if (pitch > 30.0f) pitch = 30.0f;
  if (pitch < -30.0f) pitch = -30.0f;

  float rollRad = roll * (float)PI / 180.0f;
  float pitchPx = -pitch * (24.0f / 30.0f);

  float dx = cosf(rollRad) * halfLen;
  float dy = sinf(rollRad) * halfLen;

  int16_t x1 = (int16_t)lroundf(cx - dx);
  int16_t y1 = (int16_t)lroundf(cy - dy + pitchPx);
  int16_t x2 = (int16_t)lroundf(cx + dx);
  int16_t y2 = (int16_t)lroundf(cy + dy + pitchPx);

  u8g2.drawFrame(0, 0, 128, 64);
  u8g2.drawLine(x1, y1, x2, y2);
  u8g2.drawDisc(cx, cy, 2);
  u8g2.drawLine(cx - 10, cy, cx - 3, cy);
  u8g2.drawLine(cx + 3, cy, cx + 10, cy);

  char line1[40];
  snprintf(line1, sizeof(line1), "P:%+.1f R:%+.1f", (double)pitchDeg, (double)rollDeg);
  u8g2.drawStr(4, 12, line1);

  char line2[40];
  snprintf(line2, sizeof(line2), "V:%0.1fHz %s", (double)vibHz, wifiOk ? "WiFi" : "OFF");
  u8g2.drawStr(4, 24, line2);

  u8g2.sendBuffer();
}

static void initSensors() {
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(400000);

  mpuOk = mpu.begin();
  if (mpuOk) {
    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
  }

  bmpOk = bmp.begin(0x76);
  if (!bmpOk) bmpOk = bmp.begin(0x77);
  if (bmpOk) {
    bmp.setSampling(Adafruit_BMP280::MODE_NORMAL, Adafruit_BMP280::SAMPLING_X2, Adafruit_BMP280::SAMPLING_X16, Adafruit_BMP280::FILTER_X16, Adafruit_BMP280::STANDBY_MS_125);
  }

  lightOk = lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE);

  tof.setTimeout(500);
  tofOk = tof.init();
  if (tofOk) {
    tof.setDistanceMode(VL53L1X::Long);
    tof.startContinuous(50);
  }

  u8g2.begin();
  u8g2.setBusClock(400000);
}

void setup() {
  Serial.begin(115200);

  pinMode(TRIGGER_PIN, INPUT_PULLUP);
  pinMode(VIB_DO_PIN, INPUT_PULLUP);

  preferences.begin("ews38", false);
  String su = preferences.getString("serverUrl", serverUrl);
  String ak = preferences.getString("apiKey", apiKey);
  String di = preferences.getString("deviceId", deviceId);
  su.toCharArray(serverUrl, sizeof(serverUrl));
  ak.toCharArray(apiKey, sizeof(apiKey));
  di.toCharArray(deviceId, sizeof(deviceId));
  sanitizeUrl(serverUrl, sizeof(serverUrl));
  sanitizeText(apiKey, sizeof(apiKey));
  sanitizeText(deviceId, sizeof(deviceId));

  initSensors();

  attachInterrupt(digitalPinToInterrupt(VIB_DO_PIN), onVibEdge, FALLING);

  WiFi.mode(WIFI_STA);
  WiFi.begin();

  lastOkMs = millis();
  lastLoopMs = millis();
  lastPostMs = millis();
}

void loop() {
  uint32_t now = millis();

  if (digitalRead(TRIGGER_PIN) == LOW) {
    uint32_t start = millis();
    while (digitalRead(TRIGGER_PIN) == LOW && (millis() - start) < TRIGGER_HOLD_MS) {
      delay(10);
    }
    if (digitalRead(TRIGGER_PIN) == LOW) {
      startConfigPortal(true);
    }
  }

  if (!wifiEnsureConnected() && (now - lastOkMs) > SOFTAP_RETRY_MS) {
    startConfigPortal(false);
  }

  if (now - lastLoopMs >= LOOP_INTERVAL_MS) {
    lastLoopMs = now;

    unsigned long evNow = vibEventCount;
    unsigned long evDelta = evNow - vibPrevLoopEventCount;
    vibPrevLoopEventCount = evNow;
    float vibHz = (1000.0f / (float)LOOP_INTERVAL_MS) * (float)evDelta;

    float pitchDeg = 0.0f;
    float rollDeg = 0.0f;
    readMpu(pitchDeg, rollDeg);

    drawTilt(pitchDeg, rollDeg, vibHz, WiFi.status() == WL_CONNECTED);

    if (SERIAL_DEBUG && (now - lastSerialMs) > 1000) {
      lastSerialMs = now;
      Serial.print("pitch=");
      Serial.print(pitchDeg, 2);
      Serial.print(" roll=");
      Serial.print(rollDeg, 2);
      Serial.print(" vibHz=");
      Serial.print(vibHz, 1);
      Serial.print(" wifi=");
      Serial.println(WiFi.status() == WL_CONNECTED ? "ok" : "off");
    }
  }

  if (now - lastPostMs >= POST_INTERVAL_MS) {
    lastPostMs = now;

    unsigned long evNow = vibEventCount;
    unsigned long evDelta = evNow - vibPrevPostEventCount;
    vibPrevPostEventCount = evNow;
    float vibHz = (1000.0f / (float)POST_INTERVAL_MS) * (float)evDelta;

    float pitchDeg = 0.0f;
    float rollDeg = 0.0f;
    readMpu(pitchDeg, rollDeg);
    float tiltDeg = fabsf(pitchDeg) > fabsf(rollDeg) ? fabsf(pitchDeg) : fabsf(rollDeg);

    float bmpTempC = NAN;
    float bmpPressureHpa = NAN;
    float bmpAltM = NAN;
    if (bmpOk) {
      bmpTempC = bmp.readTemperature();
      bmpPressureHpa = bmp.readPressure() / 100.0f;
      bmpAltM = bmp.readAltitude(1013.25f);
    }

    float lux = NAN;
    if (lightOk) {
      lux = (float)lightMeter.readLightLevel();
    }

    float distanceCm = NAN;
    if (tofOk) {
      uint16_t mm = tof.read();
      distanceCm = (mm > 0) ? ((float)mm / 10.0f) : NAN;
    }

    StaticJsonDocument<384> doc;
    doc["device_id"] = deviceId;
    doc["lat"] = 0.0;
    doc["lon"] = 0.0;
    doc["vibration"] = vibHz;
    doc["tilt"] = tiltDeg;
    if (!isnan(bmpTempC)) doc["bmp_temp_c"] = bmpTempC;
    if (!isnan(bmpPressureHpa)) doc["bmp_pressure_hpa"] = bmpPressureHpa;
    if (!isnan(bmpAltM)) doc["bmp_alt_m"] = bmpAltM;
    if (!isnan(lux)) doc["light_lux"] = lux;
    if (!isnan(distanceCm)) doc["distance_cm"] = distanceCm;

    String payload;
    serializeJson(doc, payload);
    postToServer(payload);
  }
}
