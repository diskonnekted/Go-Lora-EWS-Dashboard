#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <math.h>

static const char* WIFI_SSID = "BARU";
static const char* WIFI_PASS = "12345678";

char serverUrl[120] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[64] = "YOUR_SECURE_KEY";
char deviceId[32] = "EWS-SIM-001";

static const uint32_t LOOP_INTERVAL_MS = 50;
static const uint32_t POST_INTERVAL_MS = 2000;
static const uint32_t SOFTAP_RETRY_MS = 30UL * 60UL * 1000UL;

static const int TRIGGER_PIN = 0;
static const uint32_t TRIGGER_HOLD_MS = 3000;
static const bool SERIAL_DEBUG = true;

Preferences preferences;
static bool shouldSaveConfig = false;

static uint32_t lastLoopMs = 0;
static uint32_t lastPostMs = 0;
static uint32_t lastOkMs = 0;
static uint32_t lastSerialMs = 0;

static bool gpsFix = true;
static double gpsHomeLat = -7.388482;
static double gpsHomeLon = 109.742924;
static double gpsLat = gpsHomeLat;
static double gpsLon = gpsHomeLon;
static float gpsShiftM = 0.0f;
static float gpsSpeedKmh = 0.0f;
static float gpsCourseDeg = 0.0f;
static float gpsAltM = 35.0f;
static float gpsHdop = 0.9f;
static int gpsSats = 9;

static float waterDistanceCm = 220.0f;
static float sensorToBottomCm = 300.0f;

static float vibration = 0.02f;
static float tiltDeg = 0.0f;
static float battery = 100.0f;
static float soilMoisture = 0.0f;

static float bmpTempC = 27.5f;
static float bmpPressureHpa = 1008.0f;
static float bmpAltM = 35.0f;
static float lightLux = 120.0f;

static bool alarmHighWater = false;
static bool alarmVibration = false;
static bool alarmTilt = false;
static bool alarmStorm = false;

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

  bool ok = wmPortal.startConfigPortal("ORION-SIM");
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

