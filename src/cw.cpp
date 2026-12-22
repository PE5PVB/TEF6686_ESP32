#include "cw.h"
#include "gui.h"
#include "comms.h"
#include "eibi.h"
#include "constants.h"
#include "TEF668X.h"
#include "Tuner_Interface.h"

extern TEF6686 radio;
extern bool RTTYActive();
extern bool PSKActive();
extern bool TextShown();
extern bool SpectrumCovers();
extern bool rttyReverse;
extern byte rttyMode;
extern bool seek;
extern bool LowLevelInit;
extern bool rdsflagreset;
extern byte rdsqualityold;
extern String PSold, PIold;
extern uint16_t tftTextWidth(const String & text, uint8_t fontsize);

#define CW_SAMPLES 256            // Kept by the task that reads the tuner every 2 ms: half a second, for a slow main loop
#define CW_MARKS 12               // Lengths kept to tell dots from dashes
#define CW_LINES 3                // The field takes the place of PS, PI and radiotext: 318 x 57 pixels below the line at 180
#define CW_LENGTH 63              // Characters a line can hold at most
#define CW_WIDTH 308              // Pixels of text on a line
#define CW_ROW 19

static const char morse[] PROGMEM = "**ETIANMSURWDKGOHVF*L*PJBXCYZQ**54*3***2**+****16=/*****7***8*90";

static char text[CW_LINES][CW_LENGTH + 1];
static byte row = 0;
static uint16_t width = 0;                                         // Pixels of the line that is written
static bool redraw = false, shown = false;
static String details;                                            // What the place of the PTY shows

static void drawRow(byte line, bool clear) {
  if (clear) tft.fillRect(1, 181 + line * CW_ROW, 318, CW_ROW, BackgroundColor);
  if (text[line][0]) tftPrint(ALEFT, String(text[line]), 6, 182 + line * CW_ROW, RDSColor, RDSColorSmooth, 16);
}

// One field instead of the boxes: their lines and names go
static void drawField() {
  tft.fillRect(1, 161, 194, 19, BackgroundColor);                   // The name of the PTY goes too
  details = "";
  for (byte i = 0; i < CW_LINES; i++) drawRow(i, true);
  redraw = false;
  shown = true;
}

// The boxes of PS, PI and radiotext back, as SelectBand() draws them
static void restoreBoxes() {
  tft.fillRect(1, 181, 318, CW_LINES * CW_ROW, BackgroundColor);
  tft.drawLine(0, 217, 320, 217, FrameColor);
  tft.drawLine(210, 180, 210, 217, FrameColor);
  if (radio.rds.region == 0) {
    tftPrint(ALEFT, "PI:", 212, 193, GreyoutColor, BackgroundColor, 16);
  } else {
    tftPrint(ALEFT, "PI:", 212, 184, GreyoutColor, BackgroundColor, 16);
    tftPrint(ALEFT, "ID:", 212, 201, GreyoutColor, BackgroundColor, 16);
  }
  tftPrint(ALEFT, "PS:", 3, 193, GreyoutColor, BackgroundColor, 16);
  tftPrint(ALEFT, "RT:", 3, 221, GreyoutColor, BackgroundColor, 16);
  tft.fillRect(1, 161, 194, 19, BackgroundColor);
  tftPrint(ALEFT, "PTY:", 3, 163, GreyoutColor, BackgroundColor, 16);
  tft.fillCircle(314, 223, 2, GreyoutColor);
  tft.fillCircle(314, 234, 2, GreyoutColor);
  for (byte i = 0; i < 4; i++) tft.drawRoundRect(187 + i * 6, 204 - i * 6, 4, 8 + i * 6, 2, GreyoutColor);    // Empty, as without RDS
  rdsqualityold = 4;
  LowLevelInit = false;                                             // FM writes the names again when there is a signal
  PSold = " ";
  PIold = " ";
  rdsreset = true;                                                  // The error bars and the radiotext row
  rdsflagreset = false;
  EibiInvalidate();
  shown = false;
}

