#include "slideshow.h"
#include "spectrum.h"
#include "gui.h"
#include "constants.h"
#include "pins.h"
#include "icons.h"
#include "rds2.h"
#include "rft.h"
#include "Tuner_Interface.h"
#include "JPEGdecoder.h"
#include <FS.h>
using fs::FS;
#include <SPIFFS.h>
#include <PNGdec.h>                                  // https://github.com/bitbank2/PNGdec

extern void ShowRDSLogo(bool status);

bool logoView = false;

#define LINE_X      212                              // The progress line: the bottom of the PI box
#define LINE_Y      214
#define LINE_WIDTH  106

static enum { IDLE, PROBE, RECEIVE, READY, NONE } state = IDLE;
static unsigned long since, lastTick, lastLine;
static unsigned int tunedTo;
static byte tunedBand = 255;
static int lineDrawn = -1;
static bool iconDirty;
static int32_t lookedFor = -1;                       // The PI SPIFFS was searched for: once per PI, it is slow
static char path[24];

static bool Find(uint16_t pi) {
  for (const char *type : {"png", "jpg"}) {
    snprintf(path, sizeof(path), "/logo_%04X.%s", pi, type);
    if (SPIFFS.exists(path)) return true;
  }
  path[0] = 0;
  return false;
}

bool LogoAvailable() {
  return state == READY;
}

// The PI box is on the screen
static bool MainScreen() {
  return !screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !menu && !BWtune && !logoView;
}

static void Line(int width) {
  tft.fillRect(LINE_X, LINE_Y, LINE_WIDTH, 2, BackgroundColor);
  if (width > 0) tft.fillRect(LINE_X, LINE_Y, width, 2, ActiveColor);
  lineDrawn = width;
  lastLine = millis();
}

// The search ends: the line goes, and RDS2 stops so the bus is free again
static void Finish(bool found) {
  if (Tuner_Rds2_Active()) Rds2Stop();
  if (lineDrawn > 0 && MainScreen()) Line(0);
  lineDrawn = -1;
  state = found ? READY : NONE;
  iconDirty = true;
}

void LogoTick() {
  if (millis() - lastTick < 100) return;
  lastTick = millis();
  const unsigned int tuned = band == BAND_OIRT ? frequency_OIRT : frequency;
  if (band != tunedBand || (band < BAND_GAP && tuned != tunedTo)) {                             // Another station: start again
    if (lineDrawn > 0 && MainScreen()) Line(0);
    if (state == READY) iconDirty = true;                                                       // The RDS logo back
    Rds2Forget();                                                                               // A retune of the same station keeps it
    lookedFor = -1;
    lineDrawn = -1;
    state = IDLE;
    tunedTo = tuned;
    tunedBand = band;
    since = millis();
  }
  if (iconDirty && !menu && !logoView && !screenmute) {
    iconDirty = false;
    RDSstatusold = !RDSstatusold;                                                               // Drawn again, as the one or the other
    ShowRDSLogo(RDSstatus);
  }
  if (band >= BAND_GAP) return;
  if ((state == PROBE || state == RECEIVE) && radio.rds.piLocked && radio.rds.correctPI != lookedFor) {   // Another PI: its own logo
    if (Tuner_Rds2_Active()) Rds2Stop();
    Rds2Forget();
    if (lineDrawn > 0 && MainScreen()) Line(0);
    lineDrawn = -1;
    state = IDLE;
    since = millis();
  }

  switch (state) {
    case IDLE:
      if (!radio.rds.piLocked) {
        since = millis();
        break;
      }
      if (millis() - since < 1500) break;                                                       // The PI of this station, not of the one before
      if (lookedFor != radio.rds.correctPI) {
        lookedFor = radio.rds.correctPI;
        if (Find(radio.rds.correctPI)) {
          state = READY;
          iconDirty = true;
          break;
        }
      }
      if (Tuner_Polar_Locked() || spectrumvisible) break;                                       // Polar stereo never comes with RDS2
      if (Rds2Cycle(0x0E, 3000)) {                                                              // Streams 1 to 3
        state = PROBE;
        since = millis();
      } else {
        state = NONE;                                                                           // Not with this tuner or patch
      }
      break;

    case PROBE:                                                                                 // RDS2 there, and a logo on it?
      if (!Rds2Get().running) {                                                                 // Stopped by a tuning (the bandwidth, for instance): look again
        state = IDLE;
        since = millis();
        break;
      }
      if (RftGet().size) {                                                                      // From now on the stream that brings the missing parts first
        Rds2Smart();
        state = RECEIVE;
        break;
      }
      if ((millis() - since > 6000 && !rds2Groups[1] && !rds2Groups[2] && !rds2Groups[3]) || millis() - since > 30000) Finish(false);
      break;

    case RECEIVE: {
      const RftStatus &file = RftGet();
      if (!Rds2Get().running) {                                                                 // Stopped by a tuning: look again
        if (lineDrawn > 0 && MainScreen()) Line(0);
        lineDrawn = -1;
        state = IDLE;
        since = millis();
        break;
      }
      if (file.saved) {
        Finish(Find(radio.rds.correctPI));
        break;
      }
      if ((file.size && !file.segments) || (file.complete && !file.saved)) {                                   // Too large, or no room for it
        Finish(false);
        break;
      }
      const uint16_t segments = file.segments;                                                  // The RDS2 task clears it for another file
      const int width = segments ? min<int>(file.have * LINE_WIDTH / segments, LINE_WIDTH) : 0;
      if (MainScreen() && (width != lineDrawn || millis() - lastLine > 1000)) Line(width);    // Also after the screen was built again
      break;
    }

    default:
      break;
  }
}

