#pragma once
#include <FS.h>
using fs::FS;
#include <SPIFFS.h>
#include <TFT_eSPI.h>

// From the SI4684 DAB receiver (same author). Draws a baseline or progressive JPEG from SPIFFS in the middle of
// the display. Up to 320x240 pixels, grayscale or YCbCr. False when it cannot be drawn.
bool JPEGdecoder(const char* filename, TFT_eSPI& tft, int displayWidth = 320, int displayHeight = 240);
