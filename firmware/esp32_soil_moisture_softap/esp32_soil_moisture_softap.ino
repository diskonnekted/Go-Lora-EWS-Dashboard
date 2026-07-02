#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <Preferences.h>

static const uint32_t POST_INTERVAL_MS = 5000;
static const uint32_t LOOP_INTERVAL_MS = 50;
static const uint32_t SOFTAP_RETRY_MS = 30UL * 60UL * 1000UL;

static const int TRIGGER_PIN = 0;
static const uint32_t TRIGGER_HOLD_MS = 3000;

static const int SOIL_ADC_PIN = 36;
static const int SOIL_SAMPLES = 20;

static const int VIB_PIN = 27;
static const int VIB_ACTIVE_LEVEL = LOW;
static const uint32_t VIB_DEBOUNCE_US = 25000;

static const int ENC_A_PIN = 32;
static const int ENC_B_PIN = 33;
static const int ENC_SW_PIN = 25;
static const uint32_t ENC_DEBOUNCE_US = 1500;
static const uint32_t ENC_SW_DEBOUNCE_MS = 250;

static const bool SERIAL_DEBUG = true;

Preferences preferences;
static bool shouldSaveConfig = false;

char serverUrl[140] = "https://ews.clasnet.my.id/api/v1/telemetry";
char apiKey[64] = "YOUR_SECURE_KEY";
char deviceId[32] = "EWS-SOIL-001";
char soilDryRaw[16] = "3200";
char soilWetRaw[16] = "1400";
char encPprRaw[16] = "20";
char wheelCircMmRaw[16] = "100.0";
char encInvertRaw[8] = "0";

static uint32_t lastLoopMs = 0;
static uint32_t lastPostMs = 0;
static uint32_t lastOkMs = 0;
static uint32_t triggerStartMs = 0;
static uint32_t lastPrintMs = 0;

static volatile uint32_t vibCount = 0;
static volatile uint32_t vibLastUs = 0;

static volatile int32_t encCount = 0;
static volatile uint32_t encLastUs = 0;
static volatile uint8_t encLastA = 1;
static int32_t encZeroOffset = 0;
static uint32_t lastZeroMs = 0;

static void saveConfigCallback() { shouldSaveConfig = true; }

static void IRAM_ATTR vibIsr() {
  uint32_t us = micros();
  uint32_t last = vibLastUs;
  if ((uint32_t)(us - last) < VIB_DEBOUNCE_US) return;
  vibLastUs = us;
  vibCount++;
}

