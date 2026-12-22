#include "spectrum.h"
#include <algorithm>
#include "constants.h"
#include "pins.h"
#include "audiocues.h"

// Spectrum view. The band is swept one point per loop pass: tune, wait for the tuner to settle,
// read the level, draw the column. Audio stays muted while a sweep runs. The plot of 292 x 59
// pixels takes the place of the S-meter and the modulation meter; the measurement strip below
// it shows the range, the level and the quality values, and the RDS fields stay where they
// are. Everything that normally draws in that area is held off through SpectrumCovers().
//
// Keys: BW sweeps again, long BW sweeps continuously, the encoder tunes, its push cycles the
// zoom, a long push toggles the peak hold, BAND changes the band (on short wave: the grid of
// metre bands), long BAND switches between the auto scale and the fixed 0 - 80 dBuV scale,
// MODE closes the view.
//
// A DX scan starts with one snapshot sweep and then fills the plot with its own readings: a
// grey mark for a memory channel, yellow where the scan found a signal, green where it
// confirmed a PI.
//
// BW + BAND on FM shows the spectrum of the MPX signal in the same plot: 0 to 73 kHz, with lines
// at 19, 38 and 57 kHz, or at 31.25 and 57 kHz on polar stereo. The scale is the deviation,
// 0 dB is 75 kHz, and the bottom follows the noise floor. The strip shows C/N, the deviation of
// the pilot and of RDS in kHz, and the MPX power after ITU-R BS.412: the power of the whole
// signal over the last 60 s against a sine of 19 kHz deviation (0 dBr).

bool spectrumvisible;

#define PLOT_LEFT      26                                                                       // First column of the plot
#define PLOT_COLUMNS   292
#define PLOT_TOP       102
#define PLOT_ROWS      59
#define LONG_PRESS     1000                                                                     // ms, same as the other long presses
#define LONG_TOUCH     700                                                                      // ms
#define SETTLE_FM      2                                                                        // ms between tuning and reading the level
#define READS_FM       4                                                                        // Readings of 2 ms to average: the modulation moves the level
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

static bool OnFM() { return band < BAND_GAP; }

static int Current() {
  return band == BAND_FM ? frequency : band == BAND_OIRT ? frequency_OIRT : frequency_AM;
}

