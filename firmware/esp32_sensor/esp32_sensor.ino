#include <WiFi.h>
#include <WiFiClientSecure.h> // Add Secure Client
#include <HTTPClient.h>
#include <ArduinoJson.h>

// --- Configuration ---
const char* ssid = "BARU";
const char* password = "12345678";

// Server Configuration
// Use HTTPS because server redirects HTTP -> HTTPS (301 Moved Permanently)
const char* serverUrl = "https://ews.clasnet.my.id/api/v1/telemetry"; 
const char* apiKey = "YOUR_SECURE_KEY"; // Must match Go backend

// Device Location (Ignored by Server if registered)
// Sending 0.0 to tell server to use database coordinates
const float latitude = 0.0;
const float longitude = 0.0;

const char* deviceId = "MSS01";

// Pin Definitions
const int trigPin = 5;
const int echoPin = 18;
const int vibPin = 34; // Analog pin for vibration sensor

// Variables
long duration;
int distance;
int vibrationValue;
int batteryLevel = 100; // Simulated battery level

void setup() {
  Serial.begin(115200);

  // Pin Modes
  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(vibPin, INPUT);

  // WiFi Connection
  WiFi.begin(ssid, password);
  Serial.println("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("");
  Serial.print("Connected to WiFi network with IP Address: ");
  Serial.println(WiFi.localIP());
}

void loop() {
  // 1. Read Water Level (Ultrasonic)
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);
  duration = pulseIn(echoPin, HIGH);
  distance = duration * 0.034 / 2; // Distance in cm
  int waterLevel = 1000 - distance; // Invert logic: closer water = higher level

  // 2. Read Vibration
  vibrationValue = analogRead(vibPin);

  // 3. Simulate Battery Drain
  batteryLevel -= 1;
  if (batteryLevel < 0) batteryLevel = 100;

  // 4. Create JSON Payload
  StaticJsonDocument<200> doc;
  doc["device_id"] = deviceId;
  doc["lat"] = latitude;
  doc["lon"] = longitude;
  doc["water_level"] = waterLevel;
  doc["vibration"] = vibrationValue;
  doc["battery"] = batteryLevel;

  String requestBody;
  serializeJson(doc, requestBody);

  // 5. Send HTTP POST Request
  if(WiFi.status() == WL_CONNECTED){
    WiFiClientSecure client; // Use Secure Client
    client.setInsecure();    // Ignore SSL certificate verification
    HTTPClient http;

    // Begin connection
    Serial.print("Connecting to: ");
    Serial.println(serverUrl);
    
    // Explicitly set timeout (optional but good for debugging)
    client.setTimeout(10000); 

    if (http.begin(client, serverUrl)) {
      // Headers
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-API-KEY", apiKey);

      // Send POST
      int httpResponseCode = http.POST(requestBody);

      if(httpResponseCode > 0){
        String response = http.getString();
        Serial.print("HTTP Response code: ");
        Serial.println(httpResponseCode);
        Serial.println(response);
      } else {
        Serial.print("Error on sending POST: ");
        Serial.println(httpResponseCode);
        Serial.printf("[HTTP] POST... failed, error: %s\n", http.errorToString(httpResponseCode).c_str());
      }
      http.end();
    } else {
      Serial.println("Unable to connect to server");
    }
  } else {
    Serial.println("WiFi Disconnected");
  }

  // 6. Local Alert Logic (Example)
  if (waterLevel > 700 || vibrationValue > 800) {
    Serial.println("CRITICAL THRESHOLD REACHED! Sending immediately.");
    delay(1000); // Faster update on critical
  } else {
    delay(5000); // Normal interval
  }
}