static void IRAM_ATTR encIsr() {
  uint32_t us = micros();
  uint32_t last = encLastUs;
  if ((uint32_t)(us - last) < ENC_DEBOUNCE_US) return;
  encLastUs = us;

  uint8_t a = (uint8_t)digitalRead(ENC_A_PIN);
  uint8_t b = (uint8_t)digitalRead(ENC_B_PIN);
  uint8_t prevA = encLastA;
  encLastA = a;
  if (prevA == 0 && a == 1) {
    int dir = (b == 1) ? -1 : 1;
    if (String(encInvertRaw) == "1") dir = -dir;
    encCount += dir;
  }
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

static int parseIntClamped(const char* s, int defVal, int minVal, int maxVal) {
  long v = String(s).toInt();
  if (v < minVal) v = minVal;
  if (v > maxVal) v = maxVal;
  if (v == 0 && String(s) != "0") v = defVal;
  return (int)v;
}

static float parseFloatClamped(const char* s, float defVal, float minVal, float maxVal) {
  float v = String(s).toFloat();
  if (!isfinite(v)) v = defVal;
  if (v < minVal) v = minVal;
  if (v > maxVal) v = maxVal;
  if (v == 0.0f && String(s) != "0" && String(s) != "0.0") v = defVal;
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
           "<div style='padding:10px 0;font-weight:700;font-size:16px;'>ORION EWS - ESP32 SOIL</div>"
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
  WiFiManagerParameter p_dry("dry", "Soil Dry Raw (air)", soilDryRaw, sizeof(soilDryRaw));
  WiFiManagerParameter p_wet("wet", "Soil Wet Raw (water)", soilWetRaw, sizeof(soilWetRaw));
  WiFiManagerParameter p_ppr("encppr", "Encoder Pulses/Rev", encPprRaw, sizeof(encPprRaw));
  WiFiManagerParameter p_circ("enccirc", "Wheel Circumference (mm)", wheelCircMmRaw, sizeof(wheelCircMmRaw));
  WiFiManagerParameter p_inv("encinv", "Encoder Invert (0/1)", encInvertRaw, sizeof(encInvertRaw));

  wmPortal.addParameter(&custom_text);
  wmPortal.addParameter(&p_server);
  wmPortal.addParameter(&p_api);
  wmPortal.addParameter(&p_device);
  wmPortal.addParameter(&p_dry);
  wmPortal.addParameter(&p_wet);
  wmPortal.addParameter(&p_ppr);
  wmPortal.addParameter(&p_circ);
  wmPortal.addParameter(&p_inv);

  String apName = String("ORION-SOIL-") + chipIdSuffix();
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
    strcpy(soilDryRaw, p_dry.getValue());
    strcpy(soilWetRaw, p_wet.getValue());
    strcpy(encPprRaw, p_ppr.getValue());
    strcpy(wheelCircMmRaw, p_circ.getValue());
    strcpy(encInvertRaw, p_inv.getValue());
    sanitizeUrl(serverUrl, sizeof(serverUrl));
    sanitizeText(apiKey, sizeof(apiKey));
    sanitizeText(deviceId, sizeof(deviceId));
    sanitizeText(soilDryRaw, sizeof(soilDryRaw));
    sanitizeText(soilWetRaw, sizeof(soilWetRaw));
    sanitizeText(encPprRaw, sizeof(encPprRaw));
    sanitizeText(wheelCircMmRaw, sizeof(wheelCircMmRaw));
    sanitizeText(encInvertRaw, sizeof(encInvertRaw));
    preferences.putString("serverUrl", serverUrl);
    preferences.putString("apiKey", apiKey);
    preferences.putString("deviceId", deviceId);
    preferences.putString("soilDryRaw", soilDryRaw);
    preferences.putString("soilWetRaw", soilWetRaw);
    preferences.putString("encPpr", encPprRaw);
    preferences.putString("wheelCircMm", wheelCircMmRaw);
    preferences.putString("encInvert", encInvertRaw);
    shouldSaveConfig = false;
    if (SERIAL_DEBUG) {
      Serial.print("portal: saved serverUrl=");
      Serial.print(serverUrl);
      Serial.print(" deviceId=");
      Serial.print(deviceId);
      Serial.print(" dry=");
      Serial.print(soilDryRaw);
      Serial.print(" wet=");
      Serial.print(soilWetRaw);
      Serial.print(" encPpr=");
      Serial.print(encPprRaw);
      Serial.print(" wheelMm=");
      Serial.print(wheelCircMmRaw);
      Serial.print(" encInv=");
      Serial.println(encInvertRaw);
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

static void loadPreferences() {
  preferences.begin("ews", false);
  String s1 = preferences.getString("serverUrl", serverUrl);
  String s2 = preferences.getString("apiKey", apiKey);
  String s3 = preferences.getString("deviceId", deviceId);
  String s4 = preferences.getString("soilDryRaw", soilDryRaw);
  String s5 = preferences.getString("soilWetRaw", soilWetRaw);
  String s6 = preferences.getString("encPpr", encPprRaw);
  String s7 = preferences.getString("wheelCircMm", wheelCircMmRaw);
  String s8 = preferences.getString("encInvert", encInvertRaw);
  encZeroOffset = (int32_t)preferences.getLong("encZero", 0);
  s1.toCharArray(serverUrl, sizeof(serverUrl));
  s2.toCharArray(apiKey, sizeof(apiKey));
  s3.toCharArray(deviceId, sizeof(deviceId));
  s4.toCharArray(soilDryRaw, sizeof(soilDryRaw));
  s5.toCharArray(soilWetRaw, sizeof(soilWetRaw));
  s6.toCharArray(encPprRaw, sizeof(encPprRaw));
  s7.toCharArray(wheelCircMmRaw, sizeof(wheelCircMmRaw));
  s8.toCharArray(encInvertRaw, sizeof(encInvertRaw));
  sanitizeUrl(serverUrl, sizeof(serverUrl));
  sanitizeText(apiKey, sizeof(apiKey));
  sanitizeText(deviceId, sizeof(deviceId));
  sanitizeText(soilDryRaw, sizeof(soilDryRaw));
  sanitizeText(soilWetRaw, sizeof(soilWetRaw));
  sanitizeText(encPprRaw, sizeof(encPprRaw));
  sanitizeText(wheelCircMmRaw, sizeof(wheelCircMmRaw));
  sanitizeText(encInvertRaw, sizeof(encInvertRaw));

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

static float readSoilRawAvg() {
  uint32_t sum = 0;
  for (int i = 0; i < SOIL_SAMPLES; i++) {
    sum += (uint32_t)analogRead(SOIL_ADC_PIN);
    delay(5);
  }
  return (float)sum / (float)SOIL_SAMPLES;
}

static float soilPercentFromRaw(float raw) {
  const int dry = parseIntClamped(soilDryRaw, 3200, 0, 4095);
  const int wet = parseIntClamped(soilWetRaw, 1400, 0, 4095);
  float denom = (float)(dry - wet);
  if (denom == 0) denom = 1.0f;
  float ratio = 0.0f;
  if (dry > wet) {
    ratio = ((float)dry - raw) / denom;
  } else {
    ratio = (raw - (float)dry) / (-denom);
  }
  if (ratio < 0) ratio = 0;
  if (ratio > 1) ratio = 1;
  return ratio * 100.0f;
}

static String buildPayload(float soilPct, uint32_t vibrationCount, float extensionCm) {
  StaticJsonDocument<256> doc;
  doc["device_id"] = deviceId;
  doc["lat"] = 0.0;
  doc["lon"] = 0.0;
  doc["soil_moisture"] = soilPct;
  doc["vibration"] = (float)vibrationCount;
  doc["distance_cm"] = extensionCm;

  String out;
  serializeJson(doc, out);
  return out;
}

void setup() {
  pinMode(TRIGGER_PIN, INPUT_PULLUP);
  pinMode(VIB_PIN, INPUT_PULLUP);
  pinMode(ENC_A_PIN, INPUT_PULLUP);
  pinMode(ENC_B_PIN, INPUT_PULLUP);
  pinMode(ENC_SW_PIN, INPUT_PULLUP);

  if (SERIAL_DEBUG) {
    Serial.begin(115200);
    delay(200);
  }

  loadPreferences();

  analogReadResolution(12);
  analogSetPinAttenuation(SOIL_ADC_PIN, ADC_11db);
  attachInterrupt(digitalPinToInterrupt(VIB_PIN), vibIsr, (VIB_ACTIVE_LEVEL == LOW) ? FALLING : RISING);
  encLastA = (uint8_t)digitalRead(ENC_A_PIN);
  attachInterrupt(digitalPinToInterrupt(ENC_A_PIN), encIsr, CHANGE);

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

  float raw = readSoilRawAvg();
  float soilPct = soilPercentFromRaw(raw);

  if (digitalRead(ENC_SW_PIN) == LOW && (now - lastZeroMs) >= ENC_SW_DEBOUNCE_MS) {
    lastZeroMs = now;
    noInterrupts();
    encZeroOffset = encCount;
    interrupts();
    preferences.putLong("encZero", (long)encZeroOffset);
    if (SERIAL_DEBUG) {
      Serial.print("enc: zero set offset=");
      Serial.println(encZeroOffset);
    }
  }

  uint32_t vib;
  noInterrupts();
  vib = vibCount;
  vibCount = 0;
  int32_t cnt = encCount;
  interrupts();

  int ppr = parseIntClamped(encPprRaw, 20, 1, 20000);
  float wheelMm = parseFloatClamped(wheelCircMmRaw, 100.0f, 1.0f, 100000.0f);
  float extensionCm = ((float)(cnt - encZeroOffset) * wheelMm / (float)ppr) / 10.0f;

  if (SERIAL_DEBUG && (now - lastPrintMs) >= POST_INTERVAL_MS) {
    lastPrintMs = now;
    if (raw <= 5.0f) {
      Serial.println("soil: warning adc near 0 (cek wiring AO/GND)");
    } else if (raw >= 4090.0f) {
      Serial.println("soil: warning adc near 4095 (input floating/tegangan mentok/cek AO)");
    }
    Serial.print("soil: raw=");
    Serial.print(raw, 1);
    Serial.print(" pct=");
    Serial.print(soilPct, 1);
    Serial.print("% dry=");
    Serial.print(parseIntClamped(soilDryRaw, 3200, 0, 4095));
    Serial.print(" wet=");
    Serial.print(parseIntClamped(soilWetRaw, 1400, 0, 4095));
    Serial.print(" vib=");
    Serial.print(vib);
    Serial.print(" ext_cm=");
    Serial.print(extensionCm, 1);
    Serial.print(" rssi=");
    Serial.print(WiFi.RSSI());
    Serial.print(" ip=");
    Serial.print(WiFi.localIP());
    Serial.print(" dev=");
    Serial.println(deviceId);
  }
  String payload = buildPayload(soilPct, vib, extensionCm);
  postToServer(payload);
}
