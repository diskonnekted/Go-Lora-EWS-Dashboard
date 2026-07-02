# Wiring (ESP32 Dev Module 30-pin)

## GPS NEO-6M
- VCC → 5V atau 3V3
- GND → GND
- TX (GPS) → GPIO16 (ESP32 RX2)
- RX (GPS) → GPIO17 (ESP32 TX2)

## SW1801P (Vibration)
- DO → GPIO27
- VCC → 3V3
- GND → GND

## SW-520D Dual Channel (Tilt)
- DO1 → GPIO32
- DO2 → GPIO33
- VCC → 3V3
- GND → GND

## BMP280 (I2C)
- VCC → 3V3
- GND → GND
- SDA → GPIO21
- SCL → GPIO22

## BH1750 (GY-302) (I2C)
- VCC → 3V3
- GND → GND
- SDA → GPIO21
- SCL → GPIO22