static void TuneRaw(int f, bool scan = false) {
  if (OnFM()) radio.SetFreq(f); else radio.SetFreqAM(f, scan);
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

static Range range;
static uint8_t level[PLOT_COLUMNS], peak[PLOT_COLUMNS], marks[PLOT_COLUMNS];
static int zoom, point, painted = -1;
static bool running, continuous, hold, waiting, autoscale = true;
static int scaleLo = 1, scaleHi = 201;                                                          // Bin heights at the bottom and the top of the plot
static bool dxView, hidden;                                                                     // The plot shows DX scan results; it was hidden with MODE during the scan
static unsigned long started;
static int oldCursor = -10, drawnFreq = -1, drawnBand = -1;
static bool ptyPage;
static bool mpx, mpxValues;                                                                     // The MPX spectrum is in the plot; the strip shows the quality values
static int mpxRange = 60;                                                                       // dB from the top of the plot (75 kHz deviation) to the bottom
static float pilotKHz, rdsKHz, mpxPower;
static bool mpxFull;                                                                            // Draw every row of the MPX plot once, over what is there
static bool polarView;                                                                          // Polar stereo: the lines and the pilot value at 31.25 kHz
static unsigned long lastInfo;
static String previousInfo;
extern mem presets[];

// The frequency scale of the MPX plot, in the measurement strip
static void MpxScale() {
  TFT_eSprite &row = FullLineSprite;
  uint8_t datum = row.getTextDatum();
  row.fillSprite(BackgroundColor);
  row.setTextDatum(TL_DATUM);
  row.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
  row.drawString("0", PLOT_LEFT - 6, 2);
  row.drawString("73 kHz", 308 - row.textWidth("73 kHz"), 2);
  row.setTextColor(ActiveColor, ActiveColorSmooth, false);
  for (float f : {polarView ? 31.25f : 19.0f, polarView ? 0.0f : 38.0f, 57.0f}) {
    if (!f) continue;
    String s = f == int(f) ? String(int(f)) : String(f, 2);
    row.drawString(s, PLOT_LEFT - 6 + int(f * 4) - row.textWidth(s) / 2, 2);
  }
  if (hold) row.fillTriangle(32, 4, 32, 14, 40, 9, ActiveColor);
  row.setTextDatum(datum);
  row.pushSprite(6, 161);
}

// The measurement strip: range limits, level, and the quality values or the PTY. It is the
// same 308 x 19 sprite the radiotext uses, which repaints it from scratch.
static void InfoRow(bool force) {
  if (mpx && !mpxValues) {
    if (force) MpxScale();
    return;
  }
  if (!force && millis() - lastInfo < 200) return;
  lastInfo = millis();
  int v = unit == 1 ? (SStatus * 100 + 10875) / 100 : unit == 2 ? SStatus - 1088 : SStatus;
  String levelText = running ? "..." : String(v / 10.0, 1) + " " + String(unitString[unit]);
  if (mpx) levelText = isnan(mpxPower) ? String("--") : (mpxPower >= 0 ? "+" : "") + String(mpxPower, 1) + " dBr";
  String cn = tuned && CN ? String(int(CN)) : String("--");
  String us = String(constrain(map(US, 0, 1000, 0, 99), 0, 99)) + "%";
  String mp = String(constrain(map(MP, 0, 1000, 0, 99), 0, 99)) + "%";
  if (mpx) {                                                                                    // Pilot and RDS in kHz deviation instead
    us = String(pilotKHz, 1);
    mp = String(rdsKHz, 1) + " kHz";
  }
  const char *usName = "US", *mpName = "MP";
  String detail = ptyPage ? String("PTY ") + (PTYold.length() ? PTYold : String("--")) : "CN " + cn + "  " + usName + " " + us + "  " + mpName + " " + mp;
  const String pilotName = polarView ? "Sub" : "Pilot";                                       // Polar stereo has a subcarrier, not a pilot
  if (mpx) detail = "CN " + cn + " dB  " + pilotName + " " + us + "  RDS " + mp;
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
  String lowest = mpx ? String("MPX") : Label(range.lo), highest = mpx ? String() : Label(range.hi);
  int left = row.drawString(lowest, 0, 2) + 5;
  int right = 308 - row.textWidth(highest) - 4;
  row.drawString(highest, right + 4, 2);
  row.setTextColor(ActiveColor, ActiveColorSmooth, false);
  int start = left + row.drawString(levelText, left, 2) + 5;
  if (hold) row.fillTriangle(left - 5, 2, left - 5, 7, left - 1, 4, ActiveColor);
  if (continuous) row.fillCircle(right + 1, 9, 2, SignificantColor);
  if (OnFM() && !ptyPage && !running && row.textWidth(detail) > right - start) detail = mpx ? "CN " + cn + " dB " + pilotName + " " + us + " RDS " + mp : "CN" + cn + " " + usName + us + " " + mpName + mp;
  if (OnFM() && !ptyPage && !running && row.textWidth(detail) > right - start) detail = mpx ? "CN" + cn + "dB " + pilotName + us + " RDS" + mp : "CN " + cn + "  MP " + mp;
  if (OnFM() && ptyPage) row.setTextColor(dim ? RDSDropoutColor : RDSColor, dim ? RDSDropoutColorSmooth : RDSColorSmooth, false);
  if (start < right) {
    row.setViewport(start, 0, right - start, 19, false);
    int x = start + max(0, (right - start - row.textWidth(detail)) / 2);
    if (OnFM() && !ptyPage && !running) {                                                      // Values in the primary colour, labels and units in the active colour
      for (unsigned int i = 0; i < detail.length();) {
        auto digit = [&](unsigned int k) { return isDigit(detail[k]) || (detail[k] == '.' && k + 1 < detail.length() && isDigit(detail[k + 1])); };
        bool number = digit(i);
        unsigned int j = i + 1;
        while (j < detail.length() && digit(j) == number) ++j;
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
  if (!autoscale || mpx) return 1 + ((h - 1) * (rows - 1) + 100) / 200;
  return constrain(1 + ((h - scaleLo) * (rows - 1) + (scaleHi - scaleLo) / 2) / (scaleHi - scaleLo), 1, rows);
}

static void ScaleLabel(int i);

// Grid and scale around the plot. The labels of the auto scale are in the active colour.
static void Axes() {
  tft.fillRect(1, 101, 318, 79, BackgroundColor);
  for (int i = 0; i < 5; i++) {
    int y = PLOT_TOP + (i * 58 + 2) / 4;
    for (int x = PLOT_LEFT; x <= 317; x += 3) tft.drawPixel(x, y, GreyoutColor);
    if (i % 2 == 0) ScaleLabel(i);
  }
  InfoRow(true);
}

// The dB value at the left of grid line i
static void ScaleLabel(int i) {
  int value;
  if (mpx) {
    value = -mpxRange * i / 4;
  } else if (autoscale) {
    int h = scaleHi - (scaleHi - scaleLo) * i / 4;                                              // Height to dB: 0.4 dB a step
    value = ((h - 1) * 4 + 5) / 10 + (unit == 2 ? -110 : 0);
  } else {
    value = (unit == 2 ? -30 : 80) - 20 * i;
  }
  tftPrint(ARIGHT, String(value), 24, 101 + 11 * i, autoscale && !mpx ? ActiveColor : SecondaryColor, autoscale && !mpx ? ActiveColorSmooth : SecondaryColorSmooth, 16);
}

// MPX: the height in eighths of a row, so the top row can be partly filled
static int Eighths(uint8_t h) {
  return h ? 8 + (h - 1) * (PLOT_ROWS - 1) * 8 / 200 : 0;
}

// MPX: the row with the top of a column in it, -1 when it is empty
static int TopRow(int e) {
  return e ? (e - 1) / 8 : -1;
}

// MPX: the outline of a column, its top row and the step to the column on its left, so the line is closed
static void Outline(int top, int left, int &low, int &high) {
  low = max(0, min(top, left + 1));
  high = max(top, left - 1);
}

// One pixel column: the gradient up to the level, the grid dots, the peak hold line, the DX
// scan mark and the cursor of the tuned frequency (three columns wide, blended towards white).
// Only the rows from bottom up to top, counted from the bottom of the plot.
static void Pixels(int x, int cursor, uint16_t *pixels, int stride, int bottom = 0, int top = PLOT_ROWS) {
  const int rows = PLOT_ROWS;
  static uint16_t ink[PLOT_ROWS];                                                               // The gradient, calculated once
  if (!ink[0]) for (int y = 0; y < rows; y++) ink[y] = SpectrumInk((y * 38 + (rows - 1) / 2) / (rows - 1));
  const int h = Row(level[x]), distance = abs(x - cursor);
  const int peakY = Row(peak[x]), markY = min(rows - 3, h);
  const bool third = x % 3 == 0, tens = !mpx && x % 32 == 0, pilot = mpx && x && (polarView ? x == 125 || x == 228 : x % 76 == 0);   // Grid dots, and the lines at 19, 38 and 57 kHz or 31.25 and 57 kHz
  const int eighths = mpx ? Eighths(level[x]) : 0;
  int outlineLow = 0, outlineHigh = -1;
  if (mpx) Outline(TopRow(eighths), x ? TopRow(Eighths(level[x - 1])) : -1, outlineLow, outlineHigh);
  for (int y = bottom; y < top; y++) {
    const int d = rows - 1 - y;
    const bool dot = (third && (d == 0 || d == 15 || d == 29 || d == 44 || d == 58)) || (tens && d % 3 == 0);
    uint16_t color;
    if (mpx) {                                                                                  // One colour, the top row blended in
      const int part = constrain(eighths - y * 8, 0, 8);
      color = blend565(pilot && d % 3 ? SignificantColor : dot ? GreyoutColor : BackgroundColor, SecondaryColor, part, 8);
      if (y >= outlineLow && y <= outlineHigh) color = ActiveColor;                             // The outline along the top
    } else if (y < h) {
      color = ink[y];
      if (dot) color = blend565(color, GreyoutColor, 1, 6);
    } else {
      color = dot ? GreyoutColor : BackgroundColor;
    }
    if (hold && peakY > h && y == peakY - 1) color = ActiveColor;
    if (dxView && marks[x] && y >= markY && y < markY + 3) color = marks[x] == 3 ? Green : marks[x] == 2 ? Yellow : PureGrey;
    if (distance <= 1) color = blend565(color, 0xffff, distance ? 1 : 2, 5);
    pixels[d * stride] = color;
  }
}

static void Column(int x, int cursor = -10) {
  uint16_t pixels[PLOT_ROWS];
  Pixels(x, cursor, pixels, 1);
  tft.pushImage(PLOT_LEFT + x, PLOT_TOP, 1, PLOT_ROWS, pixels);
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
  if (mpx) for (int x = 0; x < PLOT_COLUMNS; x++) Column(x);
  else Cursor(true);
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

// Filter of the sweep. On FM the tuner chooses for steps of 50 kHz and more: that shows the real level of a
// station and loses the fewest. Zoomed in further 36 kHz gives the sharper picture. AM uses 3 kHz. Only the
// tuner is set; the chosen bandwidth stays as it is and comes back when the sweep ends.
static void SweepBandwidth() {
  if (!OnFM()) radio.setAMBandw(3);
  else if (range.step >= 5) radio.setFMABandw();
  else radio.setFMBandw(36);
}

static void TunedBandwidth() {
  if (OnFM()) {
    if (BWset == 0 || BWset > FM_FILTERS) radio.setFMABandw(); else radio.setFMBandw(FMWidths[BWset]);
  } else if (SSBActive()) {
    radio.setSSBBandw(BWset);
  } else {
    radio.setAMFilter(BWset);
  }
}

// Start a sweep. With reset the range follows the zoom and the peak hold starts over.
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
    TuneRaw(f, true);
    started = millis();
    waiting = true;
    return;
  }
  if (millis() - started < (OnFM() ? SETTLE_FM : SETTLE_AM)) return;
  waiting = false;
  int16_t db = 0, offset;
  uint16_t a, b, bw, m;
  int8_t cn;
  int sum = 0, reads = 0;
  for (int i = 0; i < (OnFM() ? READS_FM : 1); i++) {
    if (OnFM() ? radio.getStatus(db, a, b, offset, bw, m, cn) : radio.getStatusAM(db, a, b, offset, bw, m, cn)) {
      sum += db;
      reads++;
    }
  }
  int x = range.column(f);
  int h = reads ? Height(sum / reads) : 0;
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

// The MPX spectrum. The tuner copies 512 samples of the signal to its memory, which are read over I2C.
#define MPX_BINS       236                                                                      // 73 kHz in bins of 317 to 330 Hz, and a little more
#define MPX_BLOCK      4                                                                        // Columns sent to the display at once
#define MPX_TIME       50                                                                       // ms for spectra in one pass of the main loop

struct MpxWork {
  float second[60];                                                                             // Power of the signal, a sum for each second of the last minute
  uint16_t spectra[60];
  unsigned long since;
  int slot;
  int8_t samples[MPX_SAMPLES];
  float re[MPX_SAMPLES / 2], im[MPX_SAMPLES / 2], power[MPX_BINS];
  bool first;
};
static MpxWork *work;

static void Fft(float *re, float *im, int n) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      float x = re[i]; re[i] = re[j]; re[j] = x;
      x = im[i]; im[i] = im[j]; im[j] = x;
    }
  }
  for (int half = 1; half < n; half <<= 1) {
    const float stepRe = cosf(PI / half), stepIm = -sinf(PI / half);
    float wRe = 1, wIm = 0;
    for (int k = 0; k < half; k++) {
      for (int a = k; a < n; a += 2 * half) {
        const int b = a + half;
        const float x = re[b] * wRe - im[b] * wIm, y = re[b] * wIm + im[b] * wRe;
        re[b] = re[a] - x;
        im[b] = im[a] - y;
        re[a] += x;
        im[a] += y;
      }
      const float next = wRe * stepRe - wIm * stepIm;
      wIm = wRe * stepIm + wIm * stepRe;
      wRe = next;
    }
  }
}

// What the spectrum reads of a tone of a known deviation, divided by that deviation, per frequency (kHz): measured with a generator on
// V205 with tones of 10 kHz deviation. The tuner and the window lose a little more of the signal higher up; every reading is divided by it
static float MpxResponse(float hz) {
  static const float khz[] = {1, 2, 5, 8, 12, 15, 19, 25, 30, 38, 45, 50, 57, 62, 68, 73};
  static const float ratio[] = {1.0034f, 1.0043f, 1.0045f, 1.0030f, 1.0012f, 0.9986f, 0.9955f, 0.9955f, 0.9949f, 0.9684f, 0.9602f, 0.9650f, 0.9646f, 0.9386f, 0.9279f, 0.9268f};
  const byte points = sizeof(khz) / sizeof(khz[0]);
  const float k = hz / 1000;
  if (k <= khz[0]) return ratio[0];
  for (byte i = 1; i < points; i++) {
    if (k <= khz[i]) return ratio[i - 1] + (ratio[i] - ratio[i - 1]) * (k - khz[i - 1]) / (khz[i] - khz[i - 1]);
  }
  return ratio[points - 1];
}

static void MpxDraw(unsigned long rate) {
  if (Tuner_Polar_Locked() != polarView) {                                                      // The lines move: the whole plot and the scale again
    polarView = !polarView;
    mpxFull = true;
    InfoRow(true);
  }
  bool redraw = mpxFull;
  mpxFull = false;
  static uint8_t votes;                                                                          // Spectra in a row that want another scale
  const int n = Tuner_MPX_Samples(), bins = MPX_BINS * n / MPX_SAMPLES;
  const float full = 14540.0f / 256 * n / 4 * 168750.0f / rate;                                 // 75 kHz deviation in a bin, measured with a generator at the rate of 168750 (see Tuner_Deviation())
  const int h = n / 2;
  float mean = 0;
  for (int i = 0; i < n; i++) mean += work->samples[i];
  mean /= n;
  for (int i = 0; i < h; i++) {                                                                 // Even samples as real part, odd as imaginary: half the work
    work->re[i] = (work->samples[2 * i] - mean) * (0.5f - 0.5f * cosf(2 * PI * 2 * i / n));
    work->im[i] = (work->samples[2 * i + 1] - mean) * (0.5f - 0.5f * cosf(2 * PI * (2 * i + 1) / n));
  }
  Fft(work->re, work->im, h);
  float total = 0;
  for (int k = 0; k < bins; k++) {
    const int m = (h - k) % h;
    const float evenRe = (work->re[k] + work->re[m]) / 2, evenIm = (work->im[k] - work->im[m]) / 2;
    const float oddRe = (work->im[k] + work->im[m]) / 2, oddIm = (work->re[m] - work->re[k]) / 2;
    const float c = cosf(2 * PI * k / n), s = -sinf(2 * PI * k / n);
    const float re = evenRe + c * oddRe - s * oddIm, im = evenIm + c * oddIm + s * oddRe;
    const float loss = cosf(PI / 2 * k / n);                                                    // Of the average of two samples
    const float response = MpxResponse(k * float(rate) / n);
    const float p = (re * re + im * im) / (full * full * loss * loss * response * response);
    if (k) total += p;
    work->power[k] = work->first ? p : work->power[k] + (p - work->power[k]) * 0.3f;
  }
  work->first = false;
  // MPX power: a sine of 75 kHz gives 1.5 in total, the reference is a sine of 19 kHz
  {
    const unsigned long seconds = (millis() - work->since) / 1000;
    const int slot = seconds % 60;
    if (slot != work->slot) {                                                                   // A new second: what was there is a minute old
      work->second[slot] = 0;
      work->spectra[slot] = 0;
      work->slot = slot;
    }
    work->second[slot] += total;
    work->spectra[slot]++;
    float sum = 0;
    unsigned long count = 0;
    for (int i = 0; i < 60; i++) {
      sum += work->second[i];
      count += work->spectra[i];
    }
    mpxPower = 10 * log10f(75.0f * 75 * sum / count / (1.5f * 19 * 19) + 1e-9f);
  }
  // The bottom of the plot follows the noise floor: the level that 10 % of the spectrum stays under, with 3 dB room
  {
    float *sorted = work->re;                                                                     // Free after the spectrum is made, and large enough
    const int last = min(bins, int(73000 * n / rate));
    for (int k = 1; k < last; k++) sorted[k - 1] = work->power[k];
    std::nth_element(sorted, sorted + last / 10, sorted + last - 1);
    const float floor = 10 * log10f(sorted[last / 10] + 1e-9f) - 3;
    int range = constrain(int(-floor + 3) / 4 * 4, 20, 80);
    if (range != mpxRange && (range > mpxRange || -floor < mpxRange - 7)) {                    // Down only with 3 dB to spare
      if (++votes >= 8) {                                                                       // And for half a second: not for the mute of a tuning step
        votes = 0;
        mpxRange = range;
        for (int k = 0; k < PLOT_COLUMNS; k++) peak[k] = 0;
        for (int i = 0; i < 5; i += 2) {
          tft.fillRect(1, 101 + 11 * i, PLOT_LEFT - 2, 16, BackgroundColor);
          ScaleLabel(i);
        }
        redraw = true;
      }
    } else {
      votes = 0;
    }
  }
  // A sine of 75 kHz gives 1.5 in total over the bins of its window
  const float bin = float(rate) / n;
  auto deviation = [&](float from, float to) {
    float sum = 0;
    for (int k = ceilf(from / bin); k <= int(to / bin) && k < bins; k++) sum += work->power[k];
    return 75 * sqrtf(sum / 1.5f);
  };
  const float pilot = polarView ? 31250 : 19000;
  pilotKHz = deviation(pilot - 2.5f * bin, pilot + 2.5f * bin);
  rdsKHz = deviation(54600, 59400);
  uint16_t pixels[PLOT_ROWS * MPX_BLOCK];
  int leftBefore = -1, leftNow = -1;                                                            // The top row of the column on the left, before and now
  for (int x = 0; x < PLOT_COLUMNS; x += MPX_BLOCK) {
    int bottom = PLOT_ROWS, top = 0;                                                            // Only the rows that change go to the display
    auto changes = [&](int before, int now) {
      if (before == now) return;
      bottom = min(bottom, min(before, now) - 1);
      top = max(top, max(before, now));
    };
    for (int k = x; k < x + MPX_BLOCK; k++) {
      const float from = (k - 0.5f) * 250 / bin, to = (k + 0.5f) * 250 / bin;                   // 250 Hz a column: the highest bin in it
      float p = -1;
      for (int b = max(0, int(ceilf(from))); b <= to && b < bins; b++) p = max(p, work->power[b]);
      if (p < 0) {                                                                              // No bin in this column: between the two around it
        const int b = min(int(to), bins - 2);
        p = work->power[b] + (work->power[b + 1] - work->power[b]) * (k * 250 / bin - b);
      }
      const int oldLevel = Eighths(level[k]), oldPeak = Row(peak[k]);
      level[k] = constrain(int(201 + 10 * log10f(p + 1e-9f) * 200 / mpxRange), 1, 201);
      if (level[k] > peak[k]) peak[k] = level[k];
      const int now = Eighths(level[k]);
      if (now != oldLevel) {                                                                    // The rows with a part of the top in them
        bottom = min(bottom, min(oldLevel, now) / 8);
        top = max(top, (max(oldLevel, now) + 7) / 8);
      }
      int lowBefore, highBefore, lowNow, highNow;                                               // The outline, also when only the left column moved
      Outline(TopRow(oldLevel), leftBefore, lowBefore, highBefore);
      Outline(TopRow(now), leftNow, lowNow, highNow);
      if (lowBefore != lowNow || highBefore != highNow) {
        if (highBefore >= lowBefore) { bottom = min(bottom, lowBefore); top = max(top, highBefore + 1); }
        if (highNow >= lowNow) { bottom = min(bottom, lowNow); top = max(top, highNow + 1); }
      }
      leftBefore = TopRow(oldLevel);
      leftNow = TopRow(now);
      if (hold) changes(oldPeak, Row(peak[k]));
    }
    bottom = max(bottom, 0);
    if (redraw) {                                                                               // All rows, over the old picture: no black first
      bottom = 0;
      top = PLOT_ROWS;
    }
    if (bottom >= top) continue;
    for (int i = 0; i < MPX_BLOCK; i++) Pixels(x + i, -10, pixels + i, MPX_BLOCK, bottom, top);
    tft.pushImage(PLOT_LEFT + x, PLOT_TOP + PLOT_ROWS - top, MPX_BLOCK, top - bottom, pixels + (PLOT_ROWS - top) * MPX_BLOCK);
  }
}

// Another station: the average and the peaks start again
static void MpxRestart() {
  work->first = true;
  memset(work->second, 0, sizeof work->second);
  memset(work->spectra, 0, sizeof work->spectra);
  work->since = millis();
  work->slot = 0;
  mpxPower = NAN;
  memset(peak, 0, sizeof peak);
  if (hold) mpxFull = true;                                                                     // The old line goes
  drawnFreq = Current();
  drawnBand = band;
}

static int Buttons();

// As many spectra as fit in the time, at least one. The rest of the loop takes about 20 ms
static void MpxStep() {
  unsigned long rate, start = millis(), took = 0;
  if (drawnFreq != Current()) MpxRestart();
  do {
    const unsigned long now = millis();
    if (radio.readMPX(work->samples, rate)) MpxDraw(rate);
    took = millis() - now;
  } while (millis() - start + took <= MPX_TIME && !rotary && !Buttons());
}

// Every way to leave the plot ends here
static void Hide() {
  spectrumvisible = false;
  if (!mpx) return;
  mpx = false;
  radio.setMPX(false);
  free(work);
  work = nullptr;
}

static void Close() {
  Hide();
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

static bool ChooseSW();

// Returns false when the view closes.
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

  if (mpx) {
    if (k == KEY_WIDTH || k == KEY_CLICK) {
      mpxValues = !mpxValues;
      previousInfo = "";
      InfoRow(true);
    } else if (k == KEY_HOLDCLICK) {
      hold = !hold;
      memcpy(peak, level, sizeof peak);
      mpxFull = true;
      previousInfo = "";
      InfoRow(true);                                                                              // The mark of the hold is in the strip
    } else if (k == KEY_NEXT || k == KEY_PREV) {
      const int step = DialStep(), origin = band == BAND_OIRT ? int(LowEdgeOIRTSet) : step == 20 ? 10 : 0;
      Tune(Limits(0).snap(Current() + (k == KEY_NEXT ? step : -step), step, origin));
      ShowFreq(0);
      InfoRow(true);
    }
    return true;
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
      if (mpx) mpxValues = !mpxValues; else ptyPage = !ptyPage;
      InfoRow(true);
    }
    return;
  }
  if (y >= 101) {                                                                               // The plot: tune there
    if (mpx) return;
    touchPlot = true;
    touchAt = millis();
    touchX = x;
    return;
  }
  if (y >= 32) {
    if (x > 60 && x < 240 && y > 40) {                                                          // The frequency: next band, or hold to sweep again
      if (mpx) return;
      touchFreq = true;
      touchAt = millis();
      return;
    }
    if (x < 43 && y > 33) {
      doTuneMode();
    } else if (x >= 248 && y >= 36 && y < 55) {                                                 // Bandwidth badge: the selector takes over the screen
      Hide();
      Restore();
      Home();
      WaitForRelease();
      BWSelectorOpen();
    } else if (x >= 248 && y >= 55 && y < 80) {
      toggleiMSEQ();
    }
  }
}