static void resetConfigAndPortal() {
  preferences.putString("serverUrl", "");
  preferences.putString("apiKey", "");
  preferences.putString("deviceId", "");
  WiFiManager wm;
  wm.resetSettings();
  WiFi.disconnect(true, true);
  startConfigPortal(true);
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

static float clampf(float v, float lo, float hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

static float computeWaterLevel(float distanceCm) {
  float water = sensorToBottomCm - distanceCm;
  return clampf(water, 0.0f, sensorToBottomCm);
}

static void stepSimulation(uint32_t now) {
  float t = now / 1000.0f;

  float baseDistance = 200.0f + 40.0f * sinf(t * 0.12f);
  if (alarmHighWater) baseDistance = 40.0f + 5.0f * sinf(t * 0.6f);
  waterDistanceCm = clampf(baseDistance, 15.0f, 290.0f);

  float vibBase = 0.01f + 0.01f * fabsf(sinf(t * 1.1f));
  if (alarmVibration) vibBase = 0.40f + 0.20f * fabsf(sinf(t * 5.5f));
  vibration = vibBase;

  float tiltBase = 2.0f * sinf(t * 0.25f);
  if (alarmTilt) tiltBase = 25.0f + 10.0f * sinf(t * 0.8f);
  tiltDeg = tiltBase;

  if (alarmStorm) {
    lightLux = 3.0f + 5.0f * fabsf(sinf(t * 0.9f));
    bmpPressureHpa = 996.0f + 4.0f * sinf(t * 0.2f);
  } else {
    lightLux = 120.0f + 600.0f * (0.5f + 0.5f * sinf(t * 0.08f));
    bmpPressureHpa = 1008.0f + 6.0f * sinf(t * 0.15f);
  }

  bmpTempC = 27.0f + 2.0f * sinf(t * 0.05f);
  bmpAltM = 35.0f + 1.5f * sinf(t * 0.04f);

  if (gpsFix) {
    float driftM = 0.2f + 0.8f * (0.5f + 0.5f * sinf(t * 0.07f));
    if (alarmTilt) driftM += 2.0f;
    gpsShiftM = driftM * 60.0f;
    float bearing = fmodf(t * 6.0f, 360.0f);
    gpsCourseDeg = bearing;
    gpsSpeedKmh = 0.2f + 0.4f * fabsf(sinf(t * 0.2f));
    double dLat = (gpsShiftM / 111111.0) * cosf(bearing * 0.0174532925f);
    double dLon = (gpsShiftM / (111111.0 * cos(gpsHomeLat * 0.0174532925))) * sinf(bearing * 0.0174532925f);
    gpsLat = gpsHomeLat + dLat;
    gpsLon = gpsHomeLon + dLon;
    gpsAltM = 35.0f + 2.0f * sinf(t * 0.03f);
    gpsHdop = alarmStorm ? 2.5f : 0.9f;
    gpsSats = alarmStorm ? 5 : 10;
  } else {
    gpsLat = 0.0;
    gpsLon = 0.0;
    gpsShiftM = 0.0f;
    gpsSpeedKmh = 0.0f;
    gpsCourseDeg = 0.0f;
    gpsAltM = 0.0f;
    gpsHdop = 0.0f;
    gpsSats = 0;
  }

  float battDrop = 0.0008f;
  battery = battery - battDrop;
  if (battery < 10.0f) battery = 100.0f;

  soilMoisture = 10.0f + 20.0f * (0.5f + 0.5f * sinf(t * 0.06f));
}

static void handleSerial() {
  if (!Serial.available()) return;
  int c = Serial.read();
  if (c == 'p' || c == 'P') startConfigPortal(true);
  if (c == 'z' || c == 'Z') resetConfigAndPortal();
  if (c == 'g' || c == 'G') gpsFix = !gpsFix;
  if (c == 'h' || c == 'H') { gpsHomeLat = gpsLat != 0.0 ? gpsLat : gpsHomeLat; gpsHomeLon = gpsLon != 0.0 ? gpsLon : gpsHomeLon; }
  if (c == '1') alarmHighWater = !alarmHighWater;
  if (c == '2') alarmVibration = !alarmVibration;
  if (c == '3') alarmTilt = !alarmTilt;
  if (c == '4') alarmStorm = !alarmStorm;
}

void setup() {
  Serial.begin(115200);
  delay(300);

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
    resetConfigAndPortal();
  }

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

  lastLoopMs = millis();
  lastPostMs = millis();
  lastSerialMs = millis();
}

void loop() {
  uint32_t now = millis();

  handleSerial();

  if (WiFi.status() != WL_CONNECTED) {
    if ((now - lastOkMs) >= SOFTAP_RETRY_MS) startConfigPortal(true);
    else wifiEnsureConnected();
  }

  if (now - lastLoopMs < LOOP_INTERVAL_MS) return;
  lastLoopMs = now;

  stepSimulation(now);

  float waterLevel = computeWaterLevel(waterDistanceCm);

  if (SERIAL_DEBUG && (now - lastSerialMs) >= 1000) {
    lastSerialMs = now;
    Serial.print("dist_cm=");
    Serial.print(waterDistanceCm, 1);
    Serial.print(" water_cm=");
    Serial.print(waterLevel, 1);
    Serial.print(" vib=");
    Serial.print(vibration, 3);
    Serial.print(" tilt=");
    Serial.print(tiltDeg, 1);
    Serial.print(" gps_sats=");
    Serial.print(gpsSats);
    Serial.print(" shift_m=");
    Serial.print(gpsShiftM, 1);
    Serial.print(" bmp_t=");
    Serial.print(bmpTempC, 1);
    Serial.print(" p=");
    Serial.print(bmpPressureHpa, 0);
    Serial.print(" lux=");
    Serial.print(lightLux, 0);
    Serial.print(" wifi=");
    Serial.println(WiFi.status() == WL_CONNECTED ? "up" : "down");
  }

  if (now - lastPostMs >= POST_INTERVAL_MS) {
    lastPostMs = now;
    StaticJsonDocument<512> doc;
    doc["device_id"] = deviceId;
    doc["lat"] = 0.0;
    doc["lon"] = 0.0;
    doc["battery"] = battery;
    doc["soil_moisture"] = soilMoisture;
    doc["water_level"] = waterLevel;
    doc["distance_cm"] = waterDistanceCm;
    doc["vibration"] = vibration;
    doc["tilt"] = tiltDeg;
    doc["relay_state"] = (waterDistanceCm <= 50.0f) ? 1.0 : 0.0;

    doc["gps_lat"] = gpsLat;
    doc["gps_lon"] = gpsLon;
    doc["gps_sats"] = gpsSats;
    doc["gps_hdop"] = gpsHdop;
    doc["gps_alt_m"] = gpsAltM;
    doc["gps_speed_kmh"] = gpsSpeedKmh;
    doc["gps_course_deg"] = gpsCourseDeg;
    doc["gps_shift_m"] = gpsShiftM;

    doc["bmp_temp_c"] = bmpTempC;
    doc["bmp_pressure_hpa"] = bmpPressureHpa;
    doc["bmp_alt_m"] = bmpAltM;
    doc["light_lux"] = lightLux;

    String payload;
    serializeJson(doc, payload);
    postToServer(payload);
  }
}

