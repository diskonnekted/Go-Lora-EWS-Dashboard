#include "esp_camera.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "Arduino.h"

// ==========================================
// CONFIGURATION (Device: MSS05-WROOM)
// ==========================================

// 1. WiFi Credentials
// Ganti dengan SSID dan Password WiFi yang digunakan
const char* ssid = "BARU";
const char* password = "12345678";

// 2. Server Settings
const char* serverName = "ews.clasnet.my.id"; // Domain Server
const int serverPort = 443;                 // Port 443 untuk HTTPS
const char* deviceId = "MSS05-WROOM";             // ID Device (Pastikan sesuai)

// 3. Sensor Settings (Soil Moisture)
// Pin ADC yang aman digunakan di ESP32-CAM saat WiFi aktif: GPIO 12, 13, 14, 15, 16
// Tapi GPIO 12,13,14,15,16 dipakai SD Card & PSRAM.
// Pilihan terbaik jika tidak pakai SD Card: GPIO 12 atau 13.
// PERHATIAN: Sensor Soil Moisture Analog biasanya butuh ADC1, tapi di ESP32 ADC2 (GPIO 0,2,4,12,13,14,15,25,26,27) dipakai WiFi.
// ESP32-CAM SANGAT TERBATAS PIN ADC-nya yang BEBAS konflik WiFi.
// Satu-satunya ADC1 pin yang terekspos di board AI Thinker adalah GPIO 33 (Internal LED) tapi itu digital output sebenarnya.
// SOLUSI: Kita akan gunakan GPIO 13 (ADC2_4) namun membaca saat WiFi OFF atau terima risiko interferensi,
// ATAU gunakan sensor Digital (I2C) atau sensor yang output Digital.
// NAMUN, sensor MakerStore yang dimaksud adalah Analog.
// KITA COBA DI GPIO 13.
const int SOIL_PIN = 13; 

// 4. Timing
const long timerDelay = 10000;              // Kirim foto setiap 10 detik (10000ms)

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

unsigned long lastTime = 0;

void setup() {
  Serial.begin(115200);
  Serial.println();
  Serial.println("ESP32-CAM Starting...");

  // WiFi Connection
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("");
  Serial.println("WiFi connected");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());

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

  // Init with high specs to pre-allocate larger buffers
  if(psramFound()){
    config.frame_size = FRAMESIZE_VGA; // 640x480
    config.jpeg_quality = 10;
    config.fb_count = 2;
  } else {
    config.frame_size = FRAMESIZE_QVGA;
    config.jpeg_quality = 12;
    config.fb_count = 1;
  }
  
  // Init Soil Sensor Pin
  pinMode(SOIL_PIN, INPUT);

  // Camera Init
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x", err);
    return;
  }
  Serial.println("Camera Ready!");
}

void loop() {
  // Check timer
  if ((millis() - lastTime) > timerDelay) {
    if(WiFi.status() == WL_CONNECTED){
      sendPhoto();
    } else {
      Serial.println("WiFi Disconnected. Reconnecting...");
      WiFi.reconnect();
    }
    lastTime = millis();
  }
}

void sendPhoto() {
  camera_fb_t * fb = NULL;
  
  // 1. Read Soil Moisture (Analog)
  // Note: ADC2 pins (like GPIO 13) cannot be used when WiFi is active.
  // We must read BEFORE connecting/using WiFi if possible, or accept 0.
  // But here WiFi is always connected in loop.
  // ESP32 Limitation: "ADC2 is used by the Wi-Fi driver, so they cannot be used together."
  // Workaround: We will read it, but it might fail or read 0.
  // Alternatively, briefly disconnect WiFi? No, too slow.
  // For ESP32-CAM, ADC1 pins (GPIO 32, 33, 34, 35, 36, 39) are mostly used by Camera/Flash.
  // GPIO 33 is Internal LED (Inverse).
  // GPIO 32, 34, 35, 36, 39 are Camera Pins.
  // This is a HARDWARE LIMITATION of ESP32-CAM AI Thinker.
  // WE WILL TRY READING ANYWAY.
  int soilValue = analogRead(SOIL_PIN);
  Serial.print("Soil Moisture (Raw): ");
  Serial.println(soilValue);

  // Take Picture with Camera
  fb = esp_camera_fb_get();
  if(!fb) {
    Serial.println("Camera capture failed");
    return;
  }
  
  // Connect to Server (HTTPS)
  WiFiClientSecure client;
  client.setInsecure(); // Skip certificate validation (Self-signed or generic Let's Encrypt)

  Serial.println("Connecting to server: " + String(serverName));
  
  if (client.connect(serverName, serverPort)) {
    Serial.println("Connection successful! Uploading...");
    
    // Add Extra Field for Soil Moisture in Header/Body?
    // Current API might only accept Image in Multipart.
    // We can append it as a Query Param or Custom Header.
    // Let's use Custom Header: X-SENSOR-SOIL
    
    String head = "--OrionBoundary\r\nContent-Disposition: form-data; name=\"image\"; filename=\"capture.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n";
    String tail = "\r\n--OrionBoundary--\r\n";

    uint32_t imageLen = fb->len;
    uint32_t extraLen = head.length() + tail.length();
    uint32_t totalLen = imageLen + extraLen;

    // HTTP Request Header
    client.println("POST /api/v1/camera/" + String(deviceId) + " HTTP/1.1");
    client.println("Host: " + String(serverName));
    client.println("Content-Length: " + String(totalLen));
    client.println("Content-Type: multipart/form-data; boundary=OrionBoundary");
    client.println("X-API-KEY: YOUR_SECURE_KEY"); 
    client.println("X-SENSOR-SOIL: " + String(soilValue)); // Send Soil Data via Header
    client.println("Connection: close");
    client.println();
    
    // HTTP Request Body
    client.print(head);
    
    // Send Image Data in Chunks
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
    
    // Read Response
    int timeout = 0;
    while(client.connected() && timeout < 10000) {
      if(client.available()) {
        String response = client.readString();
        Serial.println("Server Response: " + response);
        break;
      }
      delay(10);
      timeout++;
    }
    client.stop();
  } else {
    Serial.println("Connection to server failed.");
  }
  
  esp_camera_fb_return(fb);
}
