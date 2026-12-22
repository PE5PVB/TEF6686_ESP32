#ifndef FREQUENCY_INPUT_H
#define FREQUENCY_INPUT_H
#include <Arduino.h>
#include "config.h"

#ifdef HAS_AIR_BAND
#define FREQ_INPUT_BANDS      6
#else
#define FREQ_INPUT_BANDS      5
#endif
#define FREQ_INPUT_CONTROLS   (FREQ_INPUT_BANDS + 16)
#define FREQ_INPUT_OK         (FREQ_INPUT_CONTROLS - 1)

// Direct frequency entry screen: a preview line, the band buttons and a 4 x 4 keypad.
// Works with touch, the rotary encoder (focus + button), the DP-666 keypad and MODE.
extern byte freqInputBand;              // band the entered number is interpreted in
extern byte freqKeyFocus;               // the band buttons, then the 16 keypad cells
extern const byte freqInputBands[FREQ_INPUT_BANDS];
bool AirBandAvailable();
bool BandSelectable(byte b);             // switched on in the menu
static const char* const freqInputBandNames[] = {"FM", "OIRT", "LW", "MW", "SW", "VHF"};
static const char* const freqInputKeys[16] = {"1", "2", "3", "X", "4", "5", "6", "", "7", "8", "9", "", "C", "0", "<-", "OK"};

inline bool FreqInputControlVisible(byte focus) {
  if (focus < FREQ_INPUT_BANDS) return BandSelectable(freqInputBands[focus]);
  byte key = focus - FREQ_INPUT_BANDS;
  return key < 16 && freqInputKeys[key][0];
}
struct FreqInputRect {
  int x, y, w, h;
  bool contains(uint16_t px, uint16_t py) const {
    return px >= x && px < x + w && py >= y && py < y + h;
  }
};
inline FreqInputRect FreqInputBounds(byte focus) {
  if (focus < FREQ_INPUT_BANDS) {
    byte count = 0, place = 0;                                      // Only the bands that are switched on, in the middle
    for (byte i = 0; i < FREQ_INPUT_BANDS; i++) {
      if (!FreqInputControlVisible(i)) continue;
      if (i < focus) place++;
      count++;
    }
    if (count > 5) return {4 + place * 52, 68, 50, 28};
    return {5 + (5 - count) * 63 / 2 + place * 63, 68, 58, 28};
  }
  byte key = focus - FREQ_INPUT_BANDS;
  return {4 + (key % 4) * 80, 99 + (key / 4) * 34, 74, 34};
}
inline int FreqInputHitTest(uint16_t x, uint16_t y) {
  for (byte focus = 0; focus < FREQ_INPUT_CONTROLS; ++focus)
    if (FreqInputControlVisible(focus) && FreqInputBounds(focus).contains(x, y)) return focus;
  return -1;
}

byte FindBandMatches(int temp, byte* outBands, int* outFreqs);
void OpenFreqInput(int value);
void CancelFreqEntry();
void FreqKeypadConfirm();
void FreqInputAction(byte focus);
void FreqInputNumber(int num);
void FreqInputMove(bool dir);
void FreqInputCycleBand();
void FreqInputBackspace();
void drawFreqInputControl(byte focus);
void showFreqInputStatus();
#endif
