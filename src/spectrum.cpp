#include "spectrum.h"
#include "constants.h"
#include "pins.h"
#include "audiocues.h"

// Spectrum view. The band is swept one point per loop pass: tune, wait for the tuner to settle,
// read the level, draw the column. Audio stays muted while a sweep runs. The plot of 292 x 59
// pixels takes the place of the S-meter and the modulation meter; the measurement strip below
// it shows the range, the level and the quality values, and the RDS fields stay where they
// are. Everything that normally draws in that area is held off through SpectrumCovers().
//
// Keys: BW sweeps again, a long BW toggles continuous sweeping, the encoder tunes, its push
// cycles the zoom, a long push toggles the peak hold, BAND changes the band, a long BAND switches
// between the auto scale (the weakest reading at the bottom, the strongest at the top, the
// default) and the fixed 0 - 80 dBuV scale, and MODE closes the view. On the touch models a tap on the plot tunes there, a tap on the frequency changes the
// band, a long press on it sweeps again, and a tap on the measurement strip shows the PTY
// instead of the quality values.
//
// On short wave BAND opens a grid of the fifteen metre bands instead of the next band; the grid
// also opens from the main screen with BW + BAND or a tap on the metre band label.
//
// A DX scan starts with one snapshot sweep and then fills the plot with its own readings: a
// grey mark for a memory channel, yellow where the scan found a signal, green where it
// confirmed a PI. MODE hides the plot and lets the scan go on, BW + MODE brings it back, a
// long BW stops the scan and keeps the plot, tuning stops the scan.

bool spectrumvisible;

#define PLOT_LEFT      26                                                                       // First column of the plot
#define PLOT_COLUMNS   292
#define PLOT_TOP       102
#define PLOT_ROWS      59
#define LONG_PRESS     1000                                                                     // ms, same as the other long presses
#define LONG_TOUCH     700                                                                      // ms
#define SETTLE_FM      9                                                                        // ms between tuning and reading the level
#define SETTLE_AM      11

// Sweep range. Units are 10 kHz on FM and OIRT, 1 kHz on the AM bands.
struct Range {
  int lo, hi, step;
  int points() const { return (hi - lo + step - 1) / step + 1; }
  int freq(int i) const { int f = lo + i * step; return f > hi ? hi : f; }
  int column(int f) const { return hi == lo ? 0 : ((f - lo) * (PLOT_COLUMNS - 1) + (hi - lo) / 2) / (hi - lo); }
  int snap(int f, int stride, int origin) const {                                              // Nearest frequency on the tuning grid inside the range
    int a = origin + ((lo - origin + stride - 1) / stride) * stride;
    if (lo < origin) a = origin - ((origin - lo) / stride) * stride;
    if (a > hi) return f < lo ? lo : f > hi ? hi : f;
    if (f <= a) return a;
    int i = (f - a + stride / 2) / stride, last = (hi - a) / stride;
    return a + (i > last ? last : i) * stride;
  }
  void window(int center, int width, int stride) {                                             // Zoom: a window of the given width around a frequency
    if (hi - lo > width) {
      int a = center - width / 2;
      if (a < lo) a = lo;
      if (a > hi - width) a = hi - width;
      lo = a;
      hi = a + width;
    }
    step = stride;
  }
};

static uint16_t blend565(uint16_t a, uint16_t b, int t, int n) {
  const int u = n - t;
  return (((((a >> 11) * u + (b >> 11) * t) + n / 2) / n) << 11) |
         (((((a >> 5 & 63) * u + (b >> 5 & 63) * t) + n / 2) / n) << 5) |
         (((a & 31) * u + (b & 31) * t + n / 2) / n);
}

// Colour of a pixel at a given height, blue at the bottom through green and yellow to red at
// the top. Absolute, so a weak station is blue and a strong one red in every theme.
static uint16_t SpectrumInk(int y) {
  const uint16_t stops[] = {0x015e, 0x04df, 0x068b, 0x2e60, 0xe720, 0xfd00, 0xf900};
  const int at[] = {0, 5, 11, 17, 25, 31, 38};
  for (int i = 1; i < 7; i++) if (y <= at[i]) return blend565(stops[i - 1], stops[i], y - at[i - 1], at[i] - at[i - 1]);
  return stops[6];
}

