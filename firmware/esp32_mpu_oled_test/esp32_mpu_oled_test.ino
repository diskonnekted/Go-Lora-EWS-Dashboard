#include <Wire.h>
#include <math.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <U8g2lib.h>

static const int I2C_SDA_PIN = 21;
static const int I2C_SCL_PIN = 22;

Adafruit_MPU6050 mpu;
static bool mpuOk = false;

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, I2C_SCL_PIN, I2C_SDA_PIN);

static float pitch0 = 0.0f;
static float roll0 = 0.0f;
static bool baselineValid = false;

static float pitchEma = 0.0f;
static float rollEma = 0.0f;
static const float ORI_EMA_ALPHA = 0.2f;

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

static void readOrientation(float& outPitchDeg, float& outRollDeg) {
  outPitchDeg = 0.0f;
  outRollDeg = 0.0f;
  if (!mpuOk) return;

  sensors_event_t a, g, t;
  mpu.getEvent(&a, &g, &t);

  float ax = a.acceleration.x;
  float ay = a.acceleration.y;
  float az = a.acceleration.z;

  float roll = atan2f(ay, az) * 180.0f / (float)PI;
  float pitch = atan2f(-ax, sqrtf(ay * ay + az * az)) * 180.0f / (float)PI;

  if (!baselineValid) {
    pitch0 = pitch;
    roll0 = roll;
    baselineValid = true;
    pitchEma = 0.0f;
    rollEma = 0.0f;
  }

  float dp = pitch - pitch0;
  float dr = roll - roll0;

  pitchEma = pitchEma + ORI_EMA_ALPHA * (dp - pitchEma);
  rollEma = rollEma + ORI_EMA_ALPHA * (dr - rollEma);

  outPitchDeg = pitchEma;
  outRollDeg = rollEma;
}

static void drawTilt(float pitchDeg, float rollDeg, bool ok) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x12_tf);

  u8g2.drawFrame(0, 0, 128, 64);
  u8g2.drawStr(4, 12, ok ? "MPU6050 OK" : "MPU6050 FAIL");

  int16_t cx = 64;
  int16_t cy = 38;
  int16_t halfLen = 52;

  float roll = rollDeg;
  if (roll > 45.0f) roll = 45.0f;
  if (roll < -45.0f) roll = -45.0f;
  float pitch = pitchDeg;
  if (pitch > 30.0f) pitch = 30.0f;
  if (pitch < -30.0f) pitch = -30.0f;

  float rollRad = roll * (float)PI / 180.0f;
  float pitchPx = -pitch * (18.0f / 30.0f);

  float dx = cosf(rollRad) * halfLen;
  float dy = sinf(rollRad) * halfLen;

  int16_t x1 = (int16_t)lroundf(cx - dx);
  int16_t y1 = (int16_t)lroundf(cy - dy + pitchPx);
  int16_t x2 = (int16_t)lroundf(cx + dx);
  int16_t y2 = (int16_t)lroundf(cy + dy + pitchPx);

  u8g2.drawLine(x1, y1, x2, y2);
  u8g2.drawDisc(cx, cy, 2);
  u8g2.drawLine(cx - 10, cy, cx - 3, cy);
  u8g2.drawLine(cx + 3, cy, cx + 10, cy);

  char buf[32];
  snprintf(buf, sizeof(buf), "P:%+.1f R:%+.1f", (double)pitchDeg, (double)rollDeg);
  u8g2.drawStr(4, 26, buf);

  u8g2.sendBuffer();
}

void setup() {
  Serial.begin(115200);
  delay(200);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(100000);

  u8g2.begin();
  u8g2.setBusClock(100000);

  i2cScanOnce();

  mpuOk = mpu.begin();
  if (mpuOk) {
    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
  }
}

void loop() {
  float pitchDeg = 0.0f;
  float rollDeg = 0.0f;
  readOrientation(pitchDeg, rollDeg);
  drawTilt(pitchDeg, rollDeg, mpuOk);
  delay(50);
}