// A word that does not fit goes to the next line, and at the bottom all lines move up
static void add(char c) {
  size_t len = strlen(text[row]);
  if (c == ' ' && (len == 0 || text[row][len - 1] == ' ')) return;
  text[row][len] = c;
  text[row][len + 1] = 0;
  uint16_t wide = tftTextWidth(String(text[row]), 16);
  if (len + 1 < CW_LENGTH && wide <= CW_WIDTH) {                    // Only the new character is drawn
    if (c != ' ') tftPrint(ALEFT, String(c), 6 + width, 182 + row * CW_ROW, RDSColor, RDSColorSmooth, 16);
    width = wide;
    return;
  }
  char rest[CW_LENGTH + 1] = "";
  text[row][len] = 0;
  char *space = strrchr(text[row], ' ');
  if (c != ' ' && space && space[1]) {
    strcpy(rest, space + 1);
    space[1] = 0;
  }
  if (c != ' ') {
    size_t n = strlen(rest);
    rest[n] = c;
    rest[n + 1] = 0;
  }
  if (row == CW_LINES - 1) {
    memmove(text[0], text[1], sizeof(text[0]) * (CW_LINES - 1));
    strcpy(text[row], rest);
    drawField();
  } else {
    drawRow(row, true);
    strcpy(text[++row], rest);
    drawRow(row, true);
  }
  width = tftTextWidth(String(text[row]), 16);
}

static void showDetails(const String &line) {
  if (line == details) return;
  tft.fillRect(1, 161, 194, 19, BackgroundColor);
  tftPrint(ALEFT, line, 3, 163, PrimaryColor, PrimaryColorSmooth, 16);
  details = line;
}

void CWInvalidate() {                                              // Drawn again while a decoder runs. The field stays marked as
  redraw = true;                                                   // shown: on the way to FM the text has to go (restoreBoxes)
}

// The filter in the patch keeps the sound around a tone in two cells. A task reads them every 2 ms: the main loop
// comes along every 10 ms, and now and then after 30.
struct ToneSample {
  uint32_t t;                                                       // micros()
  int16_t i, q;
};
static ToneSample *samples = nullptr;                             // 2 kB, taken when a decoder starts
static volatile uint32_t sampleHead = 0;
static volatile bool sampling = false;
static TaskHandle_t sampler = nullptr;
static portMUX_TYPE samplerLock = portMUX_INITIALIZER_UNLOCKED;

static void Sampler(void *) {
  uint8_t idle = 0;
  for (;;) {
    if (!sampling) {
      vTaskDelay(pdMS_TO_TICKS(20));
      if (++idle < 100) continue;                                   // 2 s without a decoder: the task goes, with its stack of 2 kB
      bool leave = false;
      portENTER_CRITICAL(&samplerLock);
      if (!sampling) {
        sampler = nullptr;
        leave = true;
      }
      portEXIT_CRITICAL(&samplerLock);
      if (leave) vTaskDelete(nullptr);
      continue;
    }
    idle = 0;
    uint16_t i, q;
    uint32_t t = micros();
    if (Tuner_Read_Memory_Now(radio.toneCell(), i) && Tuner_Read_Memory_Now(radio.toneCell() + 1, q)) {
      ToneSample &s = samples[sampleHead % CW_SAMPLES];
      s.t = t;
      s.i = i;
      s.q = q;
      sampleHead = sampleHead + 1;
    }
    vTaskDelay(pdMS_TO_TICKS(rttyMode != 0 && RTTYActive() ? 1 : 2));                            // 450 Hz shift and 75 Bd need reads closer together
  }
}

// Hz of a sample against the one before, from the turn of the phase
static float turnHz(const ToneSample &s, const ToneSample &before, bool mirrored) {
  float re = (float)s.i * before.i + (float)s.q * before.q;
  float im = (float)s.q * before.i - (float)s.i * before.q;
  float hz = atan2f(im, re) / (2 * PI) * 1e6f / (s.t - before.t);
  return mirrored ? -hz : hz;
}

// The strength of noise varies a lot, about half its average, a tone with noise much less. The floor of the noise
// only goes up on such varying strength, else a signal that fell below the threshold once would become the floor and
// never be seen again.
static bool noiseLike(float read, float &mean, float &square) {
  mean += (read - mean) * 0.05f;
  square += (read * read - square) * 0.05f;
  return mean > 0 && sqrtf(max(square - mean * mean, 0.0f)) > mean * 0.4f;
}

