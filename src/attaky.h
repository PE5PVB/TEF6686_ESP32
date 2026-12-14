#ifndef ATTAKY_H
#define ATTAKY_H

// Attaky Radio series: ESP32-S3 Core with the FM/AM radio module, enabled with ATTAKY in
// config.h. The hardware has no GPIO buttons, encoder, pot, meter or battery divider. Its
// eight keys sit behind an AW9523 I2C expander, the capacitive touch panel is an FT6636 and
// the battery module carries an I2C fuel gauge. Everything that differs from the reference
// hardware lives here; the shared files only carry small ATTAKY blocks.
// Based on the port by Attaky: https://github.com/Attaky-Module/TEF6686_ESP32

#include <Arduino.h>

// Buses. The tuner has its own bus (Wire); keys, touch and the fuel gauge share the main bus (Wire1).
#define ATTAKY_TUNER_SDA        42
#define ATTAKY_TUNER_SCL        41
#define ATTAKY_MAIN_SDA         2
#define ATTAKY_MAIN_SCL         1
#define ATTAKY_I2C_FREQ         400000UL
#define ATTAKY_BACKLIGHT_PIN    14                      // LEDC PWM, see AttakyPwmWrite()

#define ATTAKY_AW9523_ADDR      0x59                    // Key matrix
#define ATTAKY_FT6636_ADDR      0x38                    // Capacitive touch
#define ATTAKY_INA219_ADDR      0x44                    // Fuel gauge on the Power module 1.9
#define ATTAKY_MAX17048_ADDR    0x36                    // Fuel gauge on the Power module 1.0

// Key bits in the AW9523 input register, LOW = pressed
#define ATTAKY_KEY_DOWN         0
#define ATTAKY_KEY_LEFT         1
#define ATTAKY_KEY_SELECT       2
#define ATTAKY_KEY_RIGHT        3
#define ATTAKY_KEY_UP           4
#define ATTAKY_KEY_L1           5
#define ATTAKY_KEY_R1           6
#define ATTAKY_KEY_POWER        7
#define ATTAKY_BW_PIN           38                      // Ninth key, not on the AW9523: GPIO, low = pressed

// Key map. The sketch reads its buttons through ReadButton(); a button number of
// ATTAKY_BUTTON + key answers with that key instead of a GPIO, so every button function
// of the firmware (short and long presses, MODE + BAND key lock, boot combinations, games)
// works unchanged. LEFT / RIGHT turn the encoder, UP / DOWN set the volume and POWER puts
// the screen in standby; those are handled by AttakyKeyEvents() in the sketch.
// Bandwidth has no key: it is set on the touch screen.
#define ATTAKY_BUTTON           200
#define ATTAKY_BTN_MODE         (ATTAKY_BUTTON + ATTAKY_KEY_L1)
#define ATTAKY_BTN_BAND         (ATTAKY_BUTTON + ATTAKY_KEY_R1)
#define ATTAKY_BTN_ROTARY       (ATTAKY_BUTTON + ATTAKY_KEY_SELECT)
#define ATTAKY_BTN_NONE         (ATTAKY_BUTTON + 8)     // Never pressed

#define ATTAKY_VOL_MIN          -20                     // Volume range of this model, the TEF allows -60..+24 dB
#define ATTAKY_VOL_MAX          20

#define ReadButton(pin)         AttakyReadButton(pin)
// analogWrite() of the core re-runs the LEDC timer and pin setup on every call, which the Attaky
// port found to hang the board during redraws and to leave the backlight dark. The backlight
// gets one LEDC channel that is configured once; writes to other pins (S-meter) are dropped.
#define analogWrite(pin, value) AttakyPwmWrite(pin, value)
void AttakyPwmWrite(uint8_t pin, int value);

void AttakyInit();                                      // Main bus, key matrix and touch controller
int AttakyReadButton(uint8_t pin);                      // digitalRead() for GPIO numbers, key state for ATTAKY_BUTTON + key
uint8_t AttakyKeys();                                   // Key register, bit LOW = pressed, read again when stale
void AttakyBusCheck();                                  // Restart the main bus after a failed transfer
bool AttakyTouchRead(uint16_t &x, uint16_t &y);         // Screen coordinates, true while a finger is down
bool AttakyBatteryPresent();                            // A fuel gauge answers on the main bus
uint16_t AttakyBatteryMilliVolts();                     // Pack voltage, 0 when no gauge answered yet

#endif
