#include "esp_camera.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "Arduino.h"

// ==========================================
// CONFIGURATION (Device: ORION-WROVER-VIB)
// ==========================================

// 1. WiFi Credentials
const char* ssid = "BARU";
const char* password = "12345678";

// 2. Server Settings
const char* serverName = "ews.clasnet.my.id";
const int serverPort = 443;
const char* deviceId = "ORION-WROVER-VIB"; // Ganti ID sesuai keinginan

// 3. Sensor Settings
// Freenove ESP32 Wrover CAM Limitations:
// - Pins available: GPIO 2, 12, 13, 14, 15 (Some are straps/SD)
// - ADC2 (GPIO 2, 12, 13, 14, 15) CANNOT be used with WiFi.
// - STRATEGY:
//   - Digital Input (Realtime): GPIO 12 (Use for interrupt/polling)
//   - Analog Input (Periodic): GPIO 2 (Must toggle WiFi to read)
const int VIB_DIGITAL_PIN = 12; // Output Digital dari Sensor
const int VIB_ANALOG_PIN = 2;   // Output Analog dari Sensor

// 4. Timing
const long photoDelay = 30000;          // Foto setiap 30 detik (agar tidak berat)
const long telemetryDelay = 1000;       // Data Sensor setiap 1 detik (Realtime)

unsigned long lastPhotoTime = 0;
unsigned long lastTelemetryTime = 0;

// Global Variables
volatile bool vibrationDetected = false;
int vibrationIntensity = 0;

// ==========================================
// CAMERA PIN DEFINITION (WROVER KIT)
// ==========================================
#define PWDN_GPIO_NUM    -1
#define RESET_GPIO_NUM   -1
#define XCLK_GPIO_NUM    21
#define SIOD_GPIO_NUM    26
#define SIOC_GPIO_NUM    27

#define Y9_GPIO_NUM      35
#define Y8_GPIO_NUM      34
#define Y7_GPIO_NUM      39
#define Y6_GPIO_NUM      36
#define Y5_GPIO_NUM      19
#define Y4_GPIO_NUM      18
#define Y3_GPIO_NUM       5
#define Y2_GPIO_NUM       4
#define VSYNC_GPIO_NUM   25
#define HREF_GPIO_NUM    23
#define PCLK_GPIO_NUM    22

void IRAM_ATTR onVibration() {
  vibrationDetected = true;
}

void setup() {
  Serial.begin(115200);
  Serial.println("ORION ESP32 Wrover Starting...");

  // Sensor Init
  pinMode(VIB_DIGITAL_PIN, INPUT_PULLUP); // Sesuaikan PULLUP/DOWN dengan sensor
  attachInterrupt(digitalPinToInterrupt(VIB_DIGITAL_PIN), onVibration, RISING); // Trigger saat getaran naik

  // Camera Config
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  if(psramFound()){
    config.frame_size = FRAMESIZE_VGA;
    config.jpeg_quality = 10;
    config.fb_count = 2;
  } else {
    config.frame_size = FRAMESIZE_QVGA;
    config.jpeg_quality = 12;
    config.fb_count = 1;
  }

  // Camera Init
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x", err);
  } else {
    Serial.println("Camera Ready!");
  }

  // Connect WiFi
  connectWiFi();
}

void connectWiFi() {
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected");
}

void loop() {
  unsigned long currentMillis = millis();

  // 1. Send Telemetry (Realtime)
  if ((currentMillis - lastTelemetryTime) > telemetryDelay) {
    // Cek Status Digital (Instant)
    int digitalState = digitalRead(VIB_DIGITAL_PIN);
    
    // Logika Vibration Value
    // Jika Digital Triggered, set nilai tinggi. Jika tidak, 0.
    // Kita tidak bisa baca Analog terus menerus karena WiFi putus.
    // Jadi kita simulasi "Intensity" berdasarkan Digital trigger count atau state.
    
    int intensity = 0;
    if (vibrationDetected || digitalState == HIGH) {
      intensity = 100; // Bahaya/Getaran terdeteksi
      vibrationDetected = false; // Reset flag
    }

    // Kirim Data
    if(WiFi.status() == WL_CONNECTED){
      sendTelemetry(intensity);
    } else {
      connectWiFi();
    }
    lastTelemetryTime = currentMillis;
  }

  // 2. Send Photo (Periodic)
  if ((currentMillis - lastPhotoTime) > photoDelay) {
    if(WiFi.status() == WL_CONNECTED){
      sendPhoto();
    }
    lastPhotoTime = currentMillis;
  }
}

// Fungsi Baca Analog (Khusus - Memutus WiFi Sebentar)
// Gunakan ini HANYA jika benar-benar butuh nilai presisi
int readAnalogSafe() {
  WiFi.disconnect(true); // Matikan WiFi
  WiFi.mode(WIFI_OFF);
  delay(10);
  
  int val = analogRead(VIB_ANALOG_PIN);
  
  connectWiFi(); // Nyalakan lagi
  return val;
}

void sendTelemetry(int vibVal) {
  WiFiClientSecure client;
  client.setInsecure();
  
  String json = "{";
  json += "\"device_id\":\"" + String(deviceId) + "\",";
  json += "\"lat\":-7.3828,"; // Dummy Lat/Lon
  json += "\"lon\":109.6880,";
  json += "\"vibration\":" + String(vibVal) + ","; // Kirim nilai getaran
  json += "\"battery\":100";
  json += "}";

  if (client.connect(serverName, serverPort)) {
    client.println("POST /api/v1/telemetry HTTP/1.1");
    client.println("Host: " + String(serverName));
    client.println("Content-Type: application/json");
    client.println("Content-Length: " + String(json.length()));
    client.println("X-API-KEY: YOUR_SECURE_KEY");
    client.println("Connection: keep-alive");
    client.println();
    client.println(json);
    
    // Flush response
    while(client.connected()) {
      String line = client.readStringUntil('\n');
      if (line == "\r") break;
    }
    client.stop();
  }
}

void sendPhoto() {
  camera_fb_t * fb = NULL;
  fb = esp_camera_fb_get();
  if(!fb) return;
  
  WiFiClientSecure client;
  client.setInsecure();
  
  if (client.connect(serverName, serverPort)) {
    String head = "--OrionBoundary\r\nContent-Disposition: form-data; name=\"image\"; filename=\"vib_capture.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n";
    String tail = "\r\n--OrionBoundary--\r\n";
    uint32_t totalLen = fb->len + head.length() + tail.length();

    client.println("POST /api/v1/camera/" + String(deviceId) + " HTTP/1.1");
    client.println("Host: " + String(serverName));
    client.println("Content-Length: " + String(totalLen));
    client.println("Content-Type: multipart/form-data; boundary=OrionBoundary");
    client.println("X-API-KEY: YOUR_SECURE_KEY"); 
    client.println("Connection: close");
    client.println();
    client.print(head);
    
    uint8_t *fbBuf = fb->buf;
    size_t fbLen = fb->len;
    for (size_t n=0; n<fbLen; n=n+1024) {
      if (n+1024 < fbLen) {
        client.write(fbBuf, 1024);
        fbBuf += 1024;
      } else if (fbLen%1024>0) {
        size_t remainder = fbLen%1024;
        client.write(fbBuf, remainder);
      }
    }   
    client.print(tail);
    client.stop();
  }
  esp_camera_fb_return(fb);
}