// Short wave metre bands, used as sweep range on SW; a frequency outside them gets a 1 MHz window.
struct ShortBand { int meters, lo, hi; unsigned int *last; };
#define SWROW(n) {n, FREQ_SW_##n##M_START, FREQ_SW_##n##M_END, &frequency_MIBand_##n##M}
static const ShortBand swbands[] = {
  SWROW(160), SWROW(120), SWROW(90), SWROW(75), SWROW(60),
  SWROW(49), SWROW(41), SWROW(31), SWROW(25), SWROW(22),
  SWROW(19), SWROW(16), SWROW(15), SWROW(13), SWROW(11)
};
#undef SWROW

static int SWIndex(int f) {
  for (int i = 0; i < 15; i++) if (f >= swbands[i].lo && f <= swbands[i].hi) return i;
  return -1;
}

static bool OnFM() { return band < BAND_GAP; }

static int Current() {
  return band == BAND_FM ? frequency : band == BAND_OIRT ? frequency_OIRT : frequency_AM;
}

static void TuneRaw(int f) {
  if (OnFM()) radio.SetFreq(f); else radio.SetFreqAM(f);
}

static Range Limits(int zoom) {
  Range r;
  int f = Current();
  if (band == BAND_FM) r = {int(LowEdgeSet) * 10, int(HighEdgeSet) * 10, 10};
  else if (band == BAND_OIRT) r = {int(LowEdgeOIRTSet), int(HighEdgeOIRTSet), 5};
  else if (band == BAND_LW) r = {int(LWLowEdgeSet), int(LWHighEdgeSet), 9};
  else if (band == BAND_MW) r = {int(MWLowEdgeSet), int(MWHighEdgeSet), lwmwstepsize ? 10 : 9};
  else {
    int i = SWIndex(f);
    if (i >= 0) r = {swbands[i].lo, swbands[i].hi, 5};
    else {
      r = {int(SWLowEdgeSet), int(SWHighEdgeSet), 5};
      r.window(f, 1000, 5);
    }
  }
  if (zoom) {
    int w = OnFM() ? (zoom == 1 ? 1000 : zoom == 2 ? 400 : 200) : (zoom == 1 ? 200 : zoom == 2 ? 100 : 50);
    r.window(f, w, OnFM() ? (zoom == 1 ? 5 : zoom == 2 ? 2 : 1) : 1);
  }
  return r;
}

static String Label(int f) {
  return OnFM() ? String(f / 100.0 + (band == BAND_FM ? ConverterSet : 0), 2) : String(f);
}

static String BandName() {
  if (band == BAND_SW) {
    int i = SWIndex(Current());
    return i < 0 ? String(textUI(359)) : String(swbands[i].meters) + "m";
  }
  return band == BAND_FM ? "FM" : band == BAND_OIRT ? "OIRT" : band == BAND_LW ? "LW" : "MW";
}

static int DialStep() {                                                                         // Encoder step in the units of the band, like the main screen
  static const int steps[] = {1, 1, 10, 100, 1000};
  if (stepsize && stepsize < 5) return steps[stepsize];
  if (band == BAND_FM) return fmdefaultstepsize == 0 ? 5 : fmdefaultstepsize == 2 ? 20 : 10;
  if (band == BAND_OIRT) return 3;
  return band == BAND_SW ? 5 : lwmwstepsize ? 10 : 9;
}

// Level in 0.1 dBuV to a bin height of 1..201 on a 0.4 dB scale; 0 marks a missing sample.
static uint8_t Height(int db) {
  int value = unit == 1 ? db + 109 : unit == 2 ? db - 1088 + 1100 : db;
  return 1 + (constrain(value, 0, 800) + 2) / 4;
}

static void Print(const String &s, int x, int y, int color) {
  tftPrint(ACENTER, s, x, y, color, BackgroundColor, 16);
}

bool SpectrumCovers() {
  return spectrumvisible;
}

// Sweep state.
static Range range;
static uint8_t level[PLOT_COLUMNS], peak[PLOT_COLUMNS], marks[PLOT_COLUMNS];
static int zoom, point, painted = -1;
static bool running, continuous, hold, waiting, autoscale = true;
static int scaleLo = 1, scaleHi = 201;                                                          // Bin heights at the bottom and the top of the plot
static bool dxView, hidden;                                                                     // The plot shows DX scan results; it was hidden with MODE during the scan
static unsigned long started;
static int oldCursor = -10, drawnFreq = -1, drawnBand = -1;
static bool ptyPage;
static unsigned long lastInfo;
static String previousInfo;
extern mem presets[];