// CW. Key down is a strength above half the peak of the last seconds, and well above the noise between the signs.
// A mark longer than twice a dot is a dash; the length of a dot follows from the shortest and longest marks.
static struct {
  bool down, pending, spaced;
  uint32_t changed, edge;                                           // micros() of the samples, only used in differences
  unsigned long markAt;                                             // millis()
  float level, peak, noise, offset;
  uint16_t marks[CW_MARKS], limit;                                  // limit: 2 dots in ms
  byte markCount, code;
} cw;

static void cwReset() {
  memset(&cw, 0, sizeof(cw));
  cw.spaced = true;
  cw.code = 1;
  cw.limit = 120;                                                   // 20 words a minute to begin with
}

static void cwSample(const ToneSample &s, const ToneSample &before, bool mirrored) {
  float read = sqrtf((float)s.i * s.i + (float)s.q * s.q);
  cw.level += (read - cw.level) * 0.35f;                            // The filter passes peaks of noise of a few ms
  cw.peak = cw.level > cw.peak ? cw.level : cw.peak * 0.99925f;     // Down to half in about 2 seconds
  float threshold = max(cw.peak * 0.5f, cw.noise * 5.0f + 100.0f);
  bool key = cw.level > (cw.down ? threshold * 0.7f : threshold);
  if (!key && !cw.down) cw.noise += (cw.level - cw.noise) * 0.01f;
  if (key && cw.down && s.t - before.t < 10000) cw.offset += (turnHz(s, before, mirrored) - cw.offset) * 0.03f;

  if (key == cw.down) {
    cw.edge = s.t;
  } else if (s.t - cw.edge >= (uint32_t)constrain(cw.limit / 8, 6, 20) * 1000) {   // Shorter than a quarter of a dot is not a sign
    uint32_t length = (cw.edge - cw.changed) / 1000;
    cw.down = key;
    cw.changed = cw.edge;
    if (!cw.down && length <= 1500) {                               // The end of a mark; longer is a carrier, not a sign
      cw.markAt = millis();
      if (cw.markCount == CW_MARKS) memmove(cw.marks, cw.marks + 1, sizeof(cw.marks[0]) * --cw.markCount);
      cw.marks[cw.markCount++] = length;
      uint16_t shortest = 65535, longest = 0;
      for (byte i = 0; i < cw.markCount; i++) shortest = min(shortest, cw.marks[i]);
      for (byte i = 0; i < cw.markCount; i++) if (cw.marks[i] <= shortest * 5) longest = max(longest, cw.marks[i]);
      if (longest >= shortest * 2) cw.limit = constrain((shortest + longest) / 2, 40, 500);
      if (cw.code < 64) cw.code = cw.code * 2 + (length > cw.limit);
      cw.pending = true;
      cw.spaced = false;
    }
  }

  if (!cw.down && !key) {
    uint32_t gap = (s.t - cw.changed) / 1000;
    if (cw.pending && gap > cw.limit) {                             // Between two characters there are 3 dots
      char c = cw.code < 64 ? pgm_read_byte(&morse[cw.code]) : '*';
      if (c != '*') add(c);
      cw.code = 1;
      cw.pending = false;
    }
    if (!cw.spaced && !cw.pending && gap > cw.limit * 5 / 2) {      // Between two words there are 7
      add(' ');
      cw.spaced = true;
    }
  }
}

static String cwDetails(unsigned long ms) {
  if (cw.markCount < 4 || ms - cw.markAt > 10000) return "";
  int hz = lroundf(cw.offset / 5) * 5;
  return String((2400 + cw.limit / 2) / cw.limit) + " WPM  " + (hz > 0 ? "+" : "") + String(hz) + " Hz  " +
         String((int)lroundf(20 * log10f(cw.peak / max(cw.noise, 1.0f)))) + " dB";
}

// RTTY: 45.45 baud with 170 Hz shift (amateurs), 50 baud with 450 Hz (weather services) or 75 baud with 170 Hz,
// ITA2 with 1.5 stop bits. The filter of the patch is set to the middle of mark and space, so the turn of the phase
// tells which of the two is sent: mark is the higher frequency, the shown one.
static const uint32_t rttyBitUs[] = {22000, 20000, 13333};
static const char *const rttyBaud[] = {"45", "50", "75"};
#define RTTY_BIT_US rttyBitUs[rttyMode]

