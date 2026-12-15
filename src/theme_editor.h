#ifndef THEME_EDITOR_H
#define THEME_EDITOR_H

// Custom themes: three slots next to the seventeen factory themes, edited on the radio with a
// live preview and kept in NVS. The theme list of the display settings shows the filled slots
// after the factory themes and ends with an entry that opens the editor. Based on the theme
// editor written by MCelliotG for the Deepelec DP-666.

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "tft_panel.h"

#define THEME_FACTORY 17                                                                        // Factory themes in Theme[]
#define THEME_SLOTS   3                                                                         // Custom theme slots
#define THEME_EDITOR  (THEME_FACTORY + THEME_SLOTS)                                             // Entry of the theme list that opens the editor

extern bool themeeditor;                                                                        // The editor is on screen

void ThemeLoad();                                                                               // Setup: read the slots, fall back to Essence when the stored theme is empty
void ThemeReset();                                                                              // Factory reset: forget the slots
bool ThemeAvailable(byte n);                                                                    // Factory theme, filled slot or the editor entry
const char* ThemeName(byte n);
byte ThemeShown();                                                                              // The theme on screen; the editor entry keeps the theme before it
byte ThemeBase();                                                                               // Factory theme whose colours doTheme() starts from
void ThemeApply();                                                                              // End of doTheme(): a custom theme puts its own colours in
void ThemeNext(bool dir);                                                                       // Theme list: next or previous available entry
bool ThemeMenuClose();
void ThemeMenuLeave();                                                                         // The theme item was left on the editor entry without opening it: back to the theme shown                                                                          // Theme item closes on the editor entry: run the editor, true when it did

extern TFTPanel tft;
extern TFT_eSprite FrequencySprite;
extern TFT_eSprite FullLineSprite;
extern TFT_eSprite PSSprite;
extern volatile int rotary;
extern bool touchrepeat;
extern byte CurrentTheme;
extern byte hardwaremodel;
extern byte language;
extern unsigned long screensavertimer;
extern unsigned long tottimer;

extern int ActiveColor;
extern int ActiveColorSmooth;
extern int BackgroundColor;
extern int BarInsignificantColor;
extern int BarSignificantColor;
extern int BatteryValueColor;
extern int BatteryValueColorSmooth;
extern int BWAutoColor;
extern int BWAutoColorSmooth;
extern int FrameColor;
extern int FreqColor;
extern int FreqColorSmooth;
extern int GreyoutColor;
extern int InsignificantColor;
extern int InsignificantColorSmooth;
extern int ModBarInsignificantColor;
extern int ModBarSignificantColor;
extern int PrimaryColor;
extern int PrimaryColorSmooth;
extern int RDSBarInsignificantColor;
extern int RDSBarSignificantColor;
extern int RDSColor;
extern int RDSColorSmooth;
extern int RDSDropoutColor;
extern int RDSDropoutColorSmooth;
extern int SecondaryColor;
extern int SecondaryColorSmooth;
extern int SignificantColor;
extern int SignificantColorSmooth;
extern int StereoColor;
extern int WifiColorHigh;
extern int WifiColorLow;

extern void doTheme();
extern void drawIcon(int x, int y, const uint8_t *mask, int w, int h, int color);
extern void LoadFrequencyFont();
extern const char* textUI(uint16_t number);
extern void tftPrint(int8_t offset, const String & text, int16_t x, int16_t y, int color, int smoothcolor, uint8_t fontsize);
#ifdef ATTAKY
extern void AttakyKeyEvents();
extern bool AttakyTouchRead(uint16_t &x, uint16_t &y);
#endif

#endif
