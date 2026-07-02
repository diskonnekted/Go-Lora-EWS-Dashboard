#include <ESP8266WiFi.h>
#include <WiFiClientSecure.h>

const char* ssid = "BARU";
const char* password = "12345678";
const char* serverName = "ews.clasnet.my.id";
const int serverPort = 443;
const char* apiKey = "YOUR_SECURE_KEY";
const char* deviceId = "ORION_ESP8266_VIB01";

#define VIB_DO D6
#define TILT_DO D7

volatile unsigned long vibEventCount = 0;
unsigned long vibPrevEventCount = 0;
const int vibBuckets = 10;
uint16_t vibBucket[vibBuckets] = {0};
int vibBucketIdx = 0;
unsigned long vibLastBucketMs = 0;
const int vibBucketMs = 100;
const int vibSumMax = 40;
int vibIdleLevel = HIGH;
const unsigned long vibDebounceUs = 20000;
volatile unsigned long vibLastEdgeUs = 0;

unsigned long lastTelemetry = 0;
const unsigned long telemetryMs = 2000;
unsigned long lastDebug = 0;
const unsigned long debugMs = 500;

int tiltIdleLevel = HIGH;
const unsigned long tiltHoldMs = 1500;
const unsigned long tiltDebounceUs = 20000;
volatile unsigned long tiltEventCount = 0;
volatile unsigned long tiltLastEdgeUs = 0;
volatile unsigned long tiltLastEventUs = 0;

ICACHE_RAM_ATTR void onVibEdge() {
  unsigned long nowUs = micros();
  unsigned long lastUs = vibLastEdgeUs;
  if (nowUs - lastUs < vibDebounceUs) return;
  vibLastEdgeUs = nowUs;
  vibEventCount++;
}

ICACHE_RAM_ATTR void onTiltEdge() {
  unsigned long nowUs = micros();
  unsigned long lastUs = tiltLastEdgeUs;
  if (nowUs - lastUs < tiltDebounceUs) return;
  tiltLastEdgeUs = nowUs;
  tiltLastEventUs = nowUs;
  tiltEventCount++;
}

void connectWiFi() {
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(300); }
}

int detectIdleLevel(int pin) {
  int highCount = 0;
  for (int i = 0; i < 40; i++) {
    if (digitalRead(pin) == HIGH) highCount++;
    delay(5);
  }
  return (highCount >= 20) ? HIGH : LOW;
}

int edgeModeFromIdle(int idleLevel) {
  return (idleLevel == HIGH) ? FALLING : RISING;
}

int computeVibrationIntensity(unsigned long now) {
  if (now - vibLastBucketMs >= (unsigned long)vibBucketMs) {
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

int computeTiltDegrees(unsigned long now) {
  unsigned long lastUs;
  noInterrupts();
  lastUs = tiltLastEventUs;
  interrupts();
  unsigned long lastMs = lastUs / 1000UL;
  bool active = (now - lastMs) < tiltHoldMs;
  return active ? 45 : 0;
}

void sendTelemetry(int vibIntensity, int tiltDeg) {
  WiFiClientSecure client;
  client.setInsecure();

  String json = "{";
  json += "\"device_id\":\""; json += deviceId; json += "\",";
  json += "\"lat\":0.0,";
  json += "\"lon\":0.0,";
  json += "\"vibration\":"; json += vibIntensity; json += ",";
  json += "\"tilt\":"; json += tiltDeg; json += ",";
  json += "\"battery\":100";
  json += "}";

  if (client.connect(serverName, serverPort)) {
    client.println("POST /api/v1/telemetry HTTP/1.1");
    client.println(String("Host: ") + serverName);
    client.println("Content-Type: application/json");
    client.println(String("Content-Length: ") + json.length());
    client.println(String("X-API-KEY: ") + apiKey);
    client.println("Connection: close");
    client.println();
    client.print(json);
    unsigned long start = millis();
    while (client.connected() && !client.available() && (millis() - start) < 3000) {
      delay(10);
    }
    if (client.available()) {
      String statusLine = client.readStringUntil('\n');
      Serial.print("HTTP: ");
      Serial.print(statusLine);
      while (client.connected()) {
        String line = client.readStringUntil('\n');
        if (line == "\r") break;
      }
    } else {
      Serial.println("HTTP: no response");
    }
    client.stop();
  } else {
    Serial.println("HTTP: connect fail");
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(VIB_DO, INPUT_PULLUP);
  pinMode(TILT_DO, INPUT_PULLUP);

  vibIdleLevel = detectIdleLevel(VIB_DO);
  tiltIdleLevel = detectIdleLevel(TILT_DO);

  attachInterrupt(digitalPinToInterrupt(VIB_DO), onVibEdge, edgeModeFromIdle(vibIdleLevel));
  attachInterrupt(digitalPinToInterrupt(TILT_DO), onTiltEdge, edgeModeFromIdle(tiltIdleLevel));

  connectWiFi();
  Serial.print("VIB idle=");
  Serial.print(vibIdleLevel == HIGH ? "HIGH" : "LOW");
  Serial.print(" TILT idle=");
  Serial.print(tiltIdleLevel == HIGH ? "HIGH" : "LOW");
  Serial.print(" | VIB mode=");
  Serial.print(edgeModeFromIdle(vibIdleLevel) == FALLING ? "FALLING" : "RISING");
  Serial.print(" TILT mode=");
  Serial.println(edgeModeFromIdle(tiltIdleLevel) == FALLING ? "FALLING" : "RISING");
}

void loop() {
  unsigned long now = millis();

  int vibIntensity = computeVibrationIntensity(now);
  int tiltDeg = computeTiltDegrees(now);

  if (now - lastDebug >= debugMs) {
    int vibRaw = digitalRead(VIB_DO);
    int tiltRaw = digitalRead(TILT_DO);
    unsigned long vibCnt;
    unsigned long tiltCnt;
    unsigned long tiltLastUs;
    noInterrupts();
    vibCnt = vibEventCount;
    tiltCnt = tiltEventCount;
    tiltLastUs = tiltLastEventUs;
    interrupts();
    Serial.print("VIB raw=");
    Serial.print(vibRaw == HIGH ? "HIGH" : "LOW");
    Serial.print(" cnt=");
    Serial.print(vibCnt);
    Serial.print(" intensity=");
    Serial.print(vibIntensity);
    Serial.print("% | TILT raw=");
    Serial.print(tiltRaw == HIGH ? "HIGH" : "LOW");
    Serial.print(" cnt=");
    Serial.print(tiltCnt);
    Serial.print(" lastMs=");
    Serial.print(tiltLastUs / 1000UL);
    Serial.print(" tiltDeg=");
    Serial.print(tiltDeg);
    Serial.print(" | WiFi=");
    Serial.println(WiFi.status() == WL_CONNECTED ? "OK" : "DOWN");
    lastDebug = now;
  }

  if (now - lastTelemetry >= telemetryMs) {
    if (WiFi.status() != WL_CONNECTED) connectWiFi();
    sendTelemetry(vibIntensity, tiltDeg);
    lastTelemetry = now;
  }
}
 
