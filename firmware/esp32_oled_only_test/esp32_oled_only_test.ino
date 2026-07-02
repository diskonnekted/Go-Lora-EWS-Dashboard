#include <Wire.h>
#include <U8g2lib.h>

static const int I2C_SDA_PIN = 21;
static const int I2C_SCL_PIN = 22;
static const uint8_t OLED_I2C_ADDR = 0x3C;
static const int OLED_VARIANT = 1;
static const uint8_t OLED_RESET_PIN = U8X8_PIN_NONE;

#if OLED_VARIANT == 0
U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, OLED_RESET_PIN);
#elif OLED_VARIANT == 1
U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, OLED_RESET_PIN);
#else
U8G2_SSD1306_128X32_UNIVISION_F_HW_I2C u8g2(U8G2_R0, OLED_RESET_PIN);
#endif

static void i2cScanOnce() {
  uint8_t found = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    uint8_t err = Wire.endTransmission();
    if (err == 0) {
      Serial.print("I2C: 0x");
      if (addr < 16) Serial.print("0");
      Serial.println(addr, HEX);
      found++;
    }
  }
  Serial.print("I2C devices: ");
  Serial.println(found);
}

void setup() {
  Serial.begin(115200);
  delay(200);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(100000);

  i2cScanOnce();

  Serial.print("OLED_VARIANT=");
  Serial.println(OLED_VARIANT);

  u8g2.setI2CAddress((uint8_t)(OLED_I2C_ADDR << 1));
  u8g2.begin();
  u8g2.setBusClock(100000);
  u8g2.setPowerSave(0);
  u8g2.setContrast(255);

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x12_tf);
  u8g2.drawStr(0, 12, "OLED ONLY TEST");
  u8g2.drawStr(0, 26, "ADDR: 0x3C");
  u8g2.drawStr(0, 44, "If you see this,");
  u8g2.drawStr(0, 58, "display is OK.");
  u8g2.sendBuffer();
}

void loop() {
  static uint32_t frameAt = 0;
  static uint32_t blinkAt = 0;
  static bool blink = false;
  static int x = 0;
  static int dir = 1;

  uint32_t now = millis();
  if (now - frameAt < 30) return;
  frameAt = now;

  if (now - blinkAt > 700) {
    blinkAt = now;
    blink = !blink;
  }

  u8g2.clearBuffer();
  if (blink) {
    u8g2.setDrawColor(1);
    u8g2.drawBox(0, 0, 128, 64);
    u8g2.setDrawColor(0);
  } else {
    u8g2.setDrawColor(1);
  }

  u8g2.setFont(u8g2_font_6x12_tf);
  u8g2.drawStr(0, 12, "OLED ONLY TEST");

  char buf[32];
  snprintf(buf, sizeof(buf), "ADDR: 0x%02X", OLED_I2C_ADDR);
  u8g2.drawStr(0, 26, buf);

  u8g2.drawFrame(0, 32, 128, 32);
  u8g2.drawDisc(x, 48, 3);
  u8g2.sendBuffer();

  x += dir * 2;
  if (x <= 3) dir = 1;
  if (x >= 124) dir = -1;
}

