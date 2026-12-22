#ifndef TOUCH_H
#define TOUCH_H

#include <Arduino.h>
#include "frequency_input.h"
#include <TFT_eSPI.h>
#include "tft_panel.h"
#include "TEF668X.h"

extern TFTPanel tft;
extern TEF6686 radio;

extern bool advancedRDS;
extern bool afpage;
extern bool afscreen;
extern bool batteryWarningActive;
extern bool keylock;
extern bool rdsstatscreen;
extern void KeyLockFlash();
extern bool batterydetect;
extern bool wifi;
extern bool screenmute;
extern void CycleBatteryDisplay();
extern bool BWtune;
extern bool freqkeypadtune;
extern bool freqBandPicker;
extern byte freqPickerCount;
extern byte freqPickerSel;
extern byte freqPickerBands[];
extern int freqPickerFreqs[];
extern bool leave;
extern bool menu;
extern bool menuopen;
extern bool scandxmode;
extern bool seek;
extern bool touchrepeat;
extern byte afpagenr;
extern byte band;
extern byte BWset;
extern byte BWsettemp;
extern byte EQset;
extern byte iMSset;
extern byte menuitem;
extern void MenuButtonPlace(byte item, int &x, int &y);
extern byte items[];
extern byte menupage;
extern byte tunemode;
extern int menuoption;
extern int freq_in;
extern byte showSWMIBand;

void doTouchEvent(uint16_t x, uint16_t y);

extern void BuildDisplay();
extern void BWSelectorOpen();
extern void BWSelectorPreview();
extern void BWSelectorToggle(bool ims);
extern void BWSelectorClose(bool save);
extern void SelectBand();
extern void BuildAdvancedRDS();
extern void doBandToggle();
extern void doTuneMode();
extern void doStereoToggle();
extern void cancelDXScan();
extern void KeyDown();
extern void KeyUp();
extern void ButtonPress();
extern void DoMenu();
extern void ModeButtonPress();
extern void toggleiMSEQ();
extern void showBWSelector();
extern byte BWSelectorOK();
extern bool BWSlotUsed(byte sel);
extern byte BWSelectorModeAt(byte sel);
extern void BWButtonRect(byte sel, int &x, int &y, int &w, int &h);
extern void BWSelectorDemod(byte demod);
extern byte BWOption(byte sel);
extern void BWOptionChange(byte sel);
extern byte SelectorMode(byte index);
extern void BuildAFScreen();
extern void ShowFreq(int mode);
extern void ShowNum(int val, int color = -1, int colorSmooth = -1);
extern void BuildFreqKeypad();
extern void showFreqKeypad();
extern void FreqKeypadConfirm();
extern void FreqBandPickerLayout(int &startY, int &pitch);
extern void FreqPickerConfirm();
extern void ApplyBandMatch(byte b, int freq);

#endif