# PROMPT: ESP32 IoT Sensor Node for EWS

**Role:** Embedded Systems Developer (Arduino/C++)
**Task:** Create a robust Arduino sketch (.ino) for an ESP32 Dev Module to act as an EWS sensor node.

**Functionality:**
1. **Connectivity:** Connect to WiFi and send data to a Go Backend API via HTTP POST. My SSID is BARU and password 12345678
2. **Sensors:** - Simulate a Water Level sensor (Analog Pin).
   - Simulate a Vibration sensor (Digital/Analog Pin).
   - Integrate ESP32-CAM functionality (Capture and send one JPG image if vibration exceeds a threshold).
3. **Payload:** Send a JSON object containing: `device_id`, `lat`, `lon`, `water_level`, `vibration`, and `api_key`.
4. **Reliability:** - Implement a "Keep Alive" heartbeat every 60 seconds.
   - If a critical threshold is met, bypass the timer and send data immediately.
5. **Efficiency:** Use non-blocking `millis()` instead of `delay()`.

**Variables to Include:**
- `const char* serverUrl = "http://YOUR_SERVER_IP:8080/api/v1/telemetry";`
- `const char* apiKey = "YOUR_SECURE_KEY";`
- Hardcoded `latitude` and `longitude` for this specific device.

**Output:** A complete, well-commented `.ino` sketch including the necessary libraries (`WiFi.h`, `HTTPClient.h`, `ArduinoJson.h`).