#ifndef CONFIG_H
#define CONFIG_H

// Compile-time options. This file is included by constants.h, so every source file sees the
// same settings. Uncomment a line to enable the option.

#define DYNAMIC_SPI_SPEED       // Dynamic SPI speed, needs https://github.com/PE5PVB/TFT_eSPI_DynamicSpeed
// #define HAS_AIR_BAND         // Air band (make sure you have the air band extension board)
// #define DEEPELEC_DP_66X      // DEEPELEC DP-66X portable: defaults for that model after a factory reset.
                                // PlatformIO: build the env "dp666", which sets this define. Arduino IDE: uncomment.
// #define ATTAKY               // Attaky Radio series (ESP32-S3 Core + FM/AM module), see src/attaky.h.
                                // PlatformIO: build the env "attaky", which sets this define and the
                                // display settings. Arduino IDE: uncomment, select "ESP32S3 Dev Module"
                                // with 16 MB flash, PSRAM disabled and partitions_attaky.csv, and copy
                                // the TFT_eSPI settings from [env:attaky] in platformio.ini into the
                                // library's User_Setup.h.

#endif
