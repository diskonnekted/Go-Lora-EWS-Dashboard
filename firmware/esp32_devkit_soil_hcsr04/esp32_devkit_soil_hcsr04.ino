/*
 * ORION SENSOR FIRMWARE (ESP32 DevKit V1)
 * =======================================
 * Features:
 * 1. Water Level Monitoring (HC-SR04)
 * 2. Soil Moisture Monitoring (Analog Sensor)
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <Wire.h>
#include <math.h>
#include <VL53L1X.h>

// ==========================================
// 1. CONFIGURATION
// ==========================================

// --- Server Settings ---
static const char* WIFI_SSID = "BARU";
static const char* WIFI_PASS = "12345678";

char serverUrl[120] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[64] = "YOUR_SECURE_KEY";
char deviceId[32] = "ORION_RIVERGUARD_01";

static const int I2C_SDA_PIN = 21;
static const int I2C_SCL_PIN = 22;

static const uint8_t MPU6050_ADDR = 0x68;

static const uint32_t LOOP_INTERVAL_MS = 250;
static const uint32_t POST_INTERVAL_MS = 5000;
static const uint32_t SOFTAP_RETRY_MS = 30UL * 60UL * 1000UL;
static const bool SERIAL_DEBUG = true;
static uint32_t lastSerialMs = 0;
static uint32_t lastSensorRecoverMs = 0;
static uint32_t lastI2cDiagMs = 0;
static uint16_t tofFailStreak = 0;
static uint16_t mpuFailStreak = 0;
static const uint32_t SENSOR_RECOVER_MS = 15000;
static const uint16_t FAIL_STREAK_TRIGGER = 40;

static const float SENSOR_TO_BOTTOM_CM = 300.0f;
static const float WATER_ALARM_DISTANCE_CM = 50.0f;
static const int RELAY_PIN = 25;
static const int RELAY_ACTIVE_LEVEL = LOW;
static const int TRIGGER_PIN = 0;
static const uint32_t TRIGGER_HOLD_MS = 3000;
static const float MPU_ACCEL_LSB_PER_G = 16384.0f;
static const float VIB_EMA_ALPHA = 0.15f;
static const uint16_t TILT_CAL_SAMPLES = 250;
static const uint16_t TILT_CAL_DELAY_MS = 10;

Preferences preferences;
Preferences tiltPrefs;
VL53L1X tof;

static bool shouldSaveConfig = false;

static bool tofOk = false;
static uint32_t lastLoopMs = 0;
static uint32_t lastPostMs = 0;
static uint32_t lastOkMs = 0;

static float lastAccelMagG = 1.0f;
static float vibEmaG = 0.0f;
static bool tiltBaselineValid = false;
static float tiltBaselinePitchDeg = 0.0f;
static float tiltBaselineRollDeg = 0.0f;

static void saveConfigCallback() {
  shouldSaveConfig = true;
}

static void relaySet(bool closed) {
  const int level = closed ? RELAY_ACTIVE_LEVEL : (RELAY_ACTIVE_LEVEL == LOW ? HIGH : LOW);
  digitalWrite(RELAY_PIN, level);
}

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

static void mpuWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(MPU6050_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission(true);
}

static void i2cBusRecover() {
  pinMode(I2C_SCL_PIN, OUTPUT_OPEN_DRAIN);
  pinMode(I2C_SDA_PIN, OUTPUT_OPEN_DRAIN);
  digitalWrite(I2C_SCL_PIN, HIGH);
  digitalWrite(I2C_SDA_PIN, HIGH);
  delay(2);

  pinMode(I2C_SDA_PIN, INPUT_PULLUP);
  pinMode(I2C_SCL_PIN, INPUT_PULLUP);
  delay(2);

  if (digitalRead(I2C_SDA_PIN) == LOW) {
    pinMode(I2C_SCL_PIN, OUTPUT_OPEN_DRAIN);
    digitalWrite(I2C_SCL_PIN, HIGH);
    for (int i = 0; i < 16; i++) {
      digitalWrite(I2C_SCL_PIN, LOW);
      delayMicroseconds(5);
      digitalWrite(I2C_SCL_PIN, HIGH);
      delayMicroseconds(5);
    }
    pinMode(I2C_SCL_PIN, INPUT_PULLUP);
  }

  Wire.end();
  delay(5);
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(100000);
}

static void i2cQuickScan() {
  if (!SERIAL_DEBUG) return;
  Serial.println("i2c: scanning...");
  int found = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission(true) == 0) {
      Serial.print("i2c: found 0x");
      Serial.println(addr, HEX);
      found++;
    }
    delay(2);
  }
  if (found == 0) Serial.println("i2c: no devices found");
}

static bool i2cReadReg8_16(uint8_t addr, uint16_t reg, uint8_t& out) {
  Wire.beginTransmission(addr);
  Wire.write((uint8_t)(reg >> 8));
  Wire.write((uint8_t)(reg & 0xFF));
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)addr, 1, true) != 1) return false;
  out = Wire.read();
  return true;
}

static void initSensors() {
  Wire.end();
  delay(5);
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(100000);
  delay(10);

  i2cQuickScan();

  mpuWrite(0x6B, 0x00);
  mpuWrite(0x1C, 0x00);
  mpuWrite(0x1B, 0x00);
  delay(250);
  if (!nvsLoadTiltBaseline()) {
    calibrateTiltBaseline();
  }

  tof.setTimeout(500);
  uint8_t vlModel = 0, vlModule = 0, vlRev = 0;
  bool vlIdOk = i2cReadReg8_16(0x29, 0x010F, vlModel) && i2cReadReg8_16(0x29, 0x0110, vlModule) && i2cReadReg8_16(0x29, 0x0111, vlRev);
  if (SERIAL_DEBUG) {
    if (vlIdOk) {
      Serial.print("vl53: id model=0x");
      Serial.print(vlModel, HEX);
      Serial.print(" module=0x");
      Serial.print(vlModule, HEX);
      Serial.print(" rev=0x");
      Serial.println(vlRev, HEX);
    } else {
      Serial.println("vl53: id read fail");
    }
  }

  tofOk = false;
  for (int attempt = 0; attempt < 3 && !tofOk; attempt++) {
    delay(120);
    tofOk = tof.init();
    if (!tofOk) tofOk = tof.init(false);
    if (SERIAL_DEBUG) {
      Serial.print("vl53: init attempt ");
      Serial.print(attempt + 1);
      Serial.print(" -> ");
      Serial.println(tofOk ? "ok" : "fail");
    }
  }
  if (tofOk) {
    tof.setDistanceMode(VL53L1X::Long);
    tof.setMeasurementTimingBudget(50000);
    tof.startContinuous(50);
  }
  if (SERIAL_DEBUG) Serial.println(tofOk ? "vl53l1x: ready" : "vl53l1x: init failed");
}

static bool mpuReadRaw(int16_t& ax, int16_t& ay, int16_t& az, int16_t& gx, int16_t& gy, int16_t& gz) {
  Wire.beginTransmission(MPU6050_ADDR);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  const uint8_t toRead = 14;
  uint8_t got = Wire.requestFrom(MPU6050_ADDR, toRead, true);
  if (got != toRead) return false;

  ax = (int16_t)((Wire.read() << 8) | Wire.read());
  ay = (int16_t)((Wire.read() << 8) | Wire.read());
  az = (int16_t)((Wire.read() << 8) | Wire.read());
  Wire.read();
  Wire.read();
  gx = (int16_t)((Wire.read() << 8) | Wire.read());
  gy = (int16_t)((Wire.read() << 8) | Wire.read());
  gz = (int16_t)((Wire.read() << 8) | Wire.read());
  return true;
}

static float clampf(float v, float lo, float hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

static float rad2deg(float r) {
  return r * 57.29577951308232f;
}

static void computePitchRollDeg(float axG, float ayG, float azG, float& pitchDeg, float& rollDeg) {
  pitchDeg = rad2deg(atan2f(axG, sqrtf(ayG * ayG + azG * azG)));
  rollDeg = rad2deg(atan2f(ayG, sqrtf(axG * axG + azG * azG)));
}

static float computeTiltDeg(float pitchDeg, float rollDeg) {
  if (!tiltBaselineValid) {
    const float tiltAbs = fmaxf(fabsf(pitchDeg), fabsf(rollDeg));
    return tiltAbs;
  }
  const float dp = pitchDeg - tiltBaselinePitchDeg;
  const float dr = rollDeg - tiltBaselineRollDeg;
  const float tiltRel = fmaxf(fabsf(dp), fabsf(dr));
  return tiltRel;
}

static bool nvsLoadTiltBaseline() {
  if (!tiltPrefs.begin("tilt", true)) return false;
  const bool valid = tiltPrefs.getBool("valid", false);
  if (!valid) {
    tiltPrefs.end();
    return false;
  }
  const float pitch = tiltPrefs.getFloat("pitch", 0.0f);
  const float roll = tiltPrefs.getFloat("roll", 0.0f);
  tiltPrefs.end();
  if (!isfinite(pitch) || !isfinite(roll)) return false;
  tiltBaselinePitchDeg = pitch;
  tiltBaselineRollDeg = roll;
  tiltBaselineValid = true;
  return true;
}

static bool nvsSaveTiltBaseline() {
  if (!tiltBaselineValid) return false;
  if (!tiltPrefs.begin("tilt", false)) return false;
  tiltPrefs.putFloat("pitch", tiltBaselinePitchDeg);
  tiltPrefs.putFloat("roll", tiltBaselineRollDeg);
  tiltPrefs.putBool("valid", true);
  tiltPrefs.end();
  return true;
}

static void calibrateTiltBaseline() {
  float sumPitch = 0.0f;
  float sumRoll = 0.0f;
  uint16_t ok = 0;
  for (uint16_t i = 0; i < TILT_CAL_SAMPLES; i++) {
    int16_t axRaw = 0, ayRaw = 0, azRaw = 0, gxRaw = 0, gyRaw = 0, gzRaw = 0;
    if (mpuReadRaw(axRaw, ayRaw, azRaw, gxRaw, gyRaw, gzRaw)) {
      const float axG = ((float)axRaw) / MPU_ACCEL_LSB_PER_G;
      const float ayG = ((float)ayRaw) / MPU_ACCEL_LSB_PER_G;
      const float azG = ((float)azRaw) / MPU_ACCEL_LSB_PER_G;
      float pitch = 0.0f, roll = 0.0f;
      computePitchRollDeg(axG, ayG, azG, pitch, roll);
      sumPitch += pitch;
      sumRoll += roll;
      ok += 1;
    }
    delay(TILT_CAL_DELAY_MS);
  }
  if (ok > 0) {
    tiltBaselinePitchDeg = sumPitch / ok;
    tiltBaselineRollDeg = sumRoll / ok;
    tiltBaselineValid = true;
    nvsSaveTiltBaseline();
  } else {
    tiltBaselineValid = false;
  }
}

static float computeWaterCmFromDistance(float distanceCm) {
  if (!isfinite(distanceCm)) return NAN;
  const float water = SENSOR_TO_BOTTOM_CM - distanceCm;
  return clampf(water, 0.0f, SENSOR_TO_BOTTOM_CM);
}

static bool wifiEnsureConnected() {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (SERIAL_DEBUG) Serial.println("wifi: disconnected, reconnecting...");
  WiFi.reconnect();
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < 8000) {
    delay(250);
  }
  if (SERIAL_DEBUG && WiFi.status() == WL_CONNECTED) {
    Serial.print("wifi: ip=");
    Serial.println(WiFi.localIP());
  }
  return WiFi.status() == WL_CONNECTED;
}

static void updatePortalHeader(char* buf, size_t buflen) {
  String ip = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : String("-");
  snprintf(buf, buflen,
           "<div style='padding:10px 0;font-weight:700;font-size:16px;'>tipe ews: Orion RiverGuard V.2.0</div>"
           "<div style='padding:0 0 10px 0;color:#666;'>ip address dhcp: %s</div>",
           ip.c_str());
}

static bool startConfigPortalIfNeeded(bool force) {
  static uint32_t lastAttemptMs = 0;
  const uint32_t now = millis();
  if (!force && (now - lastAttemptMs) < 10000) return false;
  lastAttemptMs = now;

  WiFiManager wmPortal;
  char customHtml[256];
  updatePortalHeader(customHtml, sizeof(customHtml));
  WiFiManagerParameter custom_text(customHtml);
  WiFiManagerParameter p_server("server", "Server URL", serverUrl, sizeof(serverUrl));
  WiFiManagerParameter p_api("apikey", "API Key", apiKey, sizeof(apiKey));
  WiFiManagerParameter p_device("deviceid", "Device ID", deviceId, sizeof(deviceId));

  wmPortal.setSaveConfigCallback(saveConfigCallback);
  wmPortal.setConfigPortalTimeout(300);
  wmPortal.setClass("invert");
  wmPortal.setAPStaticIPConfig(IPAddress(192, 168, 8, 8), IPAddress(192, 168, 8, 8), IPAddress(255, 255, 255, 0));
  wmPortal.addParameter(&custom_text);
  wmPortal.addParameter(&p_server);
  wmPortal.addParameter(&p_api);
  wmPortal.addParameter(&p_device);

  bool ok = wmPortal.startConfigPortal("ORION-RiverGuard");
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

  WiFi.mode(WIFI_STA);
  if (WiFi.status() == WL_CONNECTED) {
    lastOkMs = millis();
  }
  WiFi.softAPdisconnect(true);
  return true;
}

static void resetSoftApConfigAndStartPortal() {
  preferences.putString("serverUrl", "");
  preferences.putString("apiKey", "");
  preferences.putString("deviceId", "");
  WiFiManager wm;
  wm.resetSettings();
  WiFi.disconnect(true, true);
  startConfigPortalIfNeeded(true);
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
    const int code = http.POST(payload);
    if (SERIAL_DEBUG) {
      Serial.print("post: ");
      Serial.print(code);
      Serial.print(" device_id=");
      Serial.print(deviceId);
      Serial.print(" url=");
      Serial.println(url);
      if (code > 0) {
        String resp = http.getString();
        if (resp.length()) {
          Serial.print("resp: ");
          Serial.println(resp.substring(0, 160));
        }
      } else {
        Serial.print("post_err: ");
        Serial.println(http.errorToString(code));
      }
    }
    if (code >= 200 && code < 300) lastOkMs = millis();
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
  const int code = http.POST(payload);
  if (SERIAL_DEBUG) {
    Serial.print("post: ");
    Serial.print(code);
    Serial.print(" device_id=");
    Serial.print(deviceId);
    Serial.print(" url=");
    Serial.println(url);
    if (code > 0) {
      String resp = http.getString();
      if (resp.length()) {
        Serial.print("resp: ");
        Serial.println(resp.substring(0, 160));
      }
    } else {
      Serial.print("post_err: ");
      Serial.println(http.errorToString(code));
    }
  }
  if (code >= 200 && code < 300) lastOkMs = millis();
  http.end();
}

void setup() {
  Serial.begin(115200);
  delay(300);
  if (SERIAL_DEBUG) {
    Serial.println("boot: Orion RiverGuard V.2.0");
    Serial.println("serial: 115200");
    Serial.println("diag: send 'i' to scan i2c, 'b' bus recover, 'r' reinit sensors");
  }

  pinMode(RELAY_PIN, OUTPUT);
  relaySet(false);
  pinMode(TRIGGER_PIN, INPUT_PULLUP);

  preferences.begin("ews-config", false);
  if (preferences.getString("serverUrl", "").length() > 0) {
    String s = preferences.getString("serverUrl", "");
    s.toCharArray(serverUrl, sizeof(serverUrl));
  }
  if (preferences.getString("apiKey", "").length() > 0) {
    String s = preferences.getString("apiKey", "");
    s.toCharArray(apiKey, sizeof(apiKey));
  }
  if (preferences.getString("deviceId", "").length() > 0) {
    String s = preferences.getString("deviceId", "");
    s.toCharArray(deviceId, sizeof(deviceId));
  }
  sanitizeUrl(serverUrl, sizeof(serverUrl));
  sanitizeText(apiKey, sizeof(apiKey));
  sanitizeText(deviceId, sizeof(deviceId));

  uint32_t holdStart = millis();
  while (digitalRead(TRIGGER_PIN) == LOW && (millis() - holdStart) < TRIGGER_HOLD_MS) {
    delay(10);
  }
  if (digitalRead(TRIGGER_PIN) == LOW) {
    if (SERIAL_DEBUG) Serial.println("cfg: manual reset");
    resetSoftApConfigAndStartPortal();
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  if (SERIAL_DEBUG) Serial.println("wifi: connecting");
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < 15000) {
    delay(500);
    if (SERIAL_DEBUG) Serial.print(".");
  }
  if (SERIAL_DEBUG) Serial.println();

  if (SERIAL_DEBUG) {
    Serial.print("cfg: device_id=");
    Serial.println(deviceId);
    Serial.print("cfg: serverUrl=");
    Serial.println(serverUrl);
  }

  if (WiFi.status() != WL_CONNECTED) {
    if (SERIAL_DEBUG) Serial.println("cfg: starting portal (no wifi)");
    startConfigPortalIfNeeded(true);
  }
  if (WiFi.status() == WL_CONNECTED) lastOkMs = millis();

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(100000);
  initSensors();

  lastLoopMs = millis();
  lastPostMs = millis();
  lastSerialMs = millis();
  lastSensorRecoverMs = millis();
  lastI2cDiagMs = millis();
}

void loop() {
  const uint32_t now = millis();
  static uint32_t triggerPressStart = 0;

  if (WiFi.status() != WL_CONNECTED) {
    if ((now - lastOkMs) >= SOFTAP_RETRY_MS) {
      startConfigPortalIfNeeded(true);
    } else {
      wifiEnsureConnected();
    }
  }

  if (now - lastLoopMs < LOOP_INTERVAL_MS) return;
  lastLoopMs = now;

  float distanceCm = NAN;
  if (tofOk && tof.dataReady()) {
    uint16_t mm = tof.read();
    if (!tof.timeoutOccurred() && mm > 0) distanceCm = mm / 10.0f;
  }

  int16_t axRaw = 0, ayRaw = 0, azRaw = 0, gxRaw = 0, gyRaw = 0, gzRaw = 0;
  const bool mpuOk = mpuReadRaw(axRaw, ayRaw, azRaw, gxRaw, gyRaw, gzRaw);

  float tiltDeg = NAN;
  float vibrationG = NAN;
  float accelMagG = lastAccelMagG;
  float pitch = NAN;
  float roll = NAN;
  float jerk = NAN;
  if (mpuOk) {
    const float axG = ((float)axRaw) / MPU_ACCEL_LSB_PER_G;
    const float ayG = ((float)ayRaw) / MPU_ACCEL_LSB_PER_G;
    const float azG = ((float)azRaw) / MPU_ACCEL_LSB_PER_G;
    accelMagG = sqrtf(axG * axG + ayG * ayG + azG * azG);
    computePitchRollDeg(axG, ayG, azG, pitch, roll);
    tiltDeg = computeTiltDeg(pitch, roll);
    jerk = fabsf(accelMagG - lastAccelMagG);
    vibEmaG = (VIB_EMA_ALPHA * jerk) + ((1.0f - VIB_EMA_ALPHA) * vibEmaG);
    vibrationG = vibEmaG;
    lastAccelMagG = accelMagG;
  }

  if (!isfinite(distanceCm)) tofFailStreak++; else tofFailStreak = 0;
  if (!mpuOk) mpuFailStreak++; else mpuFailStreak = 0;

  const bool waterAlarm = isfinite(distanceCm) && (distanceCm <= WATER_ALARM_DISTANCE_CM);
  relaySet(waterAlarm);

  if (SERIAL_DEBUG && (now - lastI2cDiagMs) >= 10000 && (!tofOk || !mpuOk)) {
    lastI2cDiagMs = now;
    Serial.print("i2c: sda=");
    Serial.print(digitalRead(I2C_SDA_PIN));
    Serial.print(" scl=");
    Serial.print(digitalRead(I2C_SCL_PIN));
    Serial.print(" tofOk=");
    Serial.print(tofOk ? "1" : "0");
    Serial.print(" mpuOk=");
    Serial.println(mpuOk ? "1" : "0");
    i2cQuickScan();
  }

  if ((tofFailStreak >= FAIL_STREAK_TRIGGER || mpuFailStreak >= FAIL_STREAK_TRIGGER) && (now - lastSensorRecoverMs) >= SENSOR_RECOVER_MS) {
    if (SERIAL_DEBUG) {
      Serial.print("sensor: recover start tofFail=");
      Serial.print(tofFailStreak);
      Serial.print(" mpuFail=");
      Serial.println(mpuFailStreak);
    }
    lastSensorRecoverMs = now;
    tofFailStreak = 0;
    mpuFailStreak = 0;
    i2cBusRecover();
    initSensors();
  }

  if (Serial.available()) {
    const int c = Serial.read();
    if (c == 'i' || c == 'I') i2cQuickScan();
    if (c == 'b' || c == 'B') {
      if (SERIAL_DEBUG) Serial.println("i2c: bus recover");
      i2cBusRecover();
      initSensors();
    }
    if (c == 'r' || c == 'R') {
      if (SERIAL_DEBUG) Serial.println("sensor: reinit");
      initSensors();
    }
    if (c == 'p' || c == 'P') {
      if (SERIAL_DEBUG) Serial.println("cfg: portal start");
      startConfigPortalIfNeeded(true);
    }
    if (c == 'z' || c == 'Z') {
      if (SERIAL_DEBUG) Serial.println("cfg: portal reset");
      resetSoftApConfigAndStartPortal();
    }
    if (c == 'c' || c == 'C') calibrateTiltBaseline();
    if (c == 'x' || c == 'X') {
      tiltBaselineValid = false;
      if (!tiltPrefs.begin("tilt", false)) return;
      tiltPrefs.putBool("valid", false);
      tiltPrefs.end();
      if (SERIAL_DEBUG) Serial.println("tilt: baseline cleared");
    }
  }

  if (digitalRead(TRIGGER_PIN) == LOW) {
    if (triggerPressStart == 0) triggerPressStart = now;
    if ((now - triggerPressStart) >= TRIGGER_HOLD_MS) {
      if (SERIAL_DEBUG) Serial.println("cfg: manual reset");
      resetSoftApConfigAndStartPortal();
      triggerPressStart = 0;
    }
  } else {
    triggerPressStart = 0;
  }

  if (SERIAL_DEBUG && (now - lastSerialMs) >= 1000) {
    lastSerialMs = now;
    const float waterCm = isfinite(distanceCm) ? computeWaterCmFromDistance(distanceCm) : NAN;
    Serial.print("dist_cm=");
    if (isfinite(distanceCm)) Serial.print(distanceCm, 1); else Serial.print("nan");
    Serial.print(" water_cm=");
    if (isfinite(waterCm)) Serial.print(waterCm, 1); else Serial.print("nan");
    Serial.print(" tilt_deg=");
    if (isfinite(tiltDeg)) Serial.print(tiltDeg, 1); else Serial.print("nan");
    Serial.print(" vib=");
    if (isfinite(vibrationG)) Serial.print(vibrationG, 3); else Serial.print("nan");
    Serial.print(" tofOk=");
    Serial.print(tofOk ? "1" : "0");
    Serial.print(" mpuOk=");
    Serial.print(mpuOk ? "1" : "0");
    Serial.print(" wifi=");
    Serial.println(WiFi.status() == WL_CONNECTED ? "up" : "down");
  }

  if (now - lastPostMs >= POST_INTERVAL_MS) {
    lastPostMs = now;
    const float waterCm = isfinite(distanceCm) ? computeWaterCmFromDistance(distanceCm) : NAN;
    StaticJsonDocument<256> doc;
    doc["device_id"] = deviceId;
    doc["distance_cm"] = isfinite(distanceCm) ? distanceCm : 0.0;
    doc["water_level"] = isfinite(waterCm) ? waterCm : 0.0;
    doc["tilt"] = isfinite(tiltDeg) ? tiltDeg : 0.0;
    doc["vibration"] = isfinite(vibrationG) ? vibrationG : 0.0;
    doc["battery"] = 100;
    doc["lat"] = 0.0;
    doc["lon"] = 0.0;
    String payload;
    serializeJson(doc, payload);
    postToServer(payload);
  }
}
