#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <Wire.h>
#include <TinyGPSPlus.h>
#include <Adafruit_BMP280.h>
#include <BH1750.h>

static const char* WIFI_SSID = "BARU";
static const char* WIFI_PASS = "12345678";

char serverUrl[120] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[64] = "YOUR_SECURE_KEY";
char deviceId[32] = "EWS-LONGSOR-001";

static const uint32_t LOOP_INTERVAL_MS = 50;
static const uint32_t POST_INTERVAL_MS = 5000;
static const uint32_t SOFTAP_RETRY_MS = 30UL * 60UL * 1000UL;

static const int GPS_RX_PIN = 16;
static const int GPS_TX_PIN = 17;
static const uint32_t GPS_BAUD = 9600;

static const int VIB_DO_PIN = 27;
static const int TILT_DO1_PIN = 32;
static const int TILT_DO2_PIN = 33;

static const int TRIGGER_PIN = 0;
static const uint32_t TRIGGER_HOLD_MS = 3000;

static const bool SERIAL_DEBUG = true;

Preferences preferences;
static bool shouldSaveConfig = false;

TinyGPSPlus gps;
HardwareSerial GPS(2);
Adafruit_BMP280 bmp;
BH1750 lightMeter;
static bool bmpOk = false;
static bool lightOk = false;
static bool gpsHomeValid = false;
static double gpsHomeLat = 0.0;
static double gpsHomeLon = 0.0;

static uint32_t lastLoopMs = 0;
static uint32_t lastPostMs = 0;
static uint32_t lastOkMs = 0;
static uint32_t lastSerialMs = 0;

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

static void updatePortalHeader(char* buf, size_t buflen) {
  String ip = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : String("-");
  snprintf(buf, buflen,
           "<div style='padding:10px 0;font-weight:700;font-size:16px;'>tipe ews: Orion RiverGuard V.2.0</div>"
           "<div style='padding:0 0 10px 0;color:#666;'>ip address dhcp: %s</div>",
           ip.c_str());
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

  char customHtml[256];
  updatePortalHeader(customHtml, sizeof(customHtml));
  WiFiManagerParameter custom_text(customHtml);
  WiFiManagerParameter p_server("server", "Server URL", serverUrl, sizeof(serverUrl));
  WiFiManagerParameter p_api("apikey", "API Key", apiKey, sizeof(apiKey));
  WiFiManagerParameter p_device("deviceid", "Device ID", deviceId, sizeof(deviceId));

  wmPortal.addParameter(&custom_text);
  wmPortal.addParameter(&p_server);
  wmPortal.addParameter(&p_api);
  wmPortal.addParameter(&p_device);

  bool ok = wmPortal.startConfigPortal("ORION-LONGSOR");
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
      if (code > 0) {
        String resp = http.getString();
        if (resp.length()) Serial.println(resp.substring(0, 160));
      }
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
    if (code > 0) {
      String resp = http.getString();
      if (resp.length()) Serial.println(resp.substring(0, 160));
    }
  }
  http.end();
}

static const unsigned long vibDebounceUs = 20000;
static volatile unsigned long vibEventCount = 0;
static volatile unsigned long vibLastEdgeUs = 0;
static unsigned long vibPrevEventCount = 0;
static const int vibBuckets = 10;
static uint16_t vibBucket[vibBuckets] = {0};
static int vibBucketIdx = 0;
static unsigned long vibLastBucketMs = 0;
static const int vibSumMax = 40;
static int vibIdleLevel = HIGH;

static const unsigned long tiltDebounceUs = 80000;
static volatile unsigned long tiltLastEdge1Us = 0;
static volatile unsigned long tiltLastEdge2Us = 0;
static volatile unsigned long tiltLastEvent1Us = 0;
static volatile unsigned long tiltLastEvent2Us = 0;
static const unsigned long tiltHoldMs = 1500;
static int tiltIdle1 = HIGH;
static int tiltIdle2 = HIGH;

static int detectIdleLevel(int pin) {
  int highCount = 0;
  for (int i = 0; i < 40; i++) {
    if (digitalRead(pin) == HIGH) highCount++;
    delay(5);
  }
  return (highCount >= 20) ? HIGH : LOW;
}

static int edgeModeFromIdle(int idleLevel) {
  return (idleLevel == HIGH) ? FALLING : RISING;
}

