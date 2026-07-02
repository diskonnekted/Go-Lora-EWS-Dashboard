#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <Wire.h>
#include <Adafruit_BME280.h>

static const uint32_t POST_INTERVAL_MS = 5000;
static const uint32_t LOOP_INTERVAL_MS = 50;
static const uint32_t SOFTAP_RETRY_MS = 30UL * 60UL * 1000UL;

static const int TRIGGER_PIN = 0;
static const uint32_t TRIGGER_HOLD_MS = 3000;

static const int I2C_SDA_PIN = 21;
static const int I2C_SCL_PIN = 22;

static const bool SERIAL_DEBUG = true;

Preferences preferences;
static bool shouldSaveConfig = false;

char serverUrl[140] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[64] = "YOUR_SECURE_KEY";
char deviceId[32] = "EWS-BME280-001";
char seaLevelHPa[16] = "1013.25";

Adafruit_BME280 bme;
static bool bmeOk = false;

static uint32_t lastLoopMs = 0;
static uint32_t lastPostMs = 0;
static uint32_t lastOkMs = 0;
static uint32_t triggerStartMs = 0;
static uint32_t lastPrintMs = 0;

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

static float parseSeaLevelHpa() {
  float v = String(seaLevelHPa).toFloat();
  if (!(v > 500.0f && v < 1200.0f)) v = 1013.25f;
  return v;
}

static String chipIdSuffix() {
  uint64_t mac = ESP.getEfuseMac();
  uint16_t tail = (uint16_t)(mac & 0xFFFF);
  char buf[8];
  snprintf(buf, sizeof(buf), "%04X", tail);
  return String(buf);
}