// The measurement strip: range limits, level, and the quality values or the PTY. It is the
// same 308 x 19 sprite the radiotext uses, which repaints it from scratch.
static void InfoRow(bool force) {
  if (!force && millis() - lastInfo < 200) return;
  lastInfo = millis();
  int v = unit == 1 ? (SStatus * 100 + 10875) / 100 : unit == 2 ? SStatus - 1088 : SStatus;
  String levelText = running ? "..." : String(v / 10.0, 1) + " " + String(unitString[unit]);
  String cn = tuned && CN ? String(int(CN)) : String("--");
  String us = String(constrain(map(US, 0, 1000, 0, 99), 0, 99)) + "%";
  String mp = String(constrain(map(MP, 0, 1000, 0, 99), 0, 99)) + "%";
  String detail = ptyPage ? String("PTY ") + (PTYold.length() ? PTYold : String("--")) : "CN " + cn + "  US " + us + "  MP " + mp;
  if (!OnFM()) detail = BandName() + "  CN " + cn + " dB";
  if (running) detail = continuous ? "AUTO" : "";
  bool dim = OnFM() && ptyPage && (!RDSstatus || dropout);
  String key = levelText + detail + (dim ? "-" : "+");
  if (!force && key == previousInfo) return;
  previousInfo = key;

  TFT_eSprite &row = FullLineSprite;
  uint8_t datum = row.getTextDatum();
  row.fillSprite(BackgroundColor);
  row.setTextDatum(TL_DATUM);
  row.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
  int left = row.drawString(Label(range.lo), 0, 2) + 5;
  int right = 308 - row.textWidth(Label(range.hi)) - 4;
  row.drawString(Label(range.hi), right + 4, 2);
  row.setTextColor(ActiveColor, ActiveColorSmooth, false);
  int start = left + row.drawString(levelText, left, 2) + 5;
  if (hold) row.fillTriangle(left - 5, 2, left - 5, 7, left - 1, 4, ActiveColor);
  if (continuous) row.fillCircle(right + 1, 9, 2, SignificantColor);
  if (OnFM() && !ptyPage && !running && row.textWidth(detail) > right - start) detail = "CN" + cn + " US" + us + " MP" + mp;
  if (OnFM() && !ptyPage && !running && row.textWidth(detail) > right - start) detail = "CN " + cn + "  MP " + mp;
  if (OnFM() && ptyPage) row.setTextColor(dim ? RDSDropoutColor : RDSColor, dim ? RDSDropoutColorSmooth : RDSColorSmooth, false);
  if (start < right) {
    row.setViewport(start, 0, right - start, 19, false);
    int x = start + max(0, (right - start - row.textWidth(detail)) / 2);
    if (OnFM() && !ptyPage && !running) {                                                      // Values in the primary colour, labels and units in the active colour
      for (unsigned int i = 0; i < detail.length();) {
        bool number = isDigit(detail[i]);
        unsigned int j = i + 1;
        while (j < detail.length() && bool(isDigit(detail[j])) == number) ++j;
        row.setTextColor(number ? PrimaryColor : ActiveColor, number ? PrimaryColorSmooth : ActiveColorSmooth, false);
        x += row.drawString(detail.substring(i, j), x, 2);
        i = j;
      }
    } else {
      row.drawString(detail, x, 2);
    }
    row.resetViewport();
  }
  row.setTextDatum(datum);
  row.pushSprite(6, 161);
}

// Auto scale: the lowest and the highest reading of the sweep set the bottom and the top of the
// plot, with at least 10 dB between them so an empty band does not blow up its noise.
static void Scale() {
  scaleLo = 1;
  scaleHi = 201;
  if (!autoscale) return;
  int lo = 201, hi = 1;
  for (int x = 0; x < PLOT_COLUMNS; x++) {
    if (!level[x]) continue;
    lo = min(lo, int(level[x]));
    hi = max(hi, int(level[x]));
  }
  if (hi <= lo) return;
  if (hi - lo < 25) {
    lo = constrain((lo + hi) / 2 - 12, 1, 201 - 25);
    hi = lo + 25;
  }
  scaleLo = lo;
  scaleHi = hi;
}

// Bin height 1..201 to a pixel row on the plot, 0 stays 0 (no sample).
static int Row(int h) {
  if (!h) return 0;
  const int rows = PLOT_ROWS;
  if (!autoscale) return 1 + ((h - 1) * (rows - 1) + 100) / 200;
  return constrain(1 + ((h - scaleLo) * (rows - 1) + (scaleHi - scaleLo) / 2) / (scaleHi - scaleLo), 1, rows);
}

