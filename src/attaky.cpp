#include "config.h"
#ifdef ATTAKY
#include "attaky.h"
#include <Wire.h>

extern byte displayflip;

static bool busError;
static uint8_t keyState = 0xFF;
static unsigned long keyReadTime;

static void busWrite(uint8_t addr, uint8_t reg, uint8_t value) {
  Wire1.beginTransmission(addr);
  Wire1.write(reg);
  Wire1.write(value);
  if (Wire1.endTransmission() != 0) busError = true;
}

static bool busRead(uint8_t addr, uint8_t reg, uint8_t *buf, uint8_t len) {
  Wire1.beginTransmission(addr);
  Wire1.write(reg);
  if (Wire1.endTransmission() != 0) {
    busError = true;
    return false;
  }
  if (Wire1.requestFrom(addr, len) != len) {
    busError = true;
    while (Wire1.available()) Wire1.read();
    return false;
  }
  for (uint8_t i = 0; i < len; i++) buf[i] = Wire1.read();
  return true;
}

static void busStart() {
  Wire1.begin(ATTAKY_MAIN_SDA, ATTAKY_MAIN_SCL, ATTAKY_I2C_FREQ);
  Wire1.setTimeOut(10);                                                                         // Never block the loop on a hung bus
}

void AttakyInit() {
  pinMode(ATTAKY_BW_PIN, INPUT_PULLUP);                                                        // The ninth key, on its own GPIO
  busStart();
  // AW9523: port 0 are the keys (GPIO inputs), port 1 drives the RGB LED (active low, off)
  // and the touch controller reset on P13, which must be high or the FT6636 never starts.
  busWrite(ATTAKY_AW9523_ADDR, 0x12, 0xFF);                                                     // Port 0 in GPIO mode, not LED mode
  busWrite(ATTAKY_AW9523_ADDR, 0x04, 0xFF);                                                     // Port 0 all inputs
  busWrite(ATTAKY_AW9523_ADDR, 0x05, 0xF0);                                                     // Port 1: P10..P13 outputs
  busWrite(ATTAKY_AW9523_ADDR, 0x03, 0xFF);                                                     // Port 1 high: LEDs off, touch out of reset
  delay(50);
  // FT6636: power and scheme registers, gesture auto switching off
  const uint8_t init[][2] = {{0x88, 0x50}, {0x89, 0x50}, {0xA4, 0x00}};
  for (auto &r : init) {
    busWrite(ATTAKY_FT6636_ADDR, r[0], r[1]);
    delay(50);
  }
  busError = false;
}

uint8_t AttakyKeys() {
  if (millis() != keyReadTime) {                                                                // At most one bus read per millisecond
    uint8_t v;
    keyState = busRead(ATTAKY_AW9523_ADDR, 0x00, &v, 1) ? v : 0xFF;
    keyReadTime = millis();
  }
  return keyState;
}

int AttakyReadButton(uint8_t pin) {
  if (pin < ATTAKY_BUTTON) return digitalRead(pin);
  uint8_t key = pin - ATTAKY_BUTTON;
  if (key > 7) return HIGH;
  return bitRead(AttakyKeys(), key) ? HIGH : LOW;
}

// Brownout detector. ESP-IDF 5 (Arduino core 3) runs it on the ESP32-S3 as an interrupt that
// fires after two clock cycles below the threshold and restarts the chip in software. The
// Attaky supply dips that briefly during power-up, so the chip restarted forever before it
// reached setup(), where the firmware switches the detector off anyway. ESP-IDF 4 only reset
// after 0x3ff cycles, which is why the same board booted on Arduino core 2. This definition
// replaces the ESP-IDF function at link time (objects come before the archives) and leaves the
// detector off from the first instruction.
extern "C" void esp_brownout_init(void) {}

// Backlight: LEDC channel 0 at 5 kHz, 8 bit, set up on the first write only.
#define ATTAKY_BL_CHANNEL 0
static bool backlightReady = false;

void AttakyPwmWrite(uint8_t pin, int value) {
  if (pin != ATTAKY_BACKLIGHT_PIN) return;                                                     // No S-meter output on this board
  if (value < 0) value = 0;
  if (value > 255) value = 255;
  if (!backlightReady) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(ATTAKY_BACKLIGHT_PIN, 5000, 8);
#else
    ledcSetup(ATTAKY_BL_CHANNEL, 5000, 8);
    ledcAttachPin(ATTAKY_BACKLIGHT_PIN, ATTAKY_BL_CHANNEL);
#endif
    backlightReady = true;
  }
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(ATTAKY_BACKLIGHT_PIN, value);
#else
  ledcWrite(ATTAKY_BL_CHANNEL, value);
#endif
}

void AttakyBusCheck() {
  if (!busError) return;
  busError = false;
  Wire1.end();
  busStart();
}

// The panel reports portrait coordinates (0..239 across, 0..319 down); the screen is
// landscape, so x = 320 - raw y and y = raw x. A flipped screen mirrors both axes.
bool AttakyTouchRead(uint16_t &x, uint16_t &y) {
  uint8_t status;
  if (!busRead(ATTAKY_FT6636_ADDR, 0x02, &status, 1)) return false;
  uint8_t points = status & 0x0F;
  if (points < 1 || points > 5) return false;
  uint8_t pt[4];
  if (!busRead(ATTAKY_FT6636_ADDR, 0x03, pt, 4)) return false;
  if ((pt[0] & 0x40) != 0 || (pt[2] & 0xF0) == 0xF0) return false;                             // Lift off, or no touch
  uint16_t rawx = ((pt[0] & 0x0F) << 8) | pt[1];
  uint16_t rawy = ((pt[2] & 0x0F) << 8) | pt[3];
  int sx = 320 - (int)rawy;
  int sy = rawx;
  if (displayflip) {
    sx = 319 - sx;
    sy = 239 - sy;
  }
  x = constrain(sx, 0, 319);
  y = constrain(sy, 0, 239);
  return true;
}

bool AttakyBatteryPresent() {
  Wire1.beginTransmission(ATTAKY_INA219_ADDR);
  if (Wire1.endTransmission() == 0) return true;
  Wire1.beginTransmission(ATTAKY_MAX17048_ADDR);
  return Wire1.endTransmission() == 0;
}

// INA219 first (Power module 1.9), MAX17048 otherwise. Read every 2 s; a failed or
// implausible read keeps the last good value rather than flickering the gauge.
uint16_t AttakyBatteryMilliVolts() {
  static int8_t gauge = -1;
  static uint16_t lastmv;
  static unsigned long lasttime;
  if (gauge >= 0 && lastmv != 0 && millis() - lasttime < 2000) return lastmv;
  if (gauge < 0) {
    Wire1.beginTransmission(ATTAKY_INA219_ADDR);
    gauge = Wire1.endTransmission() == 0 ? 0 : 1;
  }
  uint8_t b[2];
  uint32_t mv = 0;
  if (gauge == 0) {
    if (busRead(ATTAKY_INA219_ADDR, 0x02, b, 2)) mv = (((uint16_t)b[0] << 8 | b[1]) >> 3) * 4;  // Bus voltage, 4 mV per LSB
  } else {
    if (busRead(ATTAKY_MAX17048_ADDR, 0x02, b, 2)) mv = (((uint16_t)b[0] << 8 | b[1]) * 5) / 64;  // VCELL, 78.125 uV per LSB
  }
  if (mv >= 1000 && mv <= 5500) {
    lastmv = mv;
    lasttime = millis();
  }
  return lastmv;
}
#endif
