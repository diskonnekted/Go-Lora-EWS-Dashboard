#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <Wire.h>
#include <math.h>
#include <VL53L1X.h>

static const char* WIFI_SSID = "BARU";
static const char* WIFI_PASS = "12345678";
static const char* SERVER_URL = "http://192.168.1.16/sungai/api/ews/push";
static const char* DEVICE_ID = "EWS-VL53-MPU-001";

static const int I2C_SDA_PIN = 21;
static const int I2C_SCL_PIN = 22;

static const int RELAY_PIN = 25;
static const int RELAY_ACTIVE_LEVEL = LOW;

static const uint8_t MPU6050_ADDR = 0x68;

static const uint32_t LOOP_INTERVAL_MS = 250;
static const uint32_t POST_INTERVAL_MS = 5000;

static const float SENSOR_TO_BOTTOM_CM = 200.0f;
static const float WATER_ALARM_DISTANCE_CM = 20.0f;

static const float VIBRATION_HARD_G = 0.35f;
static const uint32_t VIBRATION_HOLD_MS = 5000;
static const float TILT_DEG_SCALE = 1.0f;
static const uint16_t TILT_CALIBRATION_SAMPLES = 250;
static const uint16_t TILT_CALIBRATION_DELAY_MS = 10;
static const bool TILT_NVS_ENABLED = true;
static const bool SERIAL_DEBUG = true;

static const float MPU_ACCEL_LSB_PER_G = 16384.0f;

VL53L1X tof;
static bool tofOk = false;

static uint32_t lastLoopMs = 0;
static uint32_t lastPostMs = 0;

static float lastAccelMagG = 1.0f;
static float vibEmaG = 0.0f;
static const float VIB_EMA_ALPHA = 0.15f;

static uint32_t vibrationLatchUntilMs = 0;
static uint32_t lastSerialMs = 0;

static bool tiltBaselineValid = false;
static float tiltBaselinePitchDeg = 0.0f;
static float tiltBaselineRollDeg = 0.0f;

static Preferences prefs;

static void relaySet(bool closed) {
  const int level = closed ? RELAY_ACTIVE_LEVEL : (RELAY_ACTIVE_LEVEL == LOW ? HIGH : LOW);
  digitalWrite(RELAY_PIN, level);
}

static void mpuWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(MPU6050_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission(true);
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
    return tiltAbs * TILT_DEG_SCALE;
  }
  const float dp = pitchDeg - tiltBaselinePitchDeg;
  const float dr = rollDeg - tiltBaselineRollDeg;
  const float tiltRel = fmaxf(fabsf(dp), fabsf(dr));
  return tiltRel * TILT_DEG_SCALE;
}

static bool nvsLoadTiltBaseline() {
  if (!TILT_NVS_ENABLED) return false;
  if (!prefs.begin("tilt", true)) return false;
  const bool valid = prefs.getBool("valid", false);
  if (!valid) {
    prefs.end();
    return false;
  }
  const float pitch = prefs.getFloat("pitch", 0.0f);
  const float roll = prefs.getFloat("roll", 0.0f);
  prefs.end();
  if (!isfinite(pitch) || !isfinite(roll)) return false;
  tiltBaselinePitchDeg = pitch;
  tiltBaselineRollDeg = roll;
  tiltBaselineValid = true;
  return true;
}

static bool nvsSaveTiltBaseline() {
  if (!TILT_NVS_ENABLED) return false;
  if (!tiltBaselineValid) return false;
  if (!prefs.begin("tilt", false)) return false;
  prefs.putFloat("pitch", tiltBaselinePitchDeg);
  prefs.putFloat("roll", tiltBaselineRollDeg);
  prefs.putBool("valid", true);
  prefs.end();
  return true;
}

static bool nvsClearTiltBaseline() {
  if (!TILT_NVS_ENABLED) return false;
  if (!prefs.begin("tilt", false)) return false;
  prefs.putBool("valid", false);
  prefs.end();
  tiltBaselineValid = false;
  tiltBaselinePitchDeg = 0.0f;
  tiltBaselineRollDeg = 0.0f;
  return true;
}