// Grid and scale around the plot. The labels of the auto scale are in the active colour.
static void Axes() {
  tft.fillRect(1, 101, 318, 79, BackgroundColor);
  for (int i = 0; i < 5; i++) {
    int y = PLOT_TOP + (i * 58 + 2) / 4;
    for (int x = PLOT_LEFT; x <= 317; x += 3) tft.drawPixel(x, y, GreyoutColor);
    if (i % 2 == 0) {
      int value;
      if (autoscale) {
        int h = scaleHi - (scaleHi - scaleLo) * i / 4;                                          // Height to dB: 0.4 dB a step
        value = ((h - 1) * 4 + 5) / 10 + (unit == 2 ? -110 : 0);
      } else {
        value = (unit == 2 ? -30 : 80) - 20 * i;
      }
      tftPrint(ARIGHT, String(value), 24, 101 + 11 * i, autoscale ? ActiveColor : SecondaryColor, autoscale ? ActiveColorSmooth : SecondaryColorSmooth, 16);
    }
  }
  InfoRow(true);
}

// One pixel column: the gradient up to the level, the grid dots, the peak hold line, the DX
// scan mark and the cursor of the tuned frequency (three columns wide, blended towards white).
static void Column(int x, int cursor = -10) {
  uint16_t pixels[PLOT_ROWS];
  const int rows = PLOT_ROWS;
  int h = Row(level[x]), distance = abs(x - cursor);
  int peakY = Row(peak[x]);
  for (int y = 0; y < rows; y++) {
    int d = rows - 1 - y;
    bool dot = ((d % 29 == 0 || d % 29 == 15) && x % 3 == 0) || (x % 32 == 0 && d % 3 == 0);
    uint16_t color = dot ? GreyoutColor : BackgroundColor;
    if (y < h) {
      color = SpectrumInk((y * 38 + (rows - 1) / 2) / (rows - 1));
      if (dot) color = blend565(color, GreyoutColor, 1, 6);
    }
    if (hold && peakY > h && y == peakY - 1) color = ActiveColor;
    if (dxView && marks[x] && y >= min(rows - 3, h) && y < min(rows - 3, h) + 3) color = marks[x] == 3 ? Green : marks[x] == 2 ? Yellow : PureGrey;
    if (distance <= 1) color = blend565(color, 0xffff, distance ? 1 : 2, 5);
    pixels[d] = color;
  }
  tft.pushImage(PLOT_LEFT + x, PLOT_TOP, 1, rows, pixels);
}

static void Cursor(bool full = false) {
  int f = Current(), now = f >= range.lo && f <= range.hi ? range.column(f) : -10;
  if (full) {
    for (int x = 0; x < PLOT_COLUMNS; x++) Column(x, now);
  } else if (now != oldCursor) {
    for (int c : {oldCursor, now}) for (int x = c - 1; x <= c + 1; x++) if (x >= 0 && x < PLOT_COLUMNS) Column(x, now);
  }
  oldCursor = now;
  drawnFreq = f;
  drawnBand = band;
}

static void Plot() {
  Axes();
  Cursor(true);
}

// An empty plot of the current range with the memory channels marked, filled by the DX scan.
static void LiveRange() {
  range = Limits(zoom);
  memset(level, 0, sizeof level);
  memset(peak, 0, sizeof peak);
  memset(marks, 0, sizeof marks);
  if (scanstart <= scanstop) {
    for (int i = scanstart; i <= scanstop; i++) {
      int f = presets[i].frequency;
      if (presets[i].band == band && f >= range.lo && f <= range.hi) marks[range.column(f)] = 1;
    }
  }
  Plot();
}

// Start a sweep. With reset the range follows the zoom and the peak hold starts over.
// The sweep measures through the narrowest filter, 56 kHz on FM and 3 kHz on AM, so a strong
// station does not spill into the neighbouring columns. Only the tuner is set; the chosen
// bandwidth stays as it is and comes back when the sweep ends.
static void SweepBandwidth() {
  if (OnFM()) radio.setFMBandw(56); else radio.setAMBandw(3);
}

static void TunedBandwidth() {
  static const uint16_t fm[] = {0, 56, 64, 72, 84, 97, 114, 133, 151, 168, 184, 200, 217, 236, 254, 287, 311};
  static const uint16_t am[] = {0, 3, 4, 6, 8};
  if (OnFM()) {
    if (BWset == 0 || BWset > 16) radio.setFMABandw(); else radio.setFMBandw(fm[BWset]);
  } else {
    radio.setAMBandw(am[BWset > 4 || BWset == 0 ? 1 : BWset]);
  }
}