static const char baudotLetters[32] PROGMEM = {0, 'E', '\n', 'A', ' ', 'S', 'I', 'U', '\r', 'D', 'R', 'J', 'N', 'F', 'C', 'K',
                                               'T', 'Z', 'L', 'W', 'H', 'Y', 'P', 'Q', 'O', 'B', 'G', 0, 'M', 'X', 'V', 0};
static const char baudotFigures[32] PROGMEM = {0, '3', '\n', '-', ' ', '\'', '8', '7', '\r', 0, '4', 0, ',', '!', ':', '(',
                                               '5', '+', ')', '2', '#', '6', '0', '1', '9', '?', '&', 0, '.', '/', '=', 0};

static struct {
  float level, peak, noise, hz, markHz, spaceHz, mean, square;
  bool mark, figures, receiving;
  int8_t bit;                                                       // -1 start bit, 0 - 4 data, 5 stop
  int sum;
  byte code;
  uint32_t start, charAt;
} rtty;

static void rttyReset() {
  memset(&rtty, 0, sizeof(rtty));
  rtty.mark = true;
  rtty.markHz = radio.rttyShift / 2;
  rtty.spaceHz = -radio.rttyShift / 2;
}

static void rttyChar(byte code) {
  if (code == 31) { rtty.figures = false; return; }
  if (code == 27) { rtty.figures = true; return; }
  char c = pgm_read_byte(rtty.figures ? &baudotFigures[code] : &baudotLetters[code]);
  if (code == 4) rtty.figures = false;                              // Back to letters after a space
  if (c == '\n' || c == '\r') c = ' ';
  if (c) add(c);
  rtty.charAt = millis();
}

static void rttySample(const ToneSample &s, const ToneSample &before, bool mirrored, bool reverse) {
  float read = sqrtf((float)s.i * s.i + (float)s.q * s.q);
  rtty.level += (read - rtty.level) * 0.35f;
  rtty.peak = rtty.level > rtty.peak ? rtty.level : rtty.peak * 0.99925f;
  bool present = rtty.level > rtty.noise * 4.0f + 100.0f;
  bool varies = noiseLike(read, rtty.mean, rtty.square);
  if (rtty.level < rtty.noise || (!present && varies)) rtty.noise += (rtty.level - rtty.noise) * 0.01f;
  if (s.t - before.t > 10000) return;
  float hz = turnHz(s, before, mirrored);
  rtty.hz += (hz - rtty.hz) * (rttyMode == 2 ? 0.7f : 0.4f);                                    // 75 Bd: bits of 13 ms
  bool high = rtty.hz > (rtty.markHz + rtty.spaceHz) / 2;            // markHz and spaceHz: the higher and the lower tone
  bool mark = high != reverse;
  if (present) {
    if (high) rtty.markHz += (rtty.hz - rtty.markHz) * 0.01f; else rtty.spaceHz += (rtty.hz - rtty.spaceHz) * 0.01f;
  }

  if (!rtty.receiving) {
    if (present && rtty.mark && !mark) {                            // The edge of a start bit
      rtty.receiving = true;
      rtty.start = s.t - (s.t - before.t) / 2;
      rtty.bit = -1;
      rtty.sum = 0;
      rtty.code = 0;
    }
  } else {
    uint32_t centre = rtty.start + (uint32_t)((rtty.bit + 1.5f) * RTTY_BIT_US);
    if ((int32_t)(s.t - (centre - RTTY_BIT_US / 4)) >= 0 && (int32_t)(s.t - (centre + RTTY_BIT_US / 4)) <= 0) {
      rtty.sum += mark ? 1 : -1;
    } else if ((int32_t)(s.t - (centre + RTTY_BIT_US / 4)) > 0) {
      bool value = rtty.sum > 0;
      if (rtty.bit == -1 && value) rtty.receiving = false;          // Not a start bit
      else if (rtty.bit >= 0 && rtty.bit < 5) rtty.code |= value << rtty.bit;
      else if (rtty.bit == 5) {
        if (value) rttyChar(rtty.code);                             // Without its stop bit it is noise
        rtty.receiving = false;
      }
      rtty.bit++;
      rtty.sum = 0;
    }
  }
  rtty.mark = mark;
}

