#ifndef PINS_H
#define PINS_H

// GPIO assignment of the reference hardware, and the virtual button numbers of the Attaky
// Radio series (ATTAKY in config.h). Kept out of the .ino: the ino-to-cpp conversion of
// PlatformIO does not evaluate #ifdef and would warn about both sets being defined.
#include "config.h"
#ifdef ATTAKY
#include "attaky.h"
#endif

#ifdef ATTAKY                       // Attaky Radio series: keys and touch over I2C, see attaky.h
#define ROTARY_PIN_A    -1          // No encoder: the LEFT / RIGHT keys turn it (AttakyKeyEvents)
#define ROTARY_PIN_B    -1
#define ROTARY_BUTTON   ATTAKY_BTN_ROTARY
#define PIN_POT         -1          // No squelch pot: use the fixed squelch levels in the menu
#define BATTERY_PIN     -1          // No divider: the fuel gauge on the main bus
#define BANDBUTTON      ATTAKY_BTN_BAND
#define BWBUTTON        ATTAKY_BW_PIN     // The ninth key, on its own GPIO
#define MODEBUTTON      ATTAKY_BTN_MODE
#define CONTRASTPIN     ATTAKY_BACKLIGHT_PIN
#define STANDBYLED      -1
#define SMETERPIN       -1          // analogWrite() ignores an invalid pin
#define TOUCHIRQ        -1          // The capacitive panel is polled
#define EXT_IRQ         ATTAKY_BTN_NONE
#else
#define ROTARY_PIN_A    34
#define ROTARY_PIN_B    36
#define ROTARY_BUTTON   39
#define PIN_POT         35
#define BATTERY_PIN     13
#define BANDBUTTON       4
#define BWBUTTON        25
#define MODEBUTTON      26
#define CONTRASTPIN     2
#define STANDBYLED      19
#define SMETERPIN       27
#define TOUCHIRQ        33
#define EXT_IRQ         14
#endif

#endif
