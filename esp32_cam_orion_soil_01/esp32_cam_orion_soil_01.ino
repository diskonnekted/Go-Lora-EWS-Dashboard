#include "esp_camera.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "Arduino.h"

// ==========================================
// CONFIGURATION (Device: ORION_SOIL_01)
// ==========================================

// 1. WiFi Credentials
const char* ssid = "BARU";
const char* password = "12345678";

// 2. Server Settings
const char* serverName = "ews.clasnet.my.id"; 
const int serverPort = 443;                 
const char* deviceId = "ORION_SOIL_01";             

// 3. Sensor Settings
// CATATAN: Perangkat ini HANYA mengirim FOTO.
// Data sensor (Soil Moisture) dikirim oleh perangkat lain (ESP32 DevKit) dengan Device ID yang sama.
// Jadi skrip ini tidak membaca sensor apapun agar tidak menimpa data sensor utama.

// 4. Timing
const long photoDelay = 30000;          // Kirim foto setiap 30 detik (Hemat kuota)
unsigned long lastPhotoTime = 0;

// ==========================================
// CAMERA PIN DEFINITION (AI THINKER MODEL)
// ==========================================
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

void setup() {
  Serial.begin(115200);
  Serial.println("ORION_SOIL_01 Starting...");

  // WiFi Connection
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected");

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
}

void loop() {
  unsigned long currentMillis = millis();

  // 1. Send Photo (Periodic)
  if ((currentMillis - lastPhotoTime) > photoDelay) {
    if(WiFi.status() == WL_CONNECTED){
      sendPhoto();
    } else {
      WiFi.reconnect();
    }
    lastPhotoTime = currentMillis;
  }
}

void sendPhoto() {
  camera_fb_t * fb = NULL;
  fb = esp_camera_fb_get();
  if(!fb) return;
  
  WiFiClientSecure client;
  client.setInsecure();
  
  if (client.connect(serverName, serverPort)) {
    String head = "--OrionBoundary\r\nContent-Disposition: form-data; name=\"image\"; filename=\"soil_cam.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n";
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