static void calibrateTiltBaseline() {
  if (SERIAL_DEBUG) Serial.println("tilt: calibrating");
  float sumPitch = 0.0f;
  float sumRoll = 0.0f;
  uint16_t ok = 0;
  for (uint16_t i = 0; i < TILT_CALIBRATION_SAMPLES; i++) {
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
    delay(TILT_CALIBRATION_DELAY_MS);
  }
  if (ok > 0) {
    tiltBaselinePitchDeg = sumPitch / ok;
    tiltBaselineRollDeg = sumRoll / ok;
    tiltBaselineValid = true;
    nvsSaveTiltBaseline();
    if (SERIAL_DEBUG) {
      Serial.print("tilt: baseline pitch=");
      Serial.print(tiltBaselinePitchDeg, 2);
      Serial.print(" roll=");
      Serial.println(tiltBaselineRollDeg, 2);
    }
  } else {
    tiltBaselineValid = false;
    if (SERIAL_DEBUG) Serial.println("tilt: calibration failed");
  }
}

static float computeWaterCmFromDistance(float distanceCm) {
  if (!isfinite(distanceCm)) return NAN;
  const float water = SENSOR_TO_BOTTOM_CM - distanceCm;
  return clampf(water, 0.0f, SENSOR_TO_BOTTOM_CM);
}

static bool wifiEnsureConnected() {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (SERIAL_DEBUG) Serial.println("wifi: reconnecting");
  WiFi.disconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < 15000) {
    delay(250);
  }
  if (SERIAL_DEBUG) {
    if (WiFi.status() == WL_CONNECTED) Serial.println("wifi: connected");
    else Serial.println("wifi: failed");
  }
  return WiFi.status() == WL_CONNECTED;
}

static void postToServer(const String& payload) {
  if (!wifiEnsureConnected()) return;
  const bool isHttps = String(SERVER_URL).startsWith("https://");
  HTTPClient http;
  if (isHttps) {
    WiFiClientSecure client;
    client.setInsecure();
    http.begin(client, SERVER_URL);
  } else {
    WiFiClient client;
    http.begin(client, SERVER_URL);
  }
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(8000);
  const int code = http.POST(payload);
  if (SERIAL_DEBUG) {
    Serial.print("post: ");
    Serial.print(code);
    Serial.print(" -> ");
    Serial.println(SERVER_URL);
    if (code > 0) {
      const String resp = http.getString();
      if (resp.length()) {
        Serial.print("resp: ");
        Serial.println(resp.substring(0, 160));
      }
    } else {
      Serial.print("err: ");
      Serial.println(http.errorToString(code));
    }
  }
  http.end();
}

void setup() {
  Serial.begin(115200);
  delay(300);
  if (SERIAL_DEBUG) {
    const uint32_t start = millis();
    while (!Serial && (millis() - start) < 2000) delay(10);
    Serial.println("boot");
    Serial.print("device: ");
    Serial.println(DEVICE_ID);
    Serial.println("serial: 115200");
    Serial.println("tilt: send 'c' to calibrate, 'x' to clear");
  }

  pinMode(RELAY_PIN, OUTPUT);
  relaySet(false);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  if (SERIAL_DEBUG) Serial.println("wifi: connecting");

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(400000);

  mpuWrite(0x6B, 0x00);
  mpuWrite(0x1C, 0x00);
  mpuWrite(0x1B, 0x00);
  delay(250);
  if (nvsLoadTiltBaseline()) {
    if (SERIAL_DEBUG) {
      Serial.print("tilt: baseline loaded pitch=");
      Serial.print(tiltBaselinePitchDeg, 2);
      Serial.print(" roll=");
      Serial.println(tiltBaselineRollDeg, 2);
    }
  } else {
    if (SERIAL_DEBUG) Serial.println("tilt: no baseline in nvs");
    calibrateTiltBaseline();
  }

  tof.setTimeout(500);
  tofOk = tof.init();
  if (!tofOk) {
    if (SERIAL_DEBUG) Serial.println("vl53l1x: init failed");
  } else {
    tof.setDistanceMode(VL53L1X::Long);
    tof.setMeasurementTimingBudget(50000);
    tof.startContinuous(50);
    if (SERIAL_DEBUG) Serial.println("vl53l1x: ready");
  }

  lastLoopMs = millis();
  lastPostMs = millis();
  lastSerialMs = millis();
  if (SERIAL_DEBUG) Serial.println("setup: ready");
}