static void Begin(bool reset) {
  if (!OnFM()) ptyPage = false;
  if (!scandxmode) dxView = false;
  if (reset) {
    range = Limits(zoom);
    memset(peak, 0, sizeof peak);
  }
  memset(level, 0, sizeof level);
  running = true;
  waiting = false;
  point = 0;
  painted = -1;
  radio.setMute();
  SweepBandwidth();
  Axes();
  tft.fillRect(46, 46, 200, 50, BackgroundColor);
  Print(textUI(358), 153, 47, PrimaryColor);
}

// Back to the tuned frequency after a sweep.
static void Restore() {
  if (!running) return;
  running = false;
  waiting = false;
  TunedBandwidth();
  TuneRaw(Current());
  delay(OnFM() ? 6 : 9);
  radio.clearRDS(fullsearchrds);
  aftimer = millis();
  if (SQ || XDRMute) radio.setMute(); else radio.setUnMute();
  ShowFreq(0);
  if (!OnFM()) TuneRaw(Current());
  BWreset = true;
}

// One sweep point per call: tune, come back after the settling time, read and draw.
static void Tick() {
  if (!running) return;
  int f = range.freq(point);
  if (!waiting) {
    TuneRaw(f);
    started = millis();
    waiting = true;
    return;
  }
  if (millis() - started < (OnFM() ? SETTLE_FM : SETTLE_AM)) return;
  waiting = false;
  int16_t db = 0, offset;
  uint16_t a, b, bw, m;
  int8_t cn;
  bool ok = OnFM() ? radio.getStatus(db, a, b, offset, bw, m, cn) : radio.getStatusAM(db, a, b, offset, bw, m, cn);
  int x = range.column(f);
  int h = ok ? Height(db) : 0;
  for (int j = painted + 1; j < x; j++) {                                                       // Columns between two sweep points are interpolated
    int y = painted < 0 ? h : level[painted] + (h - level[painted]) * (j - painted) / (x - painted);
    level[j] = y;
    if (y > peak[j]) peak[j] = y;
    Column(j);
  }
  if (h > level[x]) level[x] = h;
  if (level[x] > peak[x]) peak[x] = level[x];
  Column(x);
  painted = x;
  if (x < PLOT_COLUMNS - 1) tft.drawFastVLine(PLOT_LEFT + 1 + x, PLOT_TOP, PLOT_ROWS, SignificantColor);
  point++;
  if (point % 8 == 1 || point == range.points()) {
    tft.fillRect(46, 68, 200, 22, BackgroundColor);
    Print(Label(f) + "   " + String(point * 100 / range.points()) + "%", 153, 70, ActiveColor);
  }
  if (point == range.points()) {
    Scale();
    if (continuous) {
      Begin(false);
    } else {
      Restore();
      Plot();
      if (scandxmode) scantimer = millis();
    }
  }
}

static void Tune(int f) {
  if (Current() == f) return;
  if (tunemode == TUNE_MEM) {
    tunemode = TUNE_MAN;
    ShowTuneMode();
  }
  ApplyBandMatch(band, f);
  if (band == BAND_SW) DivdeSWMIBand();
  store = true;
  if (XDRGTKUSB || XDRGTKTCP) AnnounceFreq();
}

// Leave the view: the main screen is rebuilt with the tuning and the bandwidth kept.
static void Home() {
  const byte previousBW = BWset;
  BuildDisplay();
  leave = true;
  SelectBand();
  if (BWset != previousBW) {
    BWset = previousBW;
    doBW();
  }
  if (band > BAND_GAP && band != BAND_AIR) radio.SetFreqAM(Current());
}

static void Close() {
  spectrumvisible = false;
  Restore();
  cueBack();
  Home();
  if (scandxmode) {                                                                             // The scan goes on without the plot
    hidden = true;
    ShowMemoryPos();
    BWreset = true;
    scantimer = millis();
  }
}

// Input. The buttons are read through ReadButton() so the Attaky keys work too; a press is
// reported on release, as a short or a long one. The touch events come in through SpectrumTouch().
enum SpectrumKey { KEY_NONE, KEY_BACK, KEY_BAND, KEY_HOLDBAND, KEY_WIDTH, KEY_HOLDWIDTH, KEY_CLICK, KEY_HOLDCLICK, KEY_PREV, KEY_NEXT };
static int held;
static unsigned long heldSince;
static bool ignoreKeys;                                                                         // The opening chord is still held
static bool touchPlot, touchFreq;                                                               // A finger landed on the plot or on the frequency, decided on release
static unsigned long touchAt;
static uint16_t touchX;

static int Buttons() {
  return ReadButton(MODEBUTTON) == LOW ? 1 : ReadButton(BANDBUTTON) == LOW ? 2 : ReadButton(BWBUTTON) == LOW ? 3 : ReadButton(ROTARY_BUTTON) == LOW ? 4 : 0;
}

static bool TouchRead(uint16_t &x, uint16_t &y) {
#ifdef ATTAKY
  return AttakyTouchRead(x, y);
#else
  return hardwaremodel == PORTABLE_TOUCH_ILI9341 && tft.getTouchRawZ() > 100 && tft.getTouch(&x, &y) && x < 320 && y < 240;
#endif
}

static bool TouchDown() {
  uint16_t x, y;
  return TouchRead(x, y);
}

// While a sweep runs the main loop does not reach its touch reader, so the panel is read here.
static void TouchWhileSweeping() {
  static bool finger;
  uint16_t x, y;
  if (!TouchRead(x, y)) {
    finger = false;
    return;
  }
  if (finger) return;
  finger = true;
  SpectrumTouch(x, y);
}

static void WaitForRelease() {
  while (Buttons()) delay(5);
  rotary = 0;
  touchrepeat = false;
  screensavertimer = tottimer = millis();
}

static SpectrumKey Poll() {
  int b = Buttons();
  if (ignoreKeys) {
    if (b) return KEY_NONE;
    ignoreKeys = false;
  }
  if (b == 1) {                                                                                 // MODE acts at once, like leaving every other screen
    held = 0;
    WaitForRelease();
    return KEY_BACK;
  }
  if (held) {
    if (b) return KEY_NONE;
    int k = held;
    held = 0;
    bool longpress = millis() - heldSince >= LONG_PRESS;
    if (k == 2) return longpress ? KEY_HOLDBAND : KEY_BAND;
    if (k == 3) return longpress ? KEY_HOLDWIDTH : KEY_WIDTH;
    return longpress ? KEY_HOLDCLICK : KEY_CLICK;
  }
  if (b) {
    held = b;
    heldSince = millis();
    return KEY_NONE;
  }
  if (rotary) {
    int d = rotary;
    rotary = 0;
    return d < 0 ? KEY_NEXT : KEY_PREV;                                                         // -1 is a step up on the main screen, the encoder direction setting is already applied
  }
  return KEY_NONE;
}

static void TuneStep(int dir, int tapped) {
  int f = Current();
  int step = DialStep(), origin = band == BAND_OIRT ? int(LowEdgeOIRTSet) : band == BAND_FM && step == 20 ? 10 : 0;
  if (tapped >= 0) f = range.lo + (constrain(tapped - PLOT_LEFT, 0, PLOT_COLUMNS - 1) * (range.hi - range.lo) + (PLOT_COLUMNS - 1) / 2) / (PLOT_COLUMNS - 1);
  else f += step * dir;
  Tune(range.snap(f, step, origin));
  ShowFreq(0);
  if (!OnFM()) TuneRaw(Current());
  InfoRow(true);
  Cursor();
}

// Returns false when the view closes.
static bool ChooseSW();

