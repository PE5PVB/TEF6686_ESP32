#include "touch.h"
#include "spectrum.h"
#include "slideshow.h"
#include "rds.h"
#include "constants.h"

void doTouchEvent(uint16_t x, uint16_t y) {
  if (batteryWarningActive) {
    batteryWarningActive = false;
    BuildDisplay();
    return;
  }
  if (keylock) {                                                                                // Front panel locked (discussion #353)
    KeyLockFlash();
    return;
  }
  if (logoView) {                                                                               // The RDS2 logo: a touch goes back
    LogoClose();
    return;
  }
  if (spectrumvisible) {
    SpectrumTouch(x, y);
    return;
  }
  if (seek) radio.setUnMute();
  seek = false;
  if (scandxmode) {
    cancelDXScan();
  } else {
    if (menu) {
      if (x > 0 && x < 320 && y > 0 && y < 33) {
        ModeButtonPress();
        return;
      }
      if (menuopen) {                                                     // Menu navigation
        if (x > 18 && x < 78 && y > 150 && y < 190) KeyDown();
        if (x > 240 && x < 300 && y > 150 && y < 190) KeyUp();
        if ((x > 240 && x < 300 && y > 40 && y < 80) || (x > 130 && x < 190 && y > 150 && y < 190)) {
          touchrepeat = false;
          ButtonPress();
        }
        return;
      } else {
        for (byte item = 0; item < items[menupage]; item++) {
          int left, top;
          MenuButtonPlace(item, left, top);
          if (x > left && x < left + 150 && y > top && y < top + 32) {
            menuitem = item;
            menuoption = ITEM1 + item * ITEM_GAP;
            DoMenu();
            break;
          }
        }
        touchrepeat = true;
        return;
      }
    }

    if (!menu && !BWtune && !freqkeypadtune && !freqBandPicker) {                           // All pages except menu
      if (x >= 276 && x < 319 && y >= 1 && y < 30 && batterydetect && !wifi && !screenmute) {   // Battery icon
        touchrepeat = false;
        CycleBatteryDisplay();
        return;
      }
      if (x > 30 && x < 65 && y > 0 && y < 30 && band < BAND_GAP) {
        doStereoToggle();
        return;
      } else if (x > 155 && x < 250 && y > 0 && y < 30) {
        BWSelectorOpen();
        return;
      }
    }

    if (BWtune) {                                                         // BW selector
      byte sel = 0;
      for (byte i = 1; i <= BWSelectorOK() && !sel; i++) {                // same numbering as the rotary cursor
        int bx, by, bw, bh;
        BWButtonRect(i, bx, by, bw, bh);
        if (BWSlotUsed(i) && x > bx && x < bx + bw && y > by && y < by + bh) sel = i;
      }
      if (!sel) return;
      BWsettemp = sel;
      if (sel == BWSelectorOK()) {
        leave = true;
        BWSelectorClose(true);
      } else {
        if (BWOption(sel)) {
          BWOptionChange(sel);
          if (!BWtune) return;                                                                    // Search closes the selector
        } else if (BWSelectorModeAt(sel) != 255) BWSelectorDemod(BWSelectorModeAt(sel));
        else if (band < BAND_GAP && (sel == BW_FM_IMS || sel == BW_FM_EQ)) BWSelectorToggle(sel == BW_FM_IMS);
        else BWSelectorPreview();
        showBWSelector();
      }
      return;
    }

    if (freqBandPicker) {                                                 // Band choice popup (DP-666 entry)
      int startY, pitch;
      FreqBandPickerLayout(startY, pitch);
      for (byte i = 0; i < freqPickerCount; i++) {
        int by = startY + i * pitch;
        if (y >= by && y < by + pitch && x > 10 && x < 310) {
          freqPickerSel = i;
          FreqPickerConfirm();
          return;
        }
      }
      return;
    }

    if (freqkeypadtune) {                                                 // Frequency entry screen
      touchrepeat = false;
      int focus = FreqInputHitTest(x, y);
      if (focus >= 0) {
        freqKeyFocus = focus;
        FreqInputAction(freqKeyFocus);
      }
      return;
    }

    if (!BWtune && !menu && !advancedRDS && !seek && !afscreen && !rdsstatscreen) {   // Normal radio mode
      if (band == BAND_SW && showSWMIBand && x >= 46 && x < 93 && y >= 46 && y < 65 && SpectrumSWGrid()) return;   // Metre band label: the grid
      if (x > 0 && x < 320 && y > 180 && y < 240 && band < BAND_GAP) {
        leave = true;
        BuildAdvancedRDS();
        return;
      } else if (x > 60 && x < 240 && y > 40 && y < 100) {
        touchrepeat = false;
        if (tunemode == TUNE_MEM) {
          doBandToggle();
        } else {
          OpenFreqInput(0);
        }
        return;
      } else if (x > 0 && x < 30 && y > 25 && y < 90) {
        doTuneMode();
        return;
      } else if (x > 250 && x < 320 && y > 50 && y < 80) {
        toggleiMSEQ();
      }
    }

    if (!BWtune && !menu && advancedRDS && !seek && !afscreen) {          // Advanced RDS mode
      if (x > 0 && x < 320 && y > 120 && y < 170) {                       // Back to the normal radio view
        leave = true;
        BuildDisplay();
        SelectBand();
        return;
      } else if (x > 0 && x < 320 && y > 180 && y < 240) {
        BuildAFScreen();
        return;
      }
    }

    if (!BWtune && !menu && !advancedRDS && !seek && rdsstatscreen && !scandxmode) {            // Statistics: the group decoder
      StatTouch(x, y);
      return;
    }

    if (!BWtune && !menu && !advancedRDS && !seek && afscreen) {
      if (x > 0 && x < 320 && y > 100 && y < 170) {
        if (afpagenr == 1) afpagenr = 2; else if (afpagenr == 2 && afpage) afpagenr = 3; else afpagenr = 1;
        BuildAFScreen();
        return;
      }
      if (x > 0 && x < 320 && y > 180 && y < 240) {
        leave = true;
        BuildAdvancedRDS();
        return;
      }
    }
  }
}