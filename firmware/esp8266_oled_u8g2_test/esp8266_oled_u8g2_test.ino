 #include <Arduino.h>
 #include <Wire.h>
 #include <U8g2lib.h>
 
 // I2C pins (NodeMCU/Wemos)
 #define SDA_PIN D2
 #define SCL_PIN D1
 
 // Choose one of the displays below:
 // U8G2_SSD1306_128X64_NONAME_F_SW_I2C disp1306(U8G2_R0, /* clock=*/ SCL_PIN, /* data=*/ SDA_PIN, /* reset=*/ U8X8_PIN_NONE);
 U8G2_SH1106_128X64_NONAME_F_SW_I2C disp1106(U8G2_R0, /* clock=*/ SCL_PIN, /* data=*/ SDA_PIN, /* reset=*/ U8X8_PIN_NONE);
 
 void setup() {
   Serial.begin(115200);
   Wire.begin(SDA_PIN, SCL_PIN);
   Serial.println("U8g2 OLED test (SH1106 default)");
 
   // Uncomment the one you use
   // disp1306.begin();
   disp1106.begin();
 
   // Draw test
   // auto &u8g2 = disp1306; // if using SSD1306
   auto &u8g2 = disp1106;    // if using SH1106
 
   u8g2.clearBuffer();
   u8g2.setFont(u8g2_font_6x12_tf);
   u8g2.drawStr(0, 12, "OLED U8g2 Test");
   u8g2.drawStr(0, 26, "If you see this text,");
   u8g2.drawStr(0, 40, "display works.");
   u8g2.drawBox(0, 44, 127, 18);
   u8g2.sendBuffer();
   Serial.println("Drawn using U8g2.");
 }
 
 void loop() {
 }
 