static bool Input() {
  SpectrumKey k = Poll();
  if (k == KEY_BACK) return false;
  if (k != KEY_NONE) touchPlot = touchFreq = false;

  int tapped = -1;
  if (touchPlot && !TouchDown()) {
    touchPlot = false;
    tapped = touchX;
  }
  if (touchFreq && (!TouchDown() || millis() - touchAt >= LONG_TOUCH)) {
    touchFreq = false;
    continuous = false;
    k = millis() - touchAt >= LONG_TOUCH ? KEY_WIDTH : KEY_BAND;
  }

  if (scandxmode) {                                                                             // The scan drives the plot
    if (k == KEY_HOLDWIDTH) {                                                                   // Stop the scan, keep the plot
      Restore();
      cancelDXScan();
      Plot();
      return true;
    }
    if (k == KEY_HOLDBAND) {                                                                    // Auto scale follows the readings so far
      autoscale = !autoscale;
      Scale();
      if (!running) Plot();
      return true;
    }
    if (k == KEY_WIDTH || k == KEY_BAND) return true;
    if (k == KEY_CLICK) {                                                                       // Zoom: an empty window around the scan position
      Restore();
      zoom = (zoom + 1) % 4;
      LiveRange();
      scantimer = millis();
      return true;
    }
    if (k == KEY_NEXT || k == KEY_PREV || tapped >= 0) {                                        // Tuning stops the scan
      Restore();
      cancelDXScan();
    }
  }

  if (k == KEY_HOLDWIDTH) {
    continuous = !continuous;
    if (!continuous) {
      Restore();
      Plot();
    } else {
      Begin(false);
    }
  } else if (k == KEY_WIDTH) {
    Begin(false);
  } else if (k == KEY_HOLDCLICK) {
    hold = !hold;
    memcpy(peak, level, sizeof peak);
    if (!running) Plot();
  } else if (k == KEY_CLICK) {
    zoom = (zoom + 1) % 4;
    Begin(true);
  } else if (k == KEY_HOLDBAND) {                                                               // Auto scale; during a sweep it applies when the sweep ends
    autoscale = !autoscale;
    if (!running) {
      Scale();
      Plot();
    }
  } else if (k == KEY_BAND) {
    Restore();
    if (band == BAND_SW) {                                                                      // The metre band grid instead of the next band
      if (!ChooseSW()) {
        Home();
        Plot();
        return true;
      }
    } else {
      if (tunemode == TUNE_MEM) tunemode = TUNE_MAN;
      doBandToggle();
      if (band == BAND_AIR) return false;
    }
    Home();
    zoom = 0;
    Begin(true);
  } else if (!running && (k == KEY_NEXT || k == KEY_PREV || tapped >= 0)) {
    TuneStep(k == KEY_NEXT ? 1 : -1, tapped);
  }
  return true;
}

void SpectrumTouch(uint16_t x, uint16_t y) {
  screensavertimer = tottimer = millis();
  touchrepeat = false;
  if (y < 32) {                                                                                 // Top strip: leave, like MODE
    Close();
    return;
  }
  if (running) return;
  if (y >= 161) {
    if (y < 180 && OnFM()) {                                                                    // Measurement strip: quality values or PTY
      ptyPage = !ptyPage;
      InfoRow(true);
    }
    return;
  }
  if (y >= 101) {                                                                               // The plot: tune there
    touchPlot = true;
    touchAt = millis();
    touchX = x;
    return;
  }
  if (y >= 32) {
    if (x > 60 && x < 240 && y > 40) {                                                          // The frequency: next band, or hold to sweep again
      touchFreq = true;
      touchAt = millis();
      return;
    }
    if (x < 43 && y > 33) {
      doTuneMode();
    } else if (x >= 248 && y >= 36 && y < 55) {                                                 // Bandwidth badge: the selector takes over the screen
      spectrumvisible = false;
      Restore();
      Home();
      WaitForRelease();
      BWSelectorOpen();
    } else if (x >= 248 && y >= 55 && y < 80) {
      toggleiMSEQ();
    }
  }
}

// Short wave metre band grid: fifteen tiles, the encoder or BAND moves, its push or a tap picks
// the band and tunes to the last frequency used there, or to its lower edge. MODE leaves the
// grid. Returns true when a band was chosen.
static void Tile(int x, int y, int w, int h, const String &s, bool on) {
  int bg = on ? ActiveColor : FrameColor;
  tft.fillRoundRect(x + 1, y + 1, w - 2, h - 2, 4, bg);
  tft.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 4, ActiveColor);
  tftPrint(ACENTER, s, x + w / 2, y + (h - 16) / 2, on ? BackgroundColor : ActiveColor, bg, 16);
}

static bool ChooseSW() {
  int index = SWIndex(Current()), old = -1;
  if (index < 0) index = 5;                                                                     // 49 m
  bool finger = TouchDown();
  tft.fillScreen(BackgroundColor);
  tftPrint(ALEFT, "SW", 8, 10, ActiveColor, ActiveColorSmooth, 16);
  for (;;) {
    if (old != index) {
      for (int i = 0; i < 15; i++) if (old < 0 || i == old || i == index) Tile((i % 5) * 64, 36 + (i / 5) * 50, 64, 50, String(swbands[i].meters) + " m", i == index);
      old = index;
      tft.fillRect(40, 4, 280, 28, BackgroundColor);
      tftPrint(ARIGHT, String(swbands[index].lo) + " - " + String(swbands[index].hi) + " kHz", 312, 10, PrimaryColor, PrimaryColorSmooth, 16);
    }
    SpectrumKey k = Poll();
    if (k == KEY_BACK) return false;
    if (k == KEY_NEXT || k == KEY_BAND || k == KEY_HOLDBAND) index = (index + 1) % 15;
    if (k == KEY_PREV) index = (index + 14) % 15;
    if (k == KEY_CLICK) break;
    uint16_t x, y;
    if (TouchRead(x, y)) {
      if (finger) continue;
      finger = true;
      if (y < 36) return false;
      if (y >= 186) continue;
      index = (y - 36) / 50 * 5 + x / 64;
      break;
    }
    finger = false;
  }
  const ShortBand &s = swbands[index];
  int f = *s.last;
  Tune(f >= s.lo && f <= s.hi ? f : s.lo);
  return true;
}