static void updatePortalHeader(char* buf, size_t buflen) {
  String ip = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : String("-");
  snprintf(buf, buflen,
           "<div style='padding:10px 0;font-weight:700;font-size:16px;'>ORION EWS - ESP32 BME280</div>"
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
  WiFiManagerParameter p_sea("sealevel", "Sea Level Pressure (hPa)", seaLevelHPa, sizeof(seaLevelHPa));

  wmPortal.addParameter(&custom_text);
  wmPortal.addParameter(&p_server);
  wmPortal.addParameter(&p_api);
  wmPortal.addParameter(&p_device);
  wmPortal.addParameter(&p_sea);

  String apName = String("ORION-BME280-") + chipIdSuffix();
  if (SERIAL_DEBUG) {
    Serial.print("portal: start ssid=");
    Serial.println(apName);
  }
  bool ok = wmPortal.startConfigPortal(apName.c_str());
  if (!ok) return false;

  if (shouldSaveConfig) {
    strcpy(serverUrl, p_server.getValue());
    strcpy(apiKey, p_api.getValue());
    strcpy(deviceId, p_device.getValue());
    strcpy(seaLevelHPa, p_sea.getValue());
    sanitizeUrl(serverUrl, sizeof(serverUrl));
    sanitizeText(apiKey, sizeof(apiKey));
    sanitizeText(deviceId, sizeof(deviceId));
    sanitizeText(seaLevelHPa, sizeof(seaLevelHPa));
    preferences.putString("serverUrl", serverUrl);
    preferences.putString("apiKey", apiKey);
    preferences.putString("deviceId", deviceId);
    preferences.putString("seaLevelHPa", seaLevelHPa);
    shouldSaveConfig = false;
    if (SERIAL_DEBUG) {
      Serial.print("portal: saved serverUrl=");
      Serial.print(serverUrl);
      Serial.print(" deviceId=");
      Serial.print(deviceId);
      Serial.print(" seaLevelHPa=");
      Serial.println(seaLevelHPa);
    }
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

static String normalizeUrl(String url) {
  url.trim();
  url.replace("`", "");
  url.replace("\"", "");
  url.replace("'", "");
  url.replace("“", "");
  url.replace("”", "");
  url.replace("‘", "");
  url.replace("’", "");
  url.trim();
  while (url.length() > 0 && (url.charAt(0) <= 32 || url.charAt(0) == '`')) url.remove(0, 1);
  while (url.length() > 0 && (url.charAt(url.length() - 1) <= 32 || url.charAt(url.length() - 1) == '`')) url.remove(url.length() - 1);

  if (url.startsWith("http://ews.clasnet.my.id")) {
    url.replace("http://ews.clasnet.my.id", "https://ews.clasnet.my.id");
  }
  return url;
}

static String absolutizeRedirect(const String& baseUrl, const String& location) {
  if (location.startsWith("http://") || location.startsWith("https://")) return location;
  if (!location.startsWith("/")) return location;
  int schemePos = baseUrl.indexOf("://");
  if (schemePos < 0) return location;
  int hostStart = schemePos + 3;
  int pathStart = baseUrl.indexOf("/", hostStart);
  String origin = (pathStart > 0) ? baseUrl.substring(0, pathStart) : baseUrl;
  return origin + location;
}

static int postJsonWithRedirects(String url, const String& payload) {
  const char* hdrKeys[] = {"Location"};
  String u = normalizeUrl(url);

  for (int attempt = 0; attempt < 2; attempt++) {
    int code = -1;
    String location;

    if (u.startsWith("https://")) {
      WiFiClientSecure client;
      client.setInsecure();
      client.setTimeout(8000);
      HTTPClient http;
      http.begin(client, u);
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);
      http.setTimeout(8000);
      http.collectHeaders(hdrKeys, 1);
      http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
      http.setRedirectLimit(5);
      code = http.POST(payload);
      location = http.header("Location");
      if (SERIAL_DEBUG) {
        Serial.print("post: ");
        Serial.print(code);
        Serial.print(" url=");
        Serial.println(u);
        if (code == 301 || code == 302 || code == 307 || code == 308) {
          Serial.print("redirect: ");
          Serial.println(location.length() ? location : "(none)");
        }
      }
      http.end();
    } else {
      WiFiClient client;
      client.setTimeout(8000);
      HTTPClient http;
      http.begin(client, u);
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);
      http.setTimeout(8000);
      http.collectHeaders(hdrKeys, 1);
      http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
      http.setRedirectLimit(5);
      code = http.POST(payload);
      location = http.header("Location");
      if (SERIAL_DEBUG) {
        Serial.print("post: ");
        Serial.print(code);
        Serial.print(" url=");
        Serial.println(u);
        if (code == 301 || code == 302 || code == 307 || code == 308) {
          Serial.print("redirect: ");
          Serial.println(location.length() ? location : "(none)");
        }
      }
      http.end();
    }

    if (code == 301 || code == 302 || code == 307 || code == 308) {
      if (!location.length()) break;
      u = absolutizeRedirect(u, location);
      u = normalizeUrl(u);
      continue;
    }

    return code;
  }

  return -1;
}

static void postToServer(const String& payload) {
  if (WiFi.status() != WL_CONNECTED) return;
  postJsonWithRedirects(String(serverUrl), payload);
}

static void setupBME() {
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  if (bme.begin(0x76)) {
    bmeOk = true;
    return;
  }
  if (bme.begin(0x77)) {
    bmeOk = true;
    return;
  }
  bmeOk = false;
}

static void loadPreferences() {
  preferences.begin("ews", false);
  String s1 = preferences.getString("serverUrl", serverUrl);
  String s2 = preferences.getString("apiKey", apiKey);
  String s3 = preferences.getString("deviceId", deviceId);
  String s4 = preferences.getString("seaLevelHPa", seaLevelHPa);
  s1.toCharArray(serverUrl, sizeof(serverUrl));
  s2.toCharArray(apiKey, sizeof(apiKey));
  s3.toCharArray(deviceId, sizeof(deviceId));
  s4.toCharArray(seaLevelHPa, sizeof(seaLevelHPa));
  sanitizeUrl(serverUrl, sizeof(serverUrl));
  sanitizeText(apiKey, sizeof(apiKey));
  sanitizeText(deviceId, sizeof(deviceId));
  sanitizeText(seaLevelHPa, sizeof(seaLevelHPa));

  String upgraded = normalizeUrl(String(serverUrl));
  if (upgraded.length() && upgraded != String(serverUrl)) {
    upgraded.toCharArray(serverUrl, sizeof(serverUrl));
    preferences.putString("serverUrl", serverUrl);
  }
}

static bool triggerHeld() {
  if (digitalRead(TRIGGER_PIN) == LOW) {
    if (triggerStartMs == 0) triggerStartMs = millis();
    return (millis() - triggerStartMs) >= TRIGGER_HOLD_MS;
  }
  triggerStartMs = 0;
  return false;
}

static String buildPayload(float tempC, float pressureHpa, float altitudeM, float humidityRh) {
  StaticJsonDocument<384> doc;
  doc["device_id"] = deviceId;
  doc["lat"] = 0.0;
  doc["lon"] = 0.0;
  doc["temperature"] = tempC;
  doc["bmp_temp_c"] = tempC;
  doc["bmp_pressure_hpa"] = pressureHpa;
  doc["bmp_alt_m"] = altitudeM;
  doc["bme_humidity_rh"] = humidityRh;

  String out;
  serializeJson(doc, out);
  return out;
}

void setup() {
  pinMode(TRIGGER_PIN, INPUT_PULLUP);

  if (SERIAL_DEBUG) {
    Serial.begin(115200);
    delay(200);
  }

  loadPreferences();
  setupBME();

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(true);

  if (!wifiEnsureConnected()) {
    startConfigPortal(true);
  }
}

void loop() {
  uint32_t now = millis();
  if ((now - lastLoopMs) < LOOP_INTERVAL_MS) return;
  lastLoopMs = now;

  if (triggerHeld()) {
    startConfigPortal(true);
  }

  if (!wifiEnsureConnected()) {
    if (lastOkMs == 0 || (now - lastOkMs) > SOFTAP_RETRY_MS) {
      startConfigPortal(false);
      lastOkMs = now;
    }
    return;
  }

  if ((now - lastPostMs) < POST_INTERVAL_MS) return;
  lastPostMs = now;

  float tempC = NAN;
  float pressureHpa = NAN;
  float altM = NAN;
  float humidityRh = NAN;

  if (bmeOk) {
    tempC = bme.readTemperature();
    pressureHpa = bme.readPressure() / 100.0f;
    humidityRh = bme.readHumidity();
    altM = bme.readAltitude(parseSeaLevelHpa());
  }

  if (!isfinite(tempC) || !isfinite(pressureHpa) || !isfinite(altM) || !isfinite(humidityRh)) return;
  if (SERIAL_DEBUG && (now - lastPrintMs) >= POST_INTERVAL_MS) {
    lastPrintMs = now;
    Serial.print("bme: t=");
    Serial.print(tempC, 1);
    Serial.print("C p=");
    Serial.print(pressureHpa, 1);
    Serial.print("hPa rh=");
    Serial.print(humidityRh, 1);
    Serial.print("% alt=");
    Serial.print(altM, 1);
    Serial.print("m sea=");
    Serial.print(parseSeaLevelHpa(), 2);
    Serial.print(" rssi=");
    Serial.print(WiFi.RSSI());
    Serial.print(" ip=");
    Serial.print(WiFi.localIP());
    Serial.print(" dev=");
    Serial.println(deviceId);
  }

  String payload = buildPayload(tempC, pressureHpa, altM, humidityRh);
  postToServer(payload);
}