static String rttyDetails(unsigned long ms) {
  if (!rtty.charAt || ms - rtty.charAt > 10000) return "";
  int shift = lroundf((rtty.markHz - rtty.spaceHz) / 5) * 5, hz = lroundf((rtty.markHz + rtty.spaceHz) / 2 / 5) * 5;
  return String(rttyBaud[rttyMode]) + " Bd  " + String(shift) + " Hz  " + (hz > 0 ? "+" : "") + String(hz) + " Hz  " +
         String((int)lroundf(20 * log10f(rtty.peak / max(rtty.noise, 1.0f)))) + " dB";
}

// PSK31: BPSK at 31.25 baud: a 1 keeps the phase, a 0 turns it over, and the text is in varicode with 00 between the
// characters. The strength drops where the phase turns, which gives the clock: the weakest of 16 parts of a symbol,
// averaged, is the border. The middle half of each symbol is added up, with the offset of the tone turned out. That
// offset follows from the turn of the square of the samples, which a phase turned over does not change.
#define PSK_SYMBOL_US 32000L
#define PSK_PARTS 16

static const uint16_t varicode[95] PROGMEM = {                      // ' ' to '~', with the leading 1
  1, 511, 351, 501, 475, 725, 699, 383, 251, 247, 367, 479, 117, 53, 87, 431, 183, 189, 237, 255, 375, 347, 363, 429,
  427, 439, 245, 445, 493, 85, 471, 687, 701, 125, 235, 173, 181, 119, 219, 253, 341, 127, 509, 381, 215, 187, 221,
  171, 213, 477, 175, 111, 109, 343, 437, 349, 373, 379, 685, 503, 495, 507, 703, 365, 735, 11, 95, 47, 45, 3, 61, 91,
  43, 13, 491, 191, 27, 59, 15, 7, 63, 447, 21, 23, 5, 55, 123, 107, 223, 93, 469, 695, 443, 693, 727};

static struct {
  float level, peak, noise, hz;                                     // hz: the turn of the tone, not mirrored
  float mean, square;
  float quality;                                                    // 1 when every symbol keeps or turns over the phase
  float parts[PSK_PARTS];
  float zi, zq, lastI, lastQ;                                       // The sum of this symbol and of the one before
  uint32_t origin, windowAt, lastWindowAt, charAt;
  byte border;                                                      // The weakest part
  bool summing, last;
  uint16_t bits;
} psk;

static void pskReset() {
  memset(&psk, 0, sizeof(psk));
}

static void pskChar(uint16_t code) {
  char c = 0;
  if (code == 0b11101 || code == 0b11111) c = ' ';                  // LF and CR
  for (byte i = 0; i < 95 && !c; i++) if (pgm_read_word(&varicode[i]) == code) c = ' ' + i;
  if (c && psk.quality > 0.5f) add(c);                              // Noise gives turns of any size
  psk.charAt = millis();
}

static void pskSymbol() {
  bool before = psk.last;
  psk.last = psk.zi != 0 || psk.zq != 0;
  if (!before || psk.windowAt - psk.lastWindowAt > (uint32_t)(PSK_SYMBOL_US * 3 / 2)) return;   // No symbol just before
  float turn = -2 * PI * psk.hz * (psk.windowAt - psk.lastWindowAt) * 1e-6f;                      // The offset between the two
  float re = psk.zi * psk.lastI + psk.zq * psk.lastQ, im = psk.zq * psk.lastI - psk.zi * psk.lastQ;
  float dr = re * cosf(turn) - im * sinf(turn), di = re * sinf(turn) + im * cosf(turn);
  bool bit = dr > 0;                                                // The same phase is a 1
  float size = dr * dr + di * di;
  if (size > 0) psk.quality += ((dr * dr - di * di) / size - psk.quality) * 0.1f;   // cos of twice the turn
  psk.bits = psk.bits << 1 | bit;
  if ((psk.bits & 3) == 0) {
    if (psk.bits >> 2) pskChar(psk.bits >> 2);
    psk.bits = 0;
  } else if (psk.bits > 0x3FFF) {
    psk.bits &= 1;                                                  // Longer than any character: noise
  }
}