// The grid from the main screen. Returns false when it does not apply, so the key goes on.
bool SpectrumSWGrid() {
  if (band != BAND_SW || spectrumvisible || screenmute || keylock || menu || memorystore || scandxmode || XDRScan || freq_in) return false;
  if (advancedRDS || afscreen || rdsstatscreen) return false;
  WaitForRelease();
  cueOpen();
  if (!ChooseSW()) cueBack();
  Home();
  WaitForRelease();
  return true;
}

// Common start: the keys still held from the opening chord are ignored until released, so the
// sweep starts on the press itself.
static void Show() {
  ignoreKeys = true;
  rotary = 0;
  touchrepeat = false;
  screensavertimer = tottimer = millis();
  held = 0;
  ptyPage = touchPlot = touchFreq = false;
  continuous = false;
  hold = false;
  zoom = 0;
  previousInfo = "";
  spectrumvisible = true;
}

bool SpectrumOpen() {
  if (screenmute || freq_in || advancedRDS || afscreen || rdsstatscreen || menu || keylock || scandxmode || memorystore || band == BAND_AIR || XDRScan) return false;
  cueOpen();
  Show();
  Begin(true);
  return true;
}

static bool DXShow() {
  if (!scandxmode || !OnFM() || screenmute || keylock || spectrumvisible) return false;
  if (hidden && dxView && drawnBand == band && Current() >= range.lo && Current() <= range.hi) { // Back as it was, zoom included
    int keep = zoom;
    Show();
    zoom = keep;
    hidden = false;
    Plot();
    return false;
  }
  Show();
  hidden = false;
  dxView = true;
  LiveRange();
  return true;
}

void SpectrumDXStart() {
  hidden = false;
  if (DXShow()) Begin(true);                                                                    // One snapshot of the band, the scan fills in the rest
}

void SpectrumDXShow() {
  DXShow();
}

// A reading of the DX scan on the frequency it sits on: level, and a mark when it found a
// signal or confirmed a PI.
void SpectrumDXSample() {
  if (!spectrumvisible || !dxView || running || !OnFM()) return;
  int f = Current();
  if (drawnBand != band || f < range.lo || f > range.hi) LiveRange();
  if (f >= range.lo && f <= range.hi) {
    int x = range.column(f);
    level[x] = Height(SStatus);
    if (level[x] > peak[x]) peak[x] = level[x];
    if (RDSstatus && radio.rds.piLocked) marks[x] = 3;
    else if (USN < fmscansens * 30 && WAM < 230 && OStatus < 80 && OStatus > -80 && marks[x] != 3) marks[x] = 2;
    if (autoscale && (level[x] < scaleLo || level[x] > scaleHi)) {                              // A reading outside the scale widens it
      Scale();
      Plot();
    } else {
      Column(x, x);
      Cursor();
    }
  }
}

bool SpectrumLoop() {
  if (!spectrumvisible) return false;
  if (screenmute) {                                                                             // Screen switched off during a sweep
    spectrumvisible = false;
    Restore();
    return false;
  }
  if (Buttons() || rotary) screensavertimer = tottimer = millis();
  if (!Input()) {
    Close();
    return true;
  }
  if (!spectrumvisible) return true;                                                            // Closed from the touch handler
  if (running) {
    TouchWhileSweeping();
    if (running) Tick();
    return true;
  }
  return false;
}

bool SpectrumLoopEnd() {
  if (!spectrumvisible) return false;
  if (batteryWarningActive || screenmute || menu || band == BAND_AIR) {                         // Something else took the screen
    spectrumvisible = false;
    Restore();
    return false;
  }
  if (drawnBand != band || drawnFreq != Current()) {                                            // Tuned from elsewhere, for instance by XDR-GTK or the DX scan
    if (drawnBand != band || Current() < range.lo || Current() > range.hi) {
      if (scandxmode) {
        LiveRange();
        return true;
      }
      zoom = 0;
      Begin(true);
      return true;
    }
    Cursor();
  }
  InfoRow(false);
  return true;
}