void loop() {
  const uint32_t now = millis();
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
  if (mpuOk) {
    const float axG = ((float)axRaw) / MPU_ACCEL_LSB_PER_G;
    const float ayG = ((float)ayRaw) / MPU_ACCEL_LSB_PER_G;
    const float azG = ((float)azRaw) / MPU_ACCEL_LSB_PER_G;
    accelMagG = sqrtf(axG * axG + ayG * ayG + azG * azG);
    float pitch = 0.0f, roll = 0.0f;
    computePitchRollDeg(axG, ayG, azG, pitch, roll);
    tiltDeg = computeTiltDeg(pitch, roll);
    const float jerk = fabsf(accelMagG - lastAccelMagG);
    vibEmaG = (VIB_EMA_ALPHA * jerk) + ((1.0f - VIB_EMA_ALPHA) * vibEmaG);
    vibrationG = vibEmaG;
    lastAccelMagG = accelMagG;
    if (vibEmaG >= VIBRATION_HARD_G) vibrationLatchUntilMs = now + VIBRATION_HOLD_MS;
  }

  if (Serial.available()) {
    const int c = Serial.read();
    if (c == 'c' || c == 'C') calibrateTiltBaseline();
    if (c == 'x' || c == 'X') {
      nvsClearTiltBaseline();
      if (SERIAL_DEBUG) Serial.println("tilt: baseline cleared");
    }
  }

  const bool waterAlarm = isfinite(distanceCm) && (distanceCm <= WATER_ALARM_DISTANCE_CM);
  const bool vibrationAlarm = (int32_t)(vibrationLatchUntilMs - now) > 0;
  relaySet(waterAlarm || vibrationAlarm);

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
    Serial.print(" wifi=");
    Serial.print(WiFi.status() == WL_CONNECTED ? "up" : "down");
    Serial.print(" relay=");
    Serial.println((waterAlarm || vibrationAlarm) ? "on" : "off");
  }

  if (now - lastPostMs >= POST_INTERVAL_MS) {
    lastPostMs = now;

    const float waterCm = isfinite(distanceCm) ? computeWaterCmFromDistance(distanceCm) : NAN;
    const int wifiRssi = (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;

    String payload;
    payload.reserve(320);
    payload += "{";
    payload += "\"id\":\"";
    payload += DEVICE_ID;
    payload += "\",";
    payload += "\"type\":\"flood\",";
    payload += "\"value\":";
    payload += (isfinite(waterCm) ? String(waterCm, 1) : String(0));
    payload += ",";
    payload += "\"sensors\":{";
    payload += "\"waterCm\":";
    payload += (isfinite(waterCm) ? String(waterCm, 1) : String("null"));
    payload += ",";
    payload += "\"distanceCm\":";
    payload += (isfinite(distanceCm) ? String(distanceCm, 1) : String("null"));
    payload += ",";
    payload += "\"tiltDeg\":";
    payload += (isfinite(tiltDeg) ? String(tiltDeg, 1) : String("null"));
    payload += ",";
    payload += "\"vibration\":";
    payload += (isfinite(vibrationG) ? String(vibrationG, 3) : String("null"));
    payload += ",";
    payload += "\"relayClosed\":";
    payload += (waterAlarm || vibrationAlarm) ? "true" : "false";
    payload += "},";
    payload += "\"battery\":100,";
    payload += "\"wifi\":";
    payload += String(wifiRssi);
    payload += "}";

    postToServer(payload);
  }
}