static void pskSample(const ToneSample &s, const ToneSample &before) {
  float read = sqrtf((float)s.i * s.i + (float)s.q * s.q);
  psk.level += (read - psk.level) * 0.35f;
  psk.peak = psk.level > psk.peak ? psk.level : psk.peak * 0.99925f;
  bool present = psk.level > psk.noise * 4.0f + 100.0f;                                         // Only for the signal to noise shown
  bool varies = noiseLike(read, psk.mean, psk.square);
  if (psk.level < psk.noise || (!present && varies)) psk.noise += (psk.level - psk.noise) * 0.01f;
  uint32_t dt = s.t - before.t;                                     // Noise is not left out: the quality of the turns is what counts
  if (dt < 5000) {                                                  // The square turns twice as fast
    float i2 = (float)s.i * s.i - (float)s.q * s.q, q2 = 2.0f * s.i * s.q;
    float bi = (float)before.i * before.i - (float)before.q * before.q, bq = 2.0f * before.i * before.q;
    float hz = atan2f(q2 * bi - i2 * bq, i2 * bi + q2 * bq) / (4 * PI) * 1e6f / dt;
    psk.hz += (hz - psk.hz) * 0.01f;
  }

  if (s.t - psk.origin >= PSK_SYMBOL_US * 100000UL) psk.origin += PSK_SYMBOL_US * 100000UL;     // A whole number of symbols, so micros() may wrap
  uint32_t inSymbol = (s.t - psk.origin) % PSK_SYMBOL_US;
  byte part = inSymbol * PSK_PARTS / PSK_SYMBOL_US;
  psk.parts[part] += (read - psk.parts[part]) * 0.05f;
  long rel = ((long)inSymbol - (psk.border * PSK_SYMBOL_US / PSK_PARTS + PSK_SYMBOL_US / PSK_PARTS / 2) + 2 * PSK_SYMBOL_US) % PSK_SYMBOL_US;
  if (rel >= PSK_SYMBOL_US / 4 && rel < PSK_SYMBOL_US * 3 / 4) {    // The middle half
    if (!psk.summing) {
      psk.summing = true;
      psk.windowAt = s.t - (rel - PSK_SYMBOL_US / 4);
      psk.zi = psk.zq = 0;
    }
    float turn = -2 * PI * psk.hz * (s.t - psk.windowAt) * 1e-6f;
    float c = cosf(turn), sn = sinf(turn);
    psk.zi += s.i * c - s.q * sn;
    psk.zq += s.i * sn + s.q * c;
  } else if (psk.summing) {
    psk.summing = false;
    pskSymbol();
    psk.lastI = psk.zi;
    psk.lastQ = psk.zq;
    psk.lastWindowAt = psk.windowAt;
    float sum = 0, low = psk.parts[0];                              // A new border when it stands out
    byte lowest = 0;
    for (byte i = 0; i < PSK_PARTS; i++) {
      sum += psk.parts[i];
      if (psk.parts[i] < low) { low = psk.parts[i]; lowest = i; }
    }
    if (low < sum / PSK_PARTS * 0.85f) psk.border = lowest;
  }
}

static String pskDetails(unsigned long ms) {
  if (!psk.charAt || ms - psk.charAt > 10000) return "";
  int hz = lroundf(radio.toneMirrored() ? -psk.hz : psk.hz);
  return String("PSK31  ") + (hz > 0 ? "+" : "") + String(hz) + " Hz  " +
         String((int)lroundf(20 * log10f(psk.peak / max(psk.noise, 1.0f)))) + " dB";
}