void IRAM_ATTR onVibEdge() {
  unsigned long nowUs = micros();
  unsigned long lastUs = vibLastEdgeUs;
  if (nowUs - lastUs < vibDebounceUs) return;
  vibLastEdgeUs = nowUs;
  vibEventCount++;
}

void IRAM_ATTR onTilt1Edge() {
  unsigned long nowUs = micros();
  unsigned long lastUs = tiltLastEdge1Us;
  if (nowUs - lastUs < tiltDebounceUs) return;
  tiltLastEdge1Us = nowUs;
  tiltLastEvent1Us = nowUs;
}

void IRAM_ATTR onTilt2Edge() {
  unsigned long nowUs = micros();
  unsigned long lastUs = tiltLastEdge2Us;
  if (nowUs - lastUs < tiltDebounceUs) return;
  tiltLastEdge2Us = nowUs;
  tiltLastEvent2Us = nowUs;
}

static int computeVibrationIntensity(unsigned long now) {
  if (now - vibLastBucketMs >= 100) {
    unsigned long delta = vibEventCount - vibPrevEventCount;
    vibPrevEventCount = vibEventCount;
    vibBucketIdx = (vibBucketIdx + 1) % vibBuckets;
    vibBucket[vibBucketIdx] = (uint16_t)delta;
    vibLastBucketMs = now;
  }
  int sum = 0;
  for (int i = 0; i < vibBuckets; i++) sum += vibBucket[i];
  int mapped = map(sum, 0, vibSumMax, 0, 100);
  if (mapped < 0) mapped = 0;
  if (mapped > 100) mapped = 100;
  return mapped;
}

static int computeTiltDeg(unsigned long now) {
  unsigned long t1, t2;
  noInterrupts();
  t1 = tiltLastEvent1Us;
  t2 = tiltLastEvent2Us;
  interrupts();
  bool a = (t1 > 0) && ((now - (t1 / 1000UL)) < tiltHoldMs);
  bool b = (t2 > 0) && ((now - (t2 / 1000UL)) < tiltHoldMs);
  if (a && !b) return 45;
  if (b && !a) return -45;
  if (a && b) return 90;
  return 0;
}

static void resetConfigAndPortal() {
  preferences.putString("serverUrl", "");
  preferences.putString("apiKey", "");
  preferences.putString("deviceId", "");
  WiFiManager wm;
  wm.resetSettings();
  WiFi.disconnect(true, true);
  startConfigPortal(true);
}

void setup() {
  Serial.begin(115200);
  delay(300);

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

  pinMode(TRIGGER_PIN, INPUT_PULLUP);
  uint32_t holdStart = millis();
  while (digitalRead(TRIGGER_PIN) == LOW && (millis() - holdStart) < TRIGGER_HOLD_MS) {
    delay(10);
  }
  if (digitalRead(TRIGGER_PIN) == LOW) {
    resetConfigAndPortal();
  }

  pinMode(VIB_DO_PIN, INPUT_PULLUP);
  pinMode(TILT_DO1_PIN, INPUT_PULLUP);
  pinMode(TILT_DO2_PIN, INPUT_PULLUP);

  vibIdleLevel = detectIdleLevel(VIB_DO_PIN);
  tiltIdle1 = detectIdleLevel(TILT_DO1_PIN);
  tiltIdle2 = detectIdleLevel(TILT_DO2_PIN);

  attachInterrupt(digitalPinToInterrupt(VIB_DO_PIN), onVibEdge, edgeModeFromIdle(vibIdleLevel));
  attachInterrupt(digitalPinToInterrupt(TILT_DO1_PIN), onTilt1Edge, edgeModeFromIdle(tiltIdle1));
  attachInterrupt(digitalPinToInterrupt(TILT_DO2_PIN), onTilt2Edge, edgeModeFromIdle(tiltIdle2));

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < 15000) {
    delay(500);
  }
  if (WiFi.status() != WL_CONNECTED) {
    startConfigPortal(true);
  } else {
    lastOkMs = millis();
  }

  GPS.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  Wire.begin();
  bmpOk = bmp.begin(0x76);
  if (!bmpOk) bmpOk = bmp.begin(0x77);
  lightOk = lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE);

  lastLoopMs = millis();
  lastPostMs = millis();
  lastSerialMs = millis();
}