// PNG: the decoder only while it draws, it takes some 45 kB
static PNG *png;
static bool pngInArena = false;                      // The decoder sits in the block of the main screen sprites
static fs::File pngFile;

static void *PngOpen(const char *name, int32_t *size) {
  pngFile = SPIFFS.open(name, "r");
  *size = pngFile ? pngFile.size() : 0;
  return pngFile ? &pngFile : nullptr;
}

static void PngClose(void *) {
  if (pngFile) pngFile.close();
}

static int32_t PngRead(PNGFILE *, uint8_t *buffer, int32_t length) {
  return pngFile.read(buffer, length);
}

static int32_t PngSeek(PNGFILE *, int32_t position) {
  return pngFile.seek(position);
}

static int PngDraw(PNGDRAW *draw) {
  uint16_t line[320];
  png->getLineAsRGB565(draw, line, PNG_RGB565_LITTLE_ENDIAN, png->hasAlpha() ? 0x00000000 : 0xFFFFFFFF);   // Transparent parts on black
  tft.pushImage((320 - png->getWidth()) / 2, (240 - png->getHeight()) / 2 + draw->y, draw->iWidth, 1, line);
  return 1;
}

static bool DrawPng() {
  void *block = FontSprite::ArenaFree(sizeof(PNG));                                             // The sprites are given back: 56 kB in one piece
  pngInArena = block != nullptr;
  png = block ? new (block) PNG : new (std::nothrow) PNG;
  if (!png) return false;
  bool ok = png->open(path, PngOpen, PngClose, PngRead, PngSeek, PngDraw) == PNG_SUCCESS;
  if (ok && (png->getWidth() > 320 || png->getHeight() > 240)) ok = false;                      // The line holds 320
  if (ok) {
    tft.startWrite();
    ok = png->decode(nullptr, 0) == PNG_SUCCESS;
    tft.endWrite();
  }
  png->close();
  if (pngInArena) png->~PNG(); else delete png;
  png = nullptr;
  pngInArena = false;
  return ok;
}

static bool spritesReleased = false;                                                            // The main screen sprites are given back while the logo shows

bool LogoShow() {
  if (state != READY || !path[0]) return false;
  // The PNG decoder takes 45 kB in one piece, and with Wi-Fi on there is no such piece in the heap (Wi-Fi stops for good
  // without memory). The sprites of the main screen sit in one block of 56 kB, so while the picture is drawn they are given
  // back and the decoder uses that block; they come back in LogoClose(). A baseline JPEG needs 2 kB; a progressive one checks for itself
  const bool isPng = strstr(path, ".png");
  if (isPng && heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < 48000U) {
    ReleaseMainSprites();
    spritesReleased = true;
    if (!FontSprite::ArenaFree(sizeof(PNG))) {                                                  // No block (it could not be reserved): not shown
      RestoreMainSprites();
      spritesReleased = false;
      return false;
    }
  } else if (!isPng && heap_caps_get_free_size(MALLOC_CAP_8BIT) < 8000U) {
    return false;
  }
  logoView = true;
  const bool swap = tft.getSwapBytes();
  tft.setSwapBytes(true);                                                                       // The decoders give native colour values
  tft.fillScreen(TFT_BLACK);
  const bool ok = isPng ? DrawPng() : JPEGdecoder(path, tft, 320, 240);
  tft.setSwapBytes(swap);
  if (!ok) LogoClose();
  return ok;
}

void LogoClose() {                                                                              // As the spectrum view does it: every
  if (!logoView) return;                                                                        // field is drawn again, tuning and bandwidth kept
  logoView = false;
  if (spritesReleased) {
    RestoreMainSprites();
    spritesReleased = false;
  }
  const byte previousBW = BWset;
  BuildDisplay();
  SelectBand();
  if (BWset != previousBW) {
    BWset = previousBW;
    doBW();
  }
}

bool LogoLoop() {
  if (!logoView) return false;
  const bool bw = ReadButton(BWBUTTON) == LOW;
  const bool other = rotary || ReadButton(MODEBUTTON) == LOW || ReadButton(BANDBUTTON) == LOW || ReadButton(ROTARY_BUTTON) == LOW;
  if (!bw && !other) return true;
  while (ReadButton(BWBUTTON) == LOW || ReadButton(MODEBUTTON) == LOW || ReadButton(BANDBUTTON) == LOW || ReadButton(ROTARY_BUTTON) == LOW) delay(20);
  delay(50);
  rotary = 0;
  LogoClose();
  if (bw) BWSelectorOpen();                                                                     // BW again: the bandwidth selector
  return true;
}