static void Tile(int x, int y, int w, int h, const String &s, bool on, bool other) {
  int bg = on ? ActiveColor : FrameColor;
  tft.fillRoundRect(x + 1, y + 1, w - 2, h - 2, 4, bg);
  tft.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 4, ActiveColor);
  tftPrint(ACENTER, s, x + w / 2, y + (h - 16) / 2, on ? BackgroundColor : other ? SecondaryColor : ActiveColor, bg, 16);
}

// Short wave metre band grid: a tile per band (the amateur bands in another colour), the encoder
// or BAND moves, its push or a tap picks the band and tunes to the last frequency used there, or
// to its lower edge. MODE leaves the grid. Returns true when a band was chosen.
static bool ChooseSW() {
  int index = SWIndex(Current()), old = -1;
  if (index < 0) index = 7;                                                                     // 49 m
  bool finger = TouchDown();
  tft.fillScreen(BackgroundColor);
  tftPrint(ALEFT, "SW", 8, 10, ActiveColor, ActiveColorSmooth, 16);
  for (;;) {
    if (old != index) {
      for (int i = 0; i < SW_BANDS; i++) if (old < 0 || i == old || i == index) Tile((i % 5) * 64, 36 + (i / 5) * 30, 64, 30, String(swbands[i].meters) + " m", i == index, swbands[i].amateur);
      old = index;
      tft.fillRect(40, 4, 280, 28, BackgroundColor);
      tftPrint(ARIGHT, String(swbands[index].lo) + " - " + String(swbands[index].hi) + " kHz", 312, 10, PrimaryColor, PrimaryColorSmooth, 16);
    }
    SpectrumKey k = Poll();
    if (k == KEY_BACK) return false;
    if (k == KEY_NEXT || k == KEY_BAND || k == KEY_HOLDBAND) index = (index + 1) % SW_BANDS;
    if (k == KEY_PREV) index = (index + SW_BANDS - 1) % SW_BANDS;
    if (k == KEY_CLICK) break;
    uint16_t x, y;
    if (TouchRead(x, y)) {
      if (finger) continue;
      finger = true;
      if (y < 36) return false;
      if (y >= 186) continue;
      if ((y - 36) / 30 * 5 + x / 64 >= SW_BANDS) continue;
      index = (y - 36) / 30 * 5 + x / 64;
      break;
    }
    finger = false;
  }
  const ShortBand &s = swbands[index];
  int f = s.last;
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

bool SpectrumMPXOpen() {
  if (!OnFM() || spectrumvisible || screenmute || freq_in || advancedRDS || afscreen || rdsstatscreen || menu || keylock || scandxmode || memorystore || XDRScan) return false;
  work = (MpxWork*)malloc(sizeof(MpxWork));
  if (!work) return false;
  if (!radio.setMPX(true)) {                                                                    // Not with this tuner
    free(work);
    work = nullptr;
    return false;
  }
  cueOpen();
  Show();
  mpx = true;
  mpxValues = true;
  dxView = false;
  memset(level, 0, sizeof level);
  MpxRestart();
  oldCursor = -10;
  Plot();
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
    Hide();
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
    Hide();
    Restore();
    return false;
  }
  if (mpx) {
    if (!OnFM() || scandxmode) {
      Close();
      return true;
    }
    MpxStep();
    InfoRow(false);
    return true;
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