void loop() {
  const uint32_t now = millis();

  while (GPS.available()) {
    gps.encode(GPS.read());
  }

  if (WiFi.status() != WL_CONNECTED) {
    if ((now - lastOkMs) >= SOFTAP_RETRY_MS) startConfigPortal(true);
    else wifiEnsureConnected();
  }

  if (Serial.available()) {
    int c = Serial.read();
    if (c == 'p' || c == 'P') startConfigPortal(true);
    if (c == 'z' || c == 'Z') resetConfigAndPortal();
  }

  if (now - lastLoopMs < LOOP_INTERVAL_MS) return;
  lastLoopMs = now;

  int vib = computeVibrationIntensity(now);
  int tilt = computeTiltDeg(now);

  uint32_t sats = gps.satellites.isValid() ? gps.satellites.value() : 0;
  float hdop = gps.hdop.isValid() ? gps.hdop.hdop() : 0.0f;
  bool gpsFix = gps.location.isValid() && gps.location.age() < 5000 && sats > 0;
  double lat = gpsFix ? gps.location.lat() : 0.0;
  double lon = gpsFix ? gps.location.lng() : 0.0;
  float speedKmh = (gpsFix && gps.speed.isValid()) ? gps.speed.kmph() : 0.0f;
  float courseDeg = (gpsFix && gps.course.isValid()) ? gps.course.deg() : 0.0f;
  float altM = (gpsFix && gps.altitude.isValid()) ? gps.altitude.meters() : 0.0f;
  float shiftM = 0.0f;
  if (gpsFix && !gpsHomeValid) {
    gpsHomeLat = lat;
    gpsHomeLon = lon;
    gpsHomeValid = true;
  }
  if (gpsFix && gpsHomeValid) {
    shiftM = (float)TinyGPSPlus::distanceBetween(gpsHomeLat, gpsHomeLon, lat, lon);
  }

  float bmpTempC = 0.0f;
  float bmpPressureHpa = 0.0f;
  float bmpAltM = 0.0f;
  if (bmpOk) {
    bmpTempC = bmp.readTemperature();
    bmpPressureHpa = bmp.readPressure() / 100.0f;
    bmpAltM = bmp.readAltitude(1013.25f);
  }
  float lux = lightOk ? lightMeter.readLightLevel() : 0.0f;

  if (SERIAL_DEBUG && (now - lastSerialMs) >= 1000) {
    lastSerialMs = now;
    Serial.print("vib=");
    Serial.print(vib);
    Serial.print(" tilt=");
    Serial.print(tilt);
    Serial.print(" gps_sats=");
    Serial.print(sats);
    Serial.print(" hdop=");
    Serial.print(hdop, 1);
    Serial.print(" fix=");
    Serial.print(gpsFix ? "1" : "0");
    Serial.print(" shift_m=");
    Serial.print(shiftM, 1);
    Serial.print(" bmp=");
    Serial.print(bmpOk ? "1" : "0");
    Serial.print(" lux=");
    Serial.print(lux, 0);
    Serial.print(" wifi=");
    Serial.println(WiFi.status() == WL_CONNECTED ? "up" : "down");
  }

  if (now - lastPostMs >= POST_INTERVAL_MS) {
    lastPostMs = now;
    StaticJsonDocument<256> doc;
    doc["device_id"] = deviceId;
    doc["water_level"] = 0.0;
    doc["vibration"] = vib;
    doc["tilt"] = tilt;
    doc["battery"] = 100;
    doc["lat"] = 0.0;
    doc["lon"] = 0.0;
    doc["gps_lat"] = lat;
    doc["gps_lon"] = lon;
    doc["gps_sats"] = (int)sats;
    doc["gps_hdop"] = hdop;
    doc["gps_alt_m"] = altM;
    doc["gps_speed_kmh"] = speedKmh;
    doc["gps_course_deg"] = courseDeg;
    doc["gps_shift_m"] = shiftM;
    if (bmpOk) {
      doc["bmp_temp_c"] = bmpTempC;
      doc["bmp_pressure_hpa"] = bmpPressureHpa;
      doc["bmp_alt_m"] = bmpAltM;
    }
    if (lightOk) {
      doc["light_lux"] = lux;
    }
    String payload;
    serializeJson(doc, payload);
    postToServer(payload);
  }
}
