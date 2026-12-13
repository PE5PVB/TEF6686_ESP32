#ifndef CONFIG_H
#define CONFIG_H

// Compile-time options. This file is included by constants.h, so every source file sees the
// same settings. Uncomment a line to enable the option.

#define DYNAMIC_SPI_SPEED       // Dynamic SPI speed, needs https://github.com/PE5PVB/TFT_eSPI_DynamicSpeed
// #define HAS_AIR_BAND         // Air band (make sure you have the air band extension board)
// #define DEEPELEC_DP_66X      // DEEPELEC DP-66X portable: defaults for that model after a factory reset

#endif