// The strongest tone between 300 and 1300 Hz: the filter of the patch (about 200 Hz wide) is moved in steps of
// 100 Hz and the highest strength in 60 ms is kept, long enough for a dash. Then the turn of the phase there gives
// the exact tone.
int CWSearch() {
  float best = 0;
  int bestHz = 0;
  for (int hz = 300; hz <= 1300; hz += 100) {
    if (!radio.setToneStep(hz)) return 0;
    delay(5);
    float top = 0;
    for (unsigned long start = millis(); millis() - start < 60;) {
      uint16_t re, im;
      if (!Tuner_Read_Memory_Now(radio.toneCell(), re) || !Tuner_Read_Memory_Now(radio.toneCell() + 1, im)) continue;
      float x = (int16_t)re, y = (int16_t)im;
      top = max(top, sqrtf(x * x + y * y));
    }
    if (top > best) {
      best = top;
      bestHz = hz;
    }
  }
  if (best < 1500) return 0;                                                                     // Noise is up to about 1000
  radio.setToneStep(bestHz);
  delay(5);
  float turn = 0;
  byte count = 0;
  for (unsigned long start = millis(); millis() - start < 300 && count < 20;) {                   // Only while the key is down
    uint16_t re1, im1, re2, im2;
    unsigned long t1 = micros();
    if (!Tuner_Read_Memory_Now(radio.toneCell(), re1) || !Tuner_Read_Memory_Now(radio.toneCell() + 1, im1)) continue;
    unsigned long t2 = micros();
    if (!Tuner_Read_Memory_Now(radio.toneCell(), re2) || !Tuner_Read_Memory_Now(radio.toneCell() + 1, im2)) continue;
    ToneSample a = {t1, (int16_t)re1, (int16_t)im1}, b = {t2, (int16_t)re2, (int16_t)im2};
    if (sqrtf((float)b.i * b.i + (float)b.q * b.q) < best * 0.5f) continue;
    turn += turnHz(b, a, radio.toneMirrored());
    count++;
  }
  radio.setToneStep(PSKActive() ? PSK_TONE : radio.cwPitch);
  return bestHz + (count ? lroundf(turn / count) : 0);
}

void CWDecode() {
  static bool active = false;
  static byte mode = 0;
  static uint32_t done = 0;
  static unsigned long stepAt = 0, detailsAt = 0;

  const bool mainScreen = !SpectrumCovers() && !menu && !BWtune && !freqkeypadtune && !freqBandPicker && !screenmute && !afscreen && !rdsstatscreen;
  if (!TextShown() || !mainScreen || seek) {
    sampling = false;
    if (samples && !sampler) {                                     // The task has gone: FM needs the memory for Wi-Fi and RDS2
      free(samples);
      samples = nullptr;
    }
    if (active && shown && !TextShown() && mainScreen) restoreBoxes();
    if (!TextShown()) {                                            // Another mode: the text is forgotten. Behind a menu it stays
      active = false;
      memset(text, 0, sizeof(text));
      row = 0;
      width = 0;
    }
    return;
  }
  byte now = RTTYActive() ? 2 : PSKActive() ? 3 : 1;
  if (!active || mode != now) {
    active = true;
    mode = now;
    cwReset();
    rttyReset();
    pskReset();
    memset(text, 0, sizeof(text));
    row = 0;
    width = 0;
    redraw = true;
  }
  if (redraw) drawField();

  unsigned long ms = millis();
  if (ms - stepAt >= 250) {                                         // A new patch clears the step, and the oscillator may change
    stepAt = ms;
    if (!radio.setToneStep(mode == 2 ? RTTY_CENTER : mode == 3 ? PSK_TONE : radio.cwPitch)) return;   // No filter in this patch
    if (!samples) samples = (ToneSample *)calloc(CW_SAMPLES, sizeof(ToneSample));
    if (!samples) return;
    if (!sampling) done = sampleHead;
    portENTER_CRITICAL(&samplerLock);                               // The task may be on its way out
    sampling = true;
    const bool start = !sampler;
    if (start) sampler = (TaskHandle_t)1;                           // Taken, until the real handle is there
    portEXIT_CRITICAL(&samplerLock);
    if (start && xTaskCreatePinnedToCore(Sampler, "tone", 2048, nullptr, 2, &sampler, 0) != pdPASS) {
      sampler = nullptr;
      sampling = false;
      return;
    }
  }
  if (!sampling) return;

  uint32_t head = sampleHead;
  if (head - done > CW_SAMPLES - 1) done = head - (CW_SAMPLES - 1);  // Too far behind: the oldest are written over
  bool mirrored = radio.toneMirrored();
  for (; done + 1 < head; done++) {
    const ToneSample &before = samples[done % CW_SAMPLES], &s = samples[(done + 1) % CW_SAMPLES];
    if (mode == 2) rttySample(s, before, mirrored, rttyReverse);
    else if (mode == 3) pskSample(s, before);
    else cwSample(s, before, mirrored);
  }

  if (ms - detailsAt >= 500) {                                      // Speed, distance to the tone and signal to noise
    detailsAt = ms;
    showDetails(mode == 2 ? rttyDetails(ms) : mode == 3 ? pskDetails(ms) : cwDetails(ms));
  }
}
