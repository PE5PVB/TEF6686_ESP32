#include "games.h"
#include "gui.h"
#include "constants.h"
#include "audiocues.h"
#include <EEPROM.h>

extern volatile int rotary;
extern unsigned int frequency;
extern void tftReplace(int8_t offset, const String & textold, const String & text, int16_t x, int16_t y, int color, int smoothcolor, int background, uint8_t fontsize);

// ============================================================================ shared
static byte knobPin, modePin, bwPin, bandPin;
static const byte SOUND_LEVEL = 5;  // -5 dB, like the beeps of the radio
static uint16_t frameInner;         // the inner line of the frames, from the theme

// ---------------------------------------------------------------------------- sound
// A sound engine on the tone generator of the tuner that does not stop the game. A sound
// effect is a row of segments, each sliding the lead voice from a to b in ms milliseconds
// while a second voice holds the note h (0 = none). Under the effects a tune can loop: a
// melody and a bass line of equal length in MIDI notes, one step each (0 = rest, bit 7 = tied
// to the note before). The tuner sums the two voices, so a chord or a bass under a melody
// costs nothing; an effect borrows both voices and the tune picks up in time afterwards.
// The game calls sound::update() every frame and from its wait loops; every call is at most
// one I2C command.
struct Seg { uint16_t ms; uint16_t a, b, h; };
struct Tune { const uint8_t *melody, *bass; byte len; uint16_t step; };
namespace sound {
static const Seg *seq = nullptr;
static byte len, idx, prio;
static uint32_t t0;
static const Tune *tune = nullptr;
static byte pos;
static uint32_t tuneT0;
static bool musicOn = true, genOn = false;
static bool passRadio = false;         // between the sounds: the radio (true) or silence
static uint16_t lastA, lastH;
static int8_t lastLa, lastLh;
static const int8_t MUSIC_LEVEL = -(SOUND_LEVEL + 7), BASS_LEVEL = -(SOUND_LEVEL + 9), SILENT = -30;
static const uint16_t NOTE_HZ[12] = {4186, 4435, 4699, 4978, 5274, 5588, 5920, 6272, 6645, 7040, 7459, 7902};

static uint16_t hz(uint8_t note) {
  note &= 0x7F;
  return note ? NOTE_HZ[note % 12] >> (9 - note / 12) : 0;
}

static void generatorOff() {
  if (!genOn) return;
  genOn = false;
  if (passRadio) radio.toneStop(); else radio.toneSilence();
  if (radio.mute) radio.setMute();
}

// Whether the radio is heard between the sounds; the games are silent, the RDS quiz is not
static void setPassRadio(bool on) {
  passRadio = on;
  if (!genOn) {
    if (on) radio.toneStop(); else radio.toneSilence();
    if (radio.mute) radio.setMute();
  }
}

static void generatorOn(uint16_t f) {
  if (genOn) return;
  genOn = true;
  radio.toneStart(-SOUND_LEVEL, f);
  lastA = lastH = 0;
  lastLa = lastLh = 0;
}

// Sets the two voices, skipping the I2C command when nothing changed
static void voices(int8_t la, uint16_t a, int8_t lh, uint16_t h) {
  if (a == lastA && h == lastH && la == lastLa && lh == lastLh) return;
  lastA = a;
  lastH = h;
  lastLa = la;
  lastLh = lh;
  radio.toneSet(la, a, lh, h);
}

// Ends the effect and the tune; the generator goes off
static void stop() {
  seq = nullptr;
  tune = nullptr;
  generatorOff();
}

static void applyEffect(uint32_t t) {
  const Seg &g = seq[idx];
  uint16_t a = g.a + (int32_t)(g.b - g.a) * (int32_t)t / g.ms;
  // Two voices sum to +6 dB, so each gets 4 dB less
  int8_t level = g.h ? -SOUND_LEVEL - 4 : -SOUND_LEVEL;
  voices(level, a, level, g.h);
}

// Starts an effect; one that is playing is only cut by one of equal or higher priority
static void play(const Seg *s, byte n, byte priority = 1) {
  if (seq && priority < prio) return;
  generatorOn(s->a);
  seq = s;
  len = n;
  idx = 0;
  prio = priority;
  t0 = millis();
  applyEffect(0);
}

// Starts a tune from its first step, or stops the music with nullptr
static void music(const Tune *t) {
  tune = t;
  pos = 0;
  tuneT0 = millis();
  if (!t && !seq) generatorOff();  // no tune and no effect: the last note must not hang on
}

static void setMusic(bool on) {
  musicOn = on;
  if (!on && !seq) generatorOff();
}

static void update() {
  if (seq) {
    uint32_t t = millis() - t0;
    while (t >= seq[idx].ms) {
      t -= seq[idx].ms;
      t0 += seq[idx].ms;
      if (++idx >= len) {
        seq = nullptr;
        if (!tune || !musicOn) generatorOff();
        break;
      }
    }
    if (seq) {
      applyEffect(t);
      return;
    }
  }
  if (!tune || !musicOn) return;
  uint32_t t = millis() - tuneT0;
  while (t >= tune->step) {
    t -= tune->step;
    tuneT0 += tune->step;
    if (++pos >= tune->len) pos = 0;
  }
  uint8_t m = tune->melody[pos], next = tune->melody[pos + 1 < tune->len ? pos + 1 : 0];
  uint16_t a = hz(m), h = hz(tune->bass[pos]);
  // The melody lets go in the last fifth of a note that is not tied to the next, so
  // repeated notes stay apart; a rest is a 10 Hz tone far below hearing
  bool release = !(next & 0x80) && t > tune->step - tune->step / 5;
  if (!genOn) generatorOn(a ? a : 10);
  voices(a && !release ? MUSIC_LEVEL : SILENT, a ? a : 10, BASS_LEVEL, h);
}

// Waits until the effect is over, for at most ms milliseconds
static void finish(uint16_t ms = 3000) {
  uint32_t end = millis() + ms;
  while (seq && millis() < end) {
    update();
    delay(5);
  }
}
}  // namespace sound
#define PLAY(name, prio) sound::play(name, sizeof(name) / sizeof(name[0]), prio)

// A delay that keeps the sound going
static void wait(uint16_t ms) {
  uint32_t end = millis() + ms;
  while (millis() < end) {
    sound::update();
    delay(1);
  }
}

// A single sliding tone with values decided at run time
static Seg oneSeg[1];
static void blip(uint16_t ms, uint16_t from, uint16_t to, byte prio) {
  oneSeg[0] = {ms, from, to, 0};
  sound::play(oneSeg, 1, prio);
}

// The sounds the games share
static const Seg SND_TICK[] = {{15, 1200, 1200, 0}};
static const Seg SND_OK[] = {{30, 1500, 1500, 0}};
static const Seg SND_PAUSE[] = {{30, 600, 600, 0}};
static const Seg SND_START[] = {{60, 523, 523, 0}, {60, 659, 659, 0}, {110, 784, 784, 392}};
static const Seg SND_LEVEL[] = {{50, 1047, 1047, 523}, {90, 1568, 1568, 784}};
static const Seg SND_FANFARE[] = {{50, 1047, 1047, 523}, {50, 1319, 1319, 659}, {50, 1568, 1568, 784}, {130, 2093, 2093, 1047}};
static const Seg SND_FAME[] = {{60, 784, 784, 392}, {60, 988, 988, 494}, {60, 1175, 1175, 587}, {60, 1568, 1568, 784}, {180, 2093, 2093, 1047}};
static const Seg SND_LOSE[] = {{600, 800, 150, 0}, {300, 120, 100, 0}};

// The scores are 16 bits in the EEPROM, so they stop at 65000
static uint16_t addPoints(uint16_t score, uint32_t points) {
  return score + points > 65000 ? 65000 : score + points;
}

// A smooth text in a colour of its own: the anti-aliasing shade for it
static int smoothOf(uint16_t color) {
  return tft.alphaBlend(128, color, BackgroundColor);
}

// A push, waited out with a little debounce
static bool pressed(byte pin) {
  if (ReadButton(pin) == HIGH) return false;
  delay(20);
  while (ReadButton(pin) == LOW) delay(10);
  delay(20);
  return true;
}

// Waits for a push on the knob (true) or on MODE (false)
static bool waitForKnob() {
  for (;;) {
    sound::update();
    if (pressed(modePin)) return false;
    if (pressed(knobPin)) return true;
    delay(10);
  }
}

// A box in the middle of the screen for the messages
static void box(const String &title, const String &line1, const String &line2) {
  tft.fillRoundRect(40, 66, 240, 112, 8, BackgroundColor);
  tft.drawRoundRect(40, 66, 240, 112, 8, FrameColor);
  tft.drawRoundRect(42, 68, 236, 108, 7, frameInner);
  tftPrint(ACENTER, title, 160, 78, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, line1, 160, 122, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, line2, 160, 146, ActiveColor, ActiveColorSmooth, 16);
}

// A block with a bevel, the look of the tetris pieces and the icons
static void bevel(int x, int y, int size, uint16_t color) {
  tft.fillRect(x, y, size, size, color);
  uint16_t light = tft.alphaBlend(110, White, color), dark = tft.alphaBlend(120, 0x0000, color);
  tft.drawFastHLine(x, y, size, light);
  tft.drawFastVLine(x, y, size, light);
  tft.drawFastHLine(x, y + size - 1, size, dark);
  tft.drawFastVLine(x + size - 1, y, size, dark);
}

// ---------------------------------------------------------------- hall of fame
// Five scores with three initials, kept in the EEPROM in 6 bytes each
static const byte SCORES = 5, NAME_LEN = 3;

struct HallOfFame {
  int eeBase;
  struct {
    uint16_t score;
    char name[NAME_LEN + 1];
  } entry[SCORES];

  void load() {
    for (byte i = 0; i < SCORES; i++) {
      int base = eeBase + i * 6;
      entry[i].score = EEPROM.readUShort(base);
      bool valid = entry[i].score != 0xFFFF;
      for (byte c = 0; c < NAME_LEN; c++) {
        char ch = EEPROM.readByte(base + 2 + c);
        if (ch != ' ' && (ch < 'A' || ch > 'Z')) valid = false;
        entry[i].name[c] = ch;
      }
      entry[i].name[NAME_LEN] = 0;
      if (!valid) {  // a new EEPROM, or garbage
        entry[i].score = 0;
        strcpy(entry[i].name, "---");
      }
    }
  }

  void save() {
    for (byte i = 0; i < SCORES; i++) {
      int base = eeBase + i * 6;
      EEPROM.writeUShort(base, entry[i].score);
      for (byte c = 0; c < NAME_LEN; c++) EEPROM.writeByte(base + 2 + c, entry[i].name[c]);
    }
    EEPROM.commit();
  }

  int rankOf(uint16_t score) {
    for (byte i = 0; i < SCORES; i++) if (score > entry[i].score) return i;
    return -1;
  }

  // Three letters, chosen with the knob
  void enterName(char *name) {
    static const char letters[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const byte count = sizeof(letters) - 1;
    byte idx[NAME_LEN] = {1, 1, 1};
    byte slot = 0;
    bool cursor = true;
    tft.fillRoundRect(40, 66, 240, 112, 8, BackgroundColor);
    tft.drawRoundRect(40, 66, 240, 112, 8, PrimaryColor);
    tft.drawRoundRect(42, 68, 236, 108, 7, frameInner);
    tftPrint(ACENTER, "HIGH SCORE!", 160, 74, PrimaryColor, PrimaryColorSmooth, 28);
    tftPrint(ACENTER, "Turn: letter  Push: next  MODE: done", 160, 152, ActiveColor, ActiveColorSmooth, 16);
    rotary = 0;
    for (;;) {
      for (byte i = 0; i < NAME_LEN; i++) {
        int x = 130 + i * 30;
        tft.fillRect(x - 12, 108, 24, 40, BackgroundColor);
        tftPrint(ACENTER, String(letters[idx[i]]), x, 110, i == slot ? PrimaryColor : ActiveColor, i == slot ? PrimaryColorSmooth : ActiveColorSmooth, 28);
        if (i == slot && cursor) tft.fillRect(x - 10, 144, 20, 2, PrimaryColor);
      }
      uint32_t until = millis() + 250;
      bool changed = false;
      while (millis() < until && !changed) {
        sound::update();
        if (rotary) {
          idx[slot] = (idx[slot] + (rotary < 0 ? 1 : count - 1)) % count;
          rotary = 0;
          PLAY(SND_TICK, 1);
          cursor = true;
          changed = true;
        } else if (pressed(knobPin)) {
          PLAY(SND_OK, 1);
          slot++;
          cursor = true;
          changed = true;
        } else if (pressed(modePin)) {
          slot = NAME_LEN;
          changed = true;
        } else {
          delay(5);
        }
      }
      if (slot >= NAME_LEN) break;
      if (!changed) cursor = !cursor;
    }
    for (byte i = 0; i < NAME_LEN; i++) name[i] = letters[idx[i]];
    name[NAME_LEN] = 0;
  }

  // Fanfare, name entry and the place in the table, or -1 when the score is too low
  int enter(uint16_t score) {
    int rank = rankOf(score);
    if (rank < 0) return -1;
    PLAY(SND_FAME, 3);
    char name[NAME_LEN + 1];
    enterName(name);
    for (int i = SCORES - 1; i > rank; i--) entry[i] = entry[i - 1];
    entry[rank].score = score;
    strcpy(entry[rank].name, name);
    save();
    return rank;
  }

  void draw(int x, int y, int lineHeight) {
    for (byte i = 0; i < SCORES; i++) {
      int ly = y + i * lineHeight;
      tftPrint(ALEFT, String(i + 1) + ".", x, ly, ActiveColor, ActiveColorSmooth, 16);
      tftPrint(ALEFT, entry[i].name, x + 24, ly, PrimaryColor, PrimaryColorSmooth, 16);
      tftPrint(ARIGHT, entry[i].score ? String(entry[i].score) : "", x + 112, ly, PrimaryColor, PrimaryColorSmooth, 16);
    }
  }
};

static HallOfFame snakeFame = {EE_SNAKE_SCORES, {}};
static HallOfFame tetrisFame = {EE_TETRIS_SCORES, {}};
static HallOfFame tefmanFame = {EE_TEFMAN_SCORES, {}};
static HallOfFame invadersFame = {EE_INVADERS_SCORES, {}};
static HallOfFame tefbrosFame = {EE_TEFBROS_SCORES, {}};
static HallOfFame rdsquizFame = {EE_RDSQUIZ_SCORES, {}};

// ============================================================================ snake
namespace snake {

// Playfield of 30 x 20 cells of 10 px, framed, with the scores above it
static const byte CELL = 10, COLS = 30, ROWS = 20;
static const int FX = 10, FY = 30;              // top left of the field
static const int CELLS = COLS * ROWS;
static const byte FOODS_PER_LEVEL = 5;
static const byte BONUS_LIFE = 40;               // steps a bonus stays
static const byte WALLS_FROM_LEVEL = 3, WALLS_PER_LEVEL = 4;

enum { UP, RIGHT, DOWN, LEFT };
enum { FREE, SNAKE, WALL };

// The snake is a ring of cells, the head at the front
static byte bodyX[CELLS], bodyY[CELLS];
static int head, length;
static byte grid[COLS][ROWS];
static byte dir, turnQueue[2], turnCount;
static byte foodX, foodY, bonusX, bonusY, bonusLeft, bonusCount;
static byte grow, foods, level;
static uint16_t score;
static uint32_t stepInterval;
static uint16_t bgA, bgB, scaleA, scaleB, headRim, wallDark, leafGreen, stemBrown;
static uint16_t scoreShown, bestShown;
static byte levelShown;

static const uint8_t MEL_SNAKE[64] = {77, 0, 81, 0, 84, 212, 81, 77, 79, 0, 82, 0, 79, 207, 207, 0, 81, 0, 84, 0, 89, 217, 88, 84, 86, 214, 84, 82, 81, 209, 209, 0, 82, 0, 86, 0, 89, 217, 86, 82, 81, 0, 84, 0, 81, 209, 209, 0, 79, 81, 82, 84, 86, 84, 82, 79, 77, 205, 205, 205, 0, 0, 0, 0};
static const uint8_t BAS_SNAKE[64] = {53, 181, 181, 181, 60, 188, 188, 188, 55, 183, 183, 183, 60, 188, 188, 188, 53, 181, 181, 181, 57, 185, 185, 185, 58, 186, 186, 186, 60, 188, 188, 188, 58, 186, 186, 186, 53, 181, 181, 181, 53, 181, 181, 181, 60, 188, 188, 188, 60, 188, 188, 188, 60, 188, 188, 188, 53, 181, 181, 181, 181, 181, 181, 181};
static const Tune TUNE_SNAKE = {MEL_SNAKE, BAS_SNAKE, 64, 170};
static const Seg SND_BONUS_IN[] = {{30, 1500, 1900, 0}, {30, 1900, 1500, 0}};
static const Seg SND_BONUS_EAT[] = {{40, 784, 784, 0}, {40, 988, 988, 0}, {40, 1175, 1175, 0}, {90, 1568, 1568, 784}};
static const Seg SND_WALLS[] = {{80, 180, 150, 0}, {80, 150, 120, 0}};
static void sfxStart()    { PLAY(SND_START, 3); }
static void sfxEat()      { blip(30, min(2000, 700 + 15 * length), min(2000, 900 + 15 * length), 1); }
static void sfxBonusIn()  { PLAY(SND_BONUS_IN, 1); }
static void sfxBonusEat() { PLAY(SND_BONUS_EAT, 2); }
static void sfxLevel()    { PLAY(SND_LEVEL, 2); }
static void sfxWalls()    { PLAY(SND_WALLS, 2); }
static void sfxPause()    { PLAY(SND_PAUSE, 3); }
static void sfxDead()     { PLAY(SND_LOSE, 3); }

// Steering is relative to the snake: clockwise turns right. Two turns can be queued,
// so a quick left-left U-turn works at any speed.
static void readKnob() {
  if (rotary == 0) return;
  if (turnCount < 2) turnQueue[turnCount++] = rotary < 0 ? RIGHT : LEFT;
  rotary = 0;
}

// ---------------------------------------------------------------- drawing
static int px(byte x) { return FX + x * CELL; }
static int py(byte y) { return FY + y * CELL; }
static uint16_t cellBg(byte x, byte y) { return (x + y) & 1 ? bgB : bgA; }

static void clearCell(byte x, byte y) {
  tft.fillRect(px(x), py(y), CELL, CELL, cellBg(x, y));
}

static void drawFrame(uint16_t color) {
  tft.drawRect(FX - 3, FY - 3, COLS * CELL + 6, ROWS * CELL + 6, color);
  tft.drawRect(FX - 1, FY - 1, COLS * CELL + 2, ROWS * CELL + 2, frameInner);
}

// Ring index k of the snake: scales in two tones, the tail tapered
static void drawSegment(int k, bool isTail) {
  byte x = bodyX[k], y = bodyY[k];
  uint16_t color = k & 1 ? scaleA : scaleB;
  if (isTail) {
    clearCell(x, y);
    tft.fillRoundRect(px(x) + 2, py(y) + 2, CELL - 4, CELL - 4, 3, color);
  } else {
    tft.fillRoundRect(px(x), py(y), CELL, CELL, 3, color);
  }
}

static void drawHead(byte x, byte y) {
  int x0 = px(x), y0 = py(y);
  tft.fillRoundRect(x0, y0, CELL, CELL, 4, PrimaryColor);
  tft.drawRoundRect(x0, y0, CELL, CELL, 4, headRim);
  int ex1 = x0 + 2, ey1 = y0 + 2, ex2 = x0 + 6, ey2 = y0 + 6;  // the eyes
  int dx = 0, dy = 0;  // the pupils look ahead
  switch (dir) {
    case UP:    ey2 = ey1; break;
    case DOWN:  ey1 = ey2; dy = 1; break;
    case LEFT:  ex2 = ex1; break;
    case RIGHT: ex1 = ex2; dx = 1; break;
  }
  tft.fillRect(ex1, ey1, 2, 2, White);
  tft.fillRect(ex2, ey2, 2, 2, White);
  tft.drawPixel(ex1 + dx, ey1 + dy, bgA);
  tft.drawPixel(ex2 + dx, ey2 + dy, bgA);
}

static void drawApple(byte x, byte y) {
  int cx = px(x) + 5, cy = py(y) + 5;
  tft.fillCircle(cx, cy, 4, SignificantColor);
  tft.drawPixel(cx - 2, cy - 2, White);
  tft.fillRect(cx, cy - 5, 1, 2, stemBrown);
  tft.fillRect(cx + 1, cy - 5, 2, 1, leafGreen);
}

static void drawBonus() {
  clearCell(bonusX, bonusY);
  if (bonusLeft < 10 && bonusCount & 1) return;  // nearly gone: blinks
  int cx = px(bonusX) + 5, cy = py(bonusY) + 5, r = 2 + bonusCount % 3;  // pulses
  tft.fillCircle(cx, cy, r, PrimaryColor);
  tft.drawFastVLine(cx, cy - r, 2 * r + 1, cellBg(bonusX, bonusY));
  tft.drawFastHLine(cx - r, cy, 2 * r + 1, cellBg(bonusX, bonusY));
  tft.drawPixel(cx, cy, PrimaryColor);
}

static void drawBonusBar() {
  int w = 300L * bonusLeft / BONUS_LIFE;
  tft.fillRect(FX, FY + ROWS * CELL + 5, w, 3, PrimaryColor);
  tft.fillRect(FX + w, FY + ROWS * CELL + 5, 300 - w, 3, BackgroundColor);
}

static void drawWall(byte x, byte y) {
  int x0 = px(x), y0 = py(y);
  tft.fillRect(x0, y0, CELL, CELL, FrameColor);
  tft.drawFastHLine(x0, y0 + 4, CELL, wallDark);  // bricks
  tft.drawFastHLine(x0, y0 + 9, CELL, wallDark);
  tft.drawFastVLine(x0 + 6, y0, 4, wallDark);
  tft.drawFastVLine(x0 + 2, y0 + 5, 4, wallDark);
}

// The score line is drawn once per screen; afterwards only a changed value is replaced,
// old text in the background colour first, so nothing else blinks
static void drawBestLabel(uint16_t best, int color, int smooth) {
  tftPrint(ARIGHT, "BEST", FX + 300 - 10 - tftTextWidth(String(best), 16), 4, color, smooth, 16);
}

static void drawScoreLine() {
  tft.fillRect(0, 2, 320, 22, BackgroundColor);
  tftPrint(ALEFT, "SCORE", FX, 4, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ALEFT, String(score), FX + 58, 4, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ACENTER, "LEVEL " + String(level), 160, 4, SecondaryColor, SecondaryColorSmooth, 16);
  tftPrint(ARIGHT, String(snakeFame.entry[0].score), FX + 300, 4, PrimaryColor, PrimaryColorSmooth, 16);
  drawBestLabel(snakeFame.entry[0].score, ActiveColor, ActiveColorSmooth);
  scoreShown = score;
  levelShown = level;
  bestShown = snakeFame.entry[0].score;
}

static void updateScores() {
  uint16_t best = snakeFame.entry[0].score;
  if (score != scoreShown) {
    tftReplace(ALEFT, String(scoreShown), String(score), FX + 58, 4, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
    scoreShown = score;
  }
  if (level != levelShown) {
    tftReplace(ACENTER, "LEVEL " + String(levelShown), "LEVEL " + String(level), 160, 4, SecondaryColor, SecondaryColorSmooth, BackgroundColor, 16);
    levelShown = level;
  }
  if (best != bestShown) {  // the label moves with the width of the number
    drawBestLabel(bestShown, BackgroundColor, BackgroundColor);
    tftReplace(ARIGHT, String(bestShown), String(best), FX + 300, 4, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
    drawBestLabel(best, ActiveColor, ActiveColorSmooth);
    bestShown = best;
  }
}

static void drawField() {
  tft.fillScreen(BackgroundColor);
  drawFrame(FrameColor);
  for (byte x = 0; x < COLS; x++) {
    for (byte y = 0; y < ROWS; y++) {
      if (grid[x][y] == WALL) drawWall(x, y); else clearCell(x, y);
    }
  }
}

static void drawSnake() {
  for (int i = 0, k = head; i < length; i++, k = (k + CELLS - 1) % CELLS) {
    if (i) drawSegment(k, i == length - 1); else drawHead(bodyX[k], bodyY[k]);
  }
}

static void redrawAll() {
  drawField();
  drawScoreLine();
  drawSnake();
  drawApple(foodX, foodY);
  if (bonusLeft) {
    drawBonus();
    drawBonusBar();
  }
}

static void flashFrame() {
  for (byte n = 0; n < 2; n++) {
    drawFrame(PrimaryColor);
    wait(70);
    drawFrame(FrameColor);
    wait(70);
  }
}

// ---------------------------------------------------------------- game
// A free cell, away from the food and the bonus. Worked out in locals: the result may
// be foodX and foodY themselves, which the check compares against. With the field
// (nearly) full the result is off the field, so nothing can be eaten there.
static void freeCell(byte &outX, byte &outY, bool awayFromHead) {
  byte x, y;
  for (uint16_t tries = 0; tries < 2000; tries++) {
    x = random(COLS);
    y = random(ROWS);
    if (grid[x][y] != FREE || (x == foodX && y == foodY) || (bonusLeft && x == bonusX && y == bonusY)) continue;
    if (awayFromHead && abs(x - bodyX[head]) < 4 && abs(y - bodyY[head]) < 4) continue;
    outX = x;
    outY = y;
    return;
  }
  outX = outY = 255;
}

static void addWalls() {
  for (byte n = 0; n < WALLS_PER_LEVEL; n++) {
    byte x, y;
    freeCell(x, y, true);
    if (x == 255) break;                       // No free cell left
    grid[x][y] = WALL;
    drawWall(x, y);
  }
  sfxWalls();
}

static void newGame() {
  memset(grid, FREE, sizeof(grid));
  length = 4;
  dir = RIGHT;
  turnCount = 0;
  for (int i = 0; i < length; i++) {  // the tail is the oldest cell, the head the newest
    bodyX[i] = COLS / 2 - 4 + i;
    bodyY[i] = ROWS / 2;
    grid[bodyX[i]][bodyY[i]] = SNAKE;
  }
  head = length - 1;
  grow = 0;
  foods = 0;
  level = 1;
  score = 0;
  bonusLeft = 0;
  bonusCount = 0;
  stepInterval = 160;
  foodX = foodY = 255;
  freeCell(foodX, foodY, true);
  redrawAll();
  rotary = 0;
}

// The snake dissolves from the tail to the head, with falling tones
static void dissolve() {
  int tail = (head - length + 1 + CELLS) % CELLS;
  uint16_t pause = constrain(1200 / length, 3, 40);
  sound::music(nullptr);
  sfxDead();
  for (int i = 0, k = tail; i < length; i++, k = (k + 1) % CELLS) {
    tft.fillRoundRect(px(bodyX[k]), py(bodyY[k]), CELL, CELL, 3, SignificantColor);
    wait(pause);
    clearCell(bodyX[k], bodyY[k]);
  }
}

// One step; false when the snake dies
static bool step() {
  if (turnCount) {  // a turn from the queue, never straight back
    byte turn = turnQueue[0];
    turnQueue[0] = turnQueue[1];
    turnCount--;
    dir = turn == RIGHT ? (dir + 1) % 4 : (dir + 3) % 4;
  }
  int x = bodyX[head], y = bodyY[head];
  switch (dir) {
    case UP:    y--; break;
    case DOWN:  y++; break;
    case LEFT:  x--; break;
    case RIGHT: x++; break;
  }
  if (x < 0 || x >= COLS || y < 0 || y >= ROWS) return false;

  // The tail leaves first unless the snake grows, so chasing it is allowed
  int tail = (head - length + 1 + CELLS) % CELLS;
  bool tailGone = !grow;
  if (tailGone) {
    grid[bodyX[tail]][bodyY[tail]] = FREE;
    clearCell(bodyX[tail], bodyY[tail]);
    tail = (tail + 1) % CELLS;
    drawSegment(tail, true);  // the new tail tapers
  }
  if (grid[x][y] != FREE) {
    if (tailGone) length--;  // what is left on the field, for the dissolve
    return false;
  }
  if (grow) {
    grow--;
    length++;
  }

  drawSegment(head, false);  // the old head is body now
  head = (head + 1) % CELLS;
  bodyX[head] = x;
  bodyY[head] = y;
  grid[x][y] = SNAKE;
  drawHead(x, y);

  if (x == foodX && y == foodY) {
    score += 10;
    grow += 1;
    foods++;
    sfxEat();
    freeCell(foodX, foodY, false);
    drawApple(foodX, foodY);
    if (foods % FOODS_PER_LEVEL == 0) {
      level++;
      stepInterval = max((uint32_t)60, stepInterval - 12);
      sfxLevel();
      flashFrame();
      if (level >= WALLS_FROM_LEVEL) addWalls();
      if (!bonusLeft) {  // a bonus to go with the new level
        freeCell(bonusX, bonusY, false);
        bonusLeft = BONUS_LIFE;
        bonusCount = 0;
        drawBonus();
        sfxBonusIn();
      }
    }
    updateScores();
  } else if (bonusLeft && x == bonusX && y == bonusY) {
    score += 50;
    grow += 3;
    bonusLeft = 0;
    sfxBonusEat();
    updateScores();
    drawBonusBar();
  }

  if (bonusLeft) {  // the bonus pulses and runs out
    bonusLeft--;
    bonusCount++;
    if (bonusLeft == 0) clearCell(bonusX, bonusY); else drawBonus();
    drawBonusBar();
  }
  return true;
}

// Plays until the snake dies (true) or MODE is pressed (false)
static bool play() {
  uint32_t next = millis() + stepInterval;
  sound::music(&TUNE_SNAKE);
  for (;;) {
    sound::update();
    readKnob();
    if (pressed(modePin)) return false;
    if (pressed(knobPin)) {
      sfxPause();
      box("PAUSED", "Push the knob", "to go on");
      while (!pressed(knobPin)) {
        sound::update();
        if (pressed(modePin)) return false;
        delay(10);
      }
      redrawAll();
      rotary = 0;
      next = millis() + stepInterval;
    }
    if (millis() >= next) {
      if (!step()) return true;
      next = millis() + stepInterval;  // from now: a level flash must not be caught up on
    }
    delay(2);
  }
}

// Title, the hall of fame and a little snake that eats its way along the bottom.
// Returns true for a push on the knob, false for MODE.
static bool startScreen() {
  tft.fillScreen(BackgroundColor);
  drawFrame(FrameColor);
  tftPrint(ACENTER, "SNAKE", 160, 36, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, "HALL OF FAME", 160, 72, SecondaryColor, SecondaryColorSmooth, 16);
  snakeFame.draw(104, 92, 18);
  tftPrint(ACENTER, "Turn: steer   Push: start   MODE: back", 160, 190, ActiveColor, ActiveColorSmooth, 16);

  // The demo snake lives on the bottom row
  const byte row = ROWS - 1, demoLen = 7;
  int demoHead = 12;
  byte apple = 20;
  dir = RIGHT;
  for (byte x = 0; x < COLS; x++) clearCell(x, row);
  uint32_t next = millis();
  sound::music(&TUNE_SNAKE);
  for (;;) {
    sound::update();
    if (pressed(modePin)) return false;
    if (pressed(knobPin)) return true;
    if (millis() >= next) {
      next += 110;
      clearCell((demoHead - demoLen + COLS) % COLS, row);
      tft.fillRoundRect(px(demoHead), py(row), CELL, CELL, 3, demoHead & 1 ? scaleA : scaleB);
      demoHead = (demoHead + 1) % COLS;
      if (demoHead == apple) {
        PLAY(SND_TICK, 0);
        apple = (apple + 7 + random(10)) % COLS;
        if (apple == demoHead) apple = (apple + 3) % COLS;
      }
      drawHead(demoHead, row);
      drawApple(apple, row);
    }
    delay(5);
  }
}

static void gameOver() {
  dissolve();
  int rank = snakeFame.enter(score);
  updateScores();
  if (rank >= 0) box("GAME OVER", "Score " + String(score) + ", place " + String(rank + 1), "Push the knob to play again");
  else box("GAME OVER", "Score " + String(score), "Push the knob to play again");
}

static void run() {
  bgA = BackgroundColor;
  bgB = tft.alphaBlend(22, FrameColor, BackgroundColor);
  scaleA = SecondaryColor;
  scaleB = tft.alphaBlend(170, SecondaryColor, BackgroundColor);
  headRim = tft.alphaBlend(110, White, PrimaryColor);
  wallDark = tft.alphaBlend(120, BackgroundColor, FrameColor);
  leafGreen = tft.color565(60, 180, 60);
  stemBrown = tft.color565(120, 80, 30);
  if (!startScreen()) return;
  for (;;) {
    sfxStart();
    newGame();
    if (!play()) break;  // MODE during the game
    gameOver();
    if (!waitForKnob()) break;
  }
}

}  // namespace snake

// ============================================================================ tetris
namespace tetris {

// Playfield of 10 x 20 cells of 10 px in the middle, level and lines on the left,
// the next piece, score and best on the right
static const byte CELL = 10, COLS = 10, ROWS = 20;
static const int FX = 110, FY = 20;
static const int NEXT_X = 234, NEXT_Y = 42;      // preview box

// The seven pieces as 4 x 4 bitmaps, one per rotation, in the classic colours
static const uint16_t shapes[7][4] = {
  {0x0F00, 0x2222, 0x00F0, 0x4444},  // I
  {0x6600, 0x6600, 0x6600, 0x6600},  // O
  {0x4E00, 0x4640, 0x0E40, 0x4C40},  // T
  {0x6C00, 0x4620, 0x06C0, 0x8C40},  // S
  {0xC600, 0x2640, 0x0C60, 0x4C80},  // Z
  {0x8E00, 0x6440, 0x0E20, 0x44C0},  // J
  {0x2E00, 0x4460, 0x0E80, 0xC440}   // L
};
static const uint16_t colors[7] = {0x07FF, 0xFFE0, 0x901F, 0x07E0, 0xF800, 0x21BF, 0xFD20};

static byte field[COLS][ROWS];  // 0 empty, else piece + 1
static byte cur, rot, nextPiece;
static int cx, cy, ghostY;
static uint16_t score, lines;
static byte level;
static uint32_t interval;
static uint16_t scoreShown, bestShown, linesShown;
static byte levelShown;
static uint16_t ghostColor;

static const uint8_t MEL_TEFRIS[64] = {76, 0, 71, 72, 74, 0, 72, 71, 69, 0, 69, 72, 76, 204, 74, 72, 71, 199, 199, 72, 74, 202, 76, 204, 72, 200, 69, 197, 69, 197, 0, 0, 0, 74, 202, 77, 81, 209, 79, 77, 76, 204, 204, 72, 76, 204, 74, 72, 71, 199, 199, 72, 74, 202, 76, 204, 72, 200, 69, 197, 69, 197, 0, 0};
static const uint8_t BAS_TEFRIS[64] = {57, 0, 64, 0, 57, 0, 64, 0, 57, 0, 64, 0, 57, 0, 64, 0, 52, 0, 59, 0, 55, 0, 62, 0, 57, 0, 64, 0, 57, 0, 64, 0, 62, 0, 57, 0, 62, 0, 57, 0, 60, 0, 55, 0, 60, 0, 55, 0, 52, 0, 59, 0, 52, 0, 59, 0, 57, 0, 64, 0, 57, 0, 64, 0};
static const Tune TUNE_TEFRIS = {MEL_TEFRIS, BAS_TEFRIS, 64, 150};
static const Seg SND_LINES1[] = {{60, 1000, 1000, 0}};
static const Seg SND_LINES2[] = {{50, 1000, 1000, 0}, {60, 1200, 1200, 0}};
static const Seg SND_LINES3[] = {{50, 1000, 1000, 0}, {50, 1200, 1200, 0}, {70, 1400, 1400, 0}};
static void sfxMove()   { blip(10, 500, 500, 0); }
static void sfxRotate() { blip(15, 900, 1100, 0); }
static void sfxLock()   { blip(25, 220, 180, 1); }
static void sfxDrop()   { blip(40, 160, 100, 1); }
static void sfxLines(byte n) {
  if (n == 4) PLAY(SND_FANFARE, 2);  // a TEFris
  else if (n == 3) PLAY(SND_LINES3, 2);
  else if (n == 2) PLAY(SND_LINES2, 2);
  else PLAY(SND_LINES1, 2);
}
static void sfxLevel()  { PLAY(SND_LEVEL, 2); }
static void sfxStart()  { PLAY(SND_START, 3); }
static void sfxPause()  { PLAY(SND_PAUSE, 3); }

static bool cellBit(byte piece, byte r, byte row, byte col) {
  return (shapes[piece][r] >> (15 - (row * 4 + col))) & 1;
}

static int px(int x) { return FX + x * CELL; }
static int py(int y) { return FY + y * CELL; }

static bool fits(byte piece, byte r, int x, int y) {
  for (byte row = 0; row < 4; row++) {
    for (byte col = 0; col < 4; col++) {
      if (!cellBit(piece, r, row, col)) continue;
      int fx = x + col, fy = y + row;
      if (fx < 0 || fx >= COLS || fy >= ROWS) return false;
      if (fy >= 0 && field[fx][fy]) return false;
    }
  }
  return true;
}

// ---------------------------------------------------------------- drawing
static void drawBlock(int x, int y, uint16_t color) {
  if (y < 0) return;
  bevel(px(x), py(y), CELL, color);
}

static void eraseBlock(int x, int y) {
  if (y < 0) return;
  tft.fillRect(px(x), py(y), CELL, CELL, BackgroundColor);
}

static void drawGhostBlock(int x, int y) {
  if (y < 0) return;
  tft.drawRect(px(x) + 1, py(y) + 1, CELL - 2, CELL - 2, ghostColor);
}

static int landingY() {
  int y = cy;
  while (fits(cur, rot, cx, y + 1)) y++;
  return y;
}

static void showPiece() {
  ghostY = landingY();
  for (byte row = 0; row < 4; row++) {
    for (byte col = 0; col < 4; col++) {
      if (!cellBit(cur, rot, row, col)) continue;
      if (ghostY != cy) drawGhostBlock(cx + col, ghostY + row);
    }
  }
  for (byte row = 0; row < 4; row++) {
    for (byte col = 0; col < 4; col++) {
      if (cellBit(cur, rot, row, col)) drawBlock(cx + col, cy + row, colors[cur]);
    }
  }
}

static void hidePiece() {
  for (byte row = 0; row < 4; row++) {
    for (byte col = 0; col < 4; col++) {
      if (!cellBit(cur, rot, row, col)) continue;
      eraseBlock(cx + col, ghostY + row);
      eraseBlock(cx + col, cy + row);
    }
  }
}

static void drawFrame() {
  tft.drawRect(FX - 3, FY - 3, COLS * CELL + 6, ROWS * CELL + 6, FrameColor);
  tft.drawRect(FX - 1, FY - 1, COLS * CELL + 2, ROWS * CELL + 2, frameInner);
}

static void drawField() {
  for (byte x = 0; x < COLS; x++) {
    for (byte y = 0; y < ROWS; y++) {
      if (field[x][y]) drawBlock(x, y, colors[field[x][y] - 1]); else eraseBlock(x, y);
    }
  }
}

static void drawNext() {
  tft.fillRect(NEXT_X, NEXT_Y, 40, 40, BackgroundColor);
  for (byte row = 0; row < 4; row++) {
    for (byte col = 0; col < 4; col++) {
      if (cellBit(nextPiece, 0, row, col)) bevel(NEXT_X + col * CELL, NEXT_Y + 10 + row * CELL, CELL, colors[nextPiece]);
    }
  }
}

static void drawPanels() {
  tftPrint(ALEFT, "LEVEL", 8, 24, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ALEFT, String(level), 8, 42, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ALEFT, "LINES", 8, 86, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ALEFT, String(lines), 8, 104, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ALEFT, "Turn: move", 8, 160, SecondaryColor, SecondaryColorSmooth, 16);
  tftPrint(ALEFT, "Push: turn", 8, 178, SecondaryColor, SecondaryColorSmooth, 16);
  tftPrint(ALEFT, "BW: drop", 8, 196, SecondaryColor, SecondaryColorSmooth, 16);
  tftPrint(ALEFT, "BAND: pause", 8, 214, SecondaryColor, SecondaryColorSmooth, 16);
  tftPrint(ALEFT, "NEXT", 232, 24, ActiveColor, ActiveColorSmooth, 16);
  tft.drawRoundRect(NEXT_X - 4, NEXT_Y - 4, 48, 48, 4, FrameColor);
  tftPrint(ALEFT, "SCORE", 232, 100, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ALEFT, String(score), 232, 118, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ALEFT, "BEST", 232, 160, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ALEFT, String(tetrisFame.entry[0].score), 232, 178, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ALEFT, "MODE: back", 232, 214, SecondaryColor, SecondaryColorSmooth, 16);
  scoreShown = score;
  levelShown = level;
  linesShown = lines;
  bestShown = tetrisFame.entry[0].score;
}

static void updatePanels() {
  if (score != scoreShown) {
    tftReplace(ALEFT, String(scoreShown), String(score), 232, 118, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 28);
    scoreShown = score;
  }
  if (lines != linesShown) {
    tftReplace(ALEFT, String(linesShown), String(lines), 8, 104, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 28);
    linesShown = lines;
  }
  if (level != levelShown) {
    tftReplace(ALEFT, String(levelShown), String(level), 8, 42, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 28);
    levelShown = level;
  }
  if (tetrisFame.entry[0].score != bestShown) {
    tftReplace(ALEFT, String(bestShown), String(tetrisFame.entry[0].score), 232, 178, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 28);
    bestShown = tetrisFame.entry[0].score;
  }
}

static void redrawAll() {
  tft.fillScreen(BackgroundColor);
  drawFrame();
  drawField();
  drawPanels();
  drawNext();
  showPiece();
}

// ---------------------------------------------------------------- game
static void setInterval() {
  interval = level < 10 ? 800 - 70 * level : 90;
}

// A new piece at the top; false when there is no room: game over
static bool spawn() {
  cur = nextPiece;
  nextPiece = random(7);
  rot = 0;
  cx = 3;
  cy = 0;
  while (cy > -3) {  // the first filled row of the bitmap starts at the top of the field
    bool empty = true;
    for (byte col = 0; col < 4; col++) if (cellBit(cur, 0, -cy, col)) empty = false;
    if (!empty) break;
    cy--;
  }
  drawNext();
  if (!fits(cur, rot, cx, cy)) return false;
  showPiece();
  return true;
}

static void move(int dx) {
  if (!fits(cur, rot, cx + dx, cy)) return;
  hidePiece();
  cx += dx;
  showPiece();
  sfxMove();
}

static void rotate() {
  byte r = (rot + 1) % 4;
  static const int8_t kicks[] = {0, -1, 1, -2, 2};
  for (byte k = 0; k < sizeof(kicks); k++) {
    if (fits(cur, r, cx + kicks[k], cy)) {
      hidePiece();
      rot = r;
      cx += kicks[k];
      showPiece();
      sfxRotate();
      return;
    }
  }
}

// Full rows flash and disappear, the rows above come down
static void clearLines() {
  byte full[4], n = 0;
  for (int y = 0; y < ROWS; y++) {
    bool isFull = true;
    for (byte x = 0; x < COLS; x++) if (!field[x][y]) isFull = false;
    if (isFull) full[n++] = y;
  }
  if (!n) return;
  for (byte f = 0; f < 3; f++) {
    for (byte i = 0; i < n; i++) tft.fillRect(px(0), py(full[i]), COLS * CELL, CELL, f & 1 ? BackgroundColor : White);
    wait(60);
  }
  for (byte i = 0; i < n; i++) {
    for (int y = full[i]; y > 0; y--) {
      for (byte x = 0; x < COLS; x++) field[x][y] = field[x][y - 1];
    }
    for (byte x = 0; x < COLS; x++) field[x][0] = 0;
  }
  drawField();
  static const uint16_t points[] = {0, 40, 100, 300, 1200};
  score = addPoints(score, (uint32_t)points[n] * (level + 1));
  lines += n;
  sfxLines(n);
  if (lines / 10 != level) {
    level = lines / 10;
    setInterval();
    sfxLevel();
  }
  updatePanels();
}

// The piece becomes part of the field; false when the next one has no room
static bool lock() {
  for (byte row = 0; row < 4; row++) {
    for (byte col = 0; col < 4; col++) {
      if (!cellBit(cur, rot, row, col)) continue;
      int fy = cy + row;
      if (fy < 0) return false;  // locked above the field: game over
      field[cx + col][fy] = cur + 1;
    }
  }
  sfxLock();
  clearLines();
  return spawn();
}

static void hardDrop() {
  hidePiece();
  int from = cy;
  cy = landingY();
  score = addPoints(score, 2 * (cy - from));
  showPiece();
  sfxDrop();
  updatePanels();
}

static void newGame() {
  memset(field, 0, sizeof(field));
  score = 0;
  lines = 0;
  level = 0;
  setInterval();
  nextPiece = random(7);
  tft.fillScreen(BackgroundColor);
  drawFrame();
  drawField();
  drawPanels();
  spawn();
  rotary = 0;
}

// Plays until the field is full (true) or MODE is pressed (false)
static bool play() {
  uint32_t next = millis() + interval;
  sound::music(&TUNE_TEFRIS);
  for (;;) {
    sound::update();
    if (rotary) {
      move(rotary < 0 ? 1 : -1);
      rotary = 0;
    }
    if (pressed(knobPin)) rotate();
    if (pressed(bwPin)) {
      hardDrop();
      if (!lock()) return true;
      next = millis() + interval;
    }
    if (pressed(modePin)) return false;
    if (pressed(bandPin)) {
      sfxPause();
      box("PAUSED", "Push BAND or the knob", "to go on");
      while (!pressed(bandPin) && !pressed(knobPin)) {
        sound::update();
        if (pressed(modePin)) return false;
        delay(10);
      }
      redrawAll();
      rotary = 0;
      next = millis() + interval;
    }
    if (millis() >= next) {
      if (fits(cur, rot, cx, cy + 1)) {
        hidePiece();
        cy++;
        showPiece();
      } else if (!lock()) {
        return true;
      }
      next = millis() + interval;  // from now: a line flash must not be caught up on
    }
    delay(2);
  }
}

// The field fills up with grey from the bottom, with falling tones
static void fillUp() {
  sound::music(nullptr);
  PLAY(SND_LOSE, 3);
  for (int y = ROWS - 1; y >= 0; y--) {
    for (byte x = 0; x < COLS; x++) bevel(px(x), py(y), CELL, GreyoutColor);
    wait(30);
  }
}

static bool startScreen() {
  tft.fillScreen(BackgroundColor);
  tft.drawRect(7, 7, 306, 226, FrameColor);
  tft.drawRect(9, 9, 302, 222, frameInner);
  tftPrint(ACENTER, "TEFRIS", 160, 22, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, "HALL OF FAME", 160, 56, SecondaryColor, SecondaryColorSmooth, 16);
  tetrisFame.draw(104, 76, 16);
  sound::music(&TUNE_TEFRIS);
  tftPrint(ACENTER, "Turn: move   Push: rotate   BW: drop", 160, 160, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, "BAND: pause   Knob: start   MODE: back", 160, 178, ActiveColor, ActiveColorSmooth, 16);
  for (byte p = 0; p < 7; p++) {  // the seven pieces in a row
    for (byte row = 0; row < 2; row++) {
      for (byte col = 0; col < 4; col++) {
        if (cellBit(p, 0, row, col)) bevel(24 + p * 40 + col * 8, 204 + row * 8, 8, colors[p]);
      }
    }
  }
  return waitForKnob();
}

static void gameOver() {
  fillUp();
  int rank = tetrisFame.enter(score);
  updatePanels();
  if (rank >= 0) box("GAME OVER", "Score " + String(score) + ", place " + String(rank + 1), "Push the knob to play again");
  else box("GAME OVER", "Score " + String(score), "Push the knob to play again");
}

static void run() {
  ghostColor = tft.alphaBlend(90, White, BackgroundColor);
  if (!startScreen()) return;
  for (;;) {
    sfxStart();
    newGame();
    if (!play()) break;  // MODE during the game
    gameOver();
    if (!waitForKnob()) break;
  }
}

}  // namespace tetris

// ============================================================================ tefman
namespace tefman {

// Maze of 31 x 21 cells of 10 px: walls, pellets, power pellets, the ghost house with its
// door and a tunnel on the middle row. The knob turns left or right relative to the way
// TEFman looks, the turn is taken at the first opening; a push turns him round.
static const byte COLS = 31, ROWS = 21, CELL = 10;
static const int FX = 5, FY = 26;
static const char *const maze[ROWS] = {
  "###############################",
  "#..............#..............#",
  "#.####.######..#..######.####.#",
  "#o####.######..#..######.####o#",
  "#.............................#",
  "#.####.##.####.#.####.##.####.#",
  "#......##.####.#.####.##......#",
  "######.##.............##.######",
  "######.####.........####.######",
  "######.####.###-###.####.######",
  "      .####.#     #.####.      ",
  "######.####.#######.####.######",
  "######.##.............##.######",
  "#......##.####.#.####.##......#",
  "#.####.##.####.#.####.##.####.#",
  "#o####...................####o#",
  "#.####.##.####.#.####.##.####.#",
  "#......##.............##......#",
  "#.####.######.###.######.####.#",
  "#.............................#",
  "###############################"
};
static char grid[ROWS][COLS];

enum { UP, RIGHT, DOWN, LEFT, NONE };
static const int8_t DX[] = {0, 1, 0, -1}, DY[] = {-1, 0, 1, 0};
enum { CHASE, SCATTER, FRIGHT, EYES, HOUSE };
enum { TURN_NONE, TURN_LEFT, TURN_RIGHT };

struct Mover {
  int x, y;    // pixels within the maze
  byte dir;
};
static Mover pac, ghost[4];
static byte ghostMode[4];
static uint32_t ghostLeave[4];   // when a ghost in the house may come out
static byte pacTurn, mouth, lives, level;
static bool pacStopped, fruitOn, powerVisible;
static uint16_t score, pelletsLeft, pelletsEaten;
static uint32_t frightUntil, fruitUntil, phaseStart, tick;
static bool scatter;
static byte ghostsEaten;
static uint16_t scoreShown;
static byte livesShown;

static const uint16_t WALL_COLOR = 0x2B7F, PELLET_COLOR = 0xFEB4, PAC_COLOR = 0xFFE0, DOOR_COLOR = 0xFC18;
static const uint16_t ghostColor[4] = {0xF800, 0xFC1F, 0x07FF, 0xFD20};
static const uint16_t FRIGHT_COLOR = 0x001F;

static const uint8_t MEL_TEFMAN[64] = {70, 82, 77, 74, 82, 77, 74, 202, 71, 83, 78, 75, 83, 78, 75, 203, 70, 82, 77, 74, 82, 77, 74, 202, 75, 76, 77, 0, 77, 78, 79, 0, 79, 80, 81, 0, 82, 210, 210, 0, 77, 0, 74, 0, 70, 198, 198, 0, 79, 81, 82, 84, 86, 84, 82, 81, 82, 210, 210, 210, 0, 0, 0, 0};
static const uint8_t BAS_TEFMAN[64] = {58, 0, 65, 0, 58, 0, 65, 0, 59, 0, 66, 0, 59, 0, 66, 0, 58, 0, 65, 0, 58, 0, 65, 0, 63, 0, 65, 0, 55, 0, 57, 0, 58, 0, 65, 0, 58, 0, 65, 0, 58, 0, 65, 0, 58, 0, 65, 0, 63, 0, 65, 0, 65, 0, 65, 0, 58, 0, 65, 0, 58, 186, 186, 186};
static const Tune TUNE_TEFMAN = {MEL_TEFMAN, BAS_TEFMAN, 64, 140};
static const Seg SND_POWER[] = {{30, 600, 800, 0}, {30, 800, 1000, 0}, {50, 1000, 1200, 600}};
static const Seg SND_GHOST[] = {{50, 1200, 1600, 0}, {70, 1600, 2000, 800}};
static const Seg SND_FRUIT[] = {{40, 1500, 1800, 0}, {60, 1800, 1800, 900}};
static const Seg SND_DEATH[] = {{500, 600, 120, 0}, {250, 100, 100, 0}};
static const Seg SND_INTRO[] = {{60, 523, 523, 0}, {60, 659, 659, 0}, {60, 784, 784, 0}, {60, 1047, 1047, 523}, {150, 784, 784, 392}};
static void sfxWaka(bool a)  { blip(14, a ? 420 : 300, a ? 300 : 420, 0); }
static void sfxPower()       { PLAY(SND_POWER, 2); }
static void sfxGhost()       { PLAY(SND_GHOST, 2); }
static void sfxFruit()       { PLAY(SND_FRUIT, 2); }
static void sfxDeath()       { PLAY(SND_DEATH, 3); }
static void sfxStart()       { PLAY(SND_INTRO, 3); }
static void sfxLevel()       { PLAY(SND_FANFARE, 3); }

// ---------------------------------------------------------------- maze
static char cellAt(int cx, int cy) {
  if (cy < 0 || cy >= ROWS) return '#';
  cx = (cx + COLS) % COLS;
  return grid[cy][cx];
}

static bool passable(int cx, int cy, bool forGhost) {
  char c = cellAt(cx, cy);
  return c != '#' && (c != '-' || forGhost);
}

static int px(int x) { return FX + x; }
static int py(int y) { return FY + y; }

// Walls as lines between the centres of neighbouring wall cells
static void drawWalls(uint16_t color) {
  for (byte cy = 0; cy < ROWS; cy++) {
    for (byte cx = 0; cx < COLS; cx++) {
      if (grid[cy][cx] != '#') continue;
      int mx = px(cx * CELL + 4), my = py(cy * CELL + 4);
      bool any = false;
      if (cx + 1 < COLS && grid[cy][cx + 1] == '#') { tft.fillRect(mx, my, CELL, 2, color); any = true; }
      if (cy + 1 < ROWS && grid[cy + 1][cx] == '#') { tft.fillRect(mx, my, 2, CELL, color); any = true; }
      if (cx && grid[cy][cx - 1] == '#') any = true;
      if (cy && grid[cy - 1][cx] == '#') any = true;
      if (!any) tft.fillRect(mx, my, 2, 2, color);
    }
  }
}

static void drawCell(byte cx, byte cy) {
  if (grid[cy][cx] == '#') return;  // the wall lines stay, see restoreRect()
  int x0 = px(cx * CELL), y0 = py(cy * CELL);
  tft.fillRect(x0, y0, CELL, CELL, BackgroundColor);
  switch (grid[cy][cx]) {
    case '.': tft.fillRect(x0 + 4, y0 + 4, 2, 2, PELLET_COLOR); break;
    case 'o': if (powerVisible) tft.fillCircle(x0 + 4, y0 + 4, 3, PELLET_COLOR); break;
    case '-': tft.fillRect(x0, y0 + 4, CELL, 2, DOOR_COLOR); break;
  }
}

static void drawFruit() {
  int x0 = px(15 * CELL), y0 = py(12 * CELL);
  tft.fillCircle(x0 + 3, y0 + 6, 3, 0xF800);
  tft.fillCircle(x0 + 7, y0 + 5, 3, 0xF800);
  tft.drawLine(x0 + 3, y0 + 3, x0 + 6, y0, 0x07E0);
  tft.drawLine(x0 + 7, y0 + 2, x0 + 6, y0, 0x07E0);
}

// Puts the maze back under a rectangle in maze pixels: background, then the pellets and
// the door of the cells it touches. The wall lines sit 4 px inside their cells, so the
// sprites never touch them; a popup does, and gets the walls redrawn.
static void restoreRect(int x, int y, int w, int h, bool walls) {
  tft.fillRect(px(x), py(y), w, h, BackgroundColor);
  int c0 = x < 0 ? -1 : x / CELL, c1 = (x + w - 1) / CELL, r0 = max(0, y / CELL), r1 = min((int)ROWS - 1, (y + h - 1) / CELL);
  for (int cy = r0; cy <= r1; cy++) {
    for (int cx = c0; cx <= c1; cx++) {
      if (cx < 0 || cx >= COLS) continue;  // the tunnel ends
      drawCell(cx, cy);
      if (fruitOn && cx == 15 && cy == 12) drawFruit();
    }
  }
  if (walls) drawWalls(WALL_COLOR);
}

// Under a sprite at pixel x, y: a ghost reaches 2 px above its cell, 1 px elsewhere
static void restoreArea(int x, int y) {
  restoreRect(x - 1, y - 2, 12, 13, false);
}

static void drawPac() {
  int cx = px(pac.x + 4), cy = py(pac.y + 4);
  tft.fillCircle(cx, cy, 5, PAC_COLOR);
  if (mouth == 0 || pacStopped) return;
  int k = mouth == 1 ? 2 : 5;
  switch (pac.dir) {
    case RIGHT: tft.fillTriangle(cx, cy, cx + 7, cy - k, cx + 7, cy + k, BackgroundColor); break;
    case LEFT:  tft.fillTriangle(cx, cy, cx - 7, cy - k, cx - 7, cy + k, BackgroundColor); break;
    case UP:    tft.fillTriangle(cx, cy, cx - k, cy - 7, cx + k, cy - 7, BackgroundColor); break;
    case DOWN:  tft.fillTriangle(cx, cy, cx - k, cy + 7, cx + k, cy + 7, BackgroundColor); break;
  }
}

static void drawGhost(byte g) {
  int cx = px(ghost[g].x + 4), cy = py(ghost[g].y + 4);
  byte mode = ghostMode[g];
  if (mode != EYES) {
    uint16_t color = ghostColor[g];
    if (mode == FRIGHT) color = (frightUntil - millis() < 2000 && (millis() / 250) & 1) ? White : FRIGHT_COLOR;
    tft.fillCircle(cx, cy - 1, 5, color);
    tft.fillRect(cx - 5, cy - 1, 11, 6, color);
    tft.fillRect(cx - 3, cy + 4, 2, 1, BackgroundColor);  // the wavy skirt
    tft.fillRect(cx + 1, cy + 4, 2, 1, BackgroundColor);
    if (mode == FRIGHT) {
      tft.fillRect(cx - 3, cy - 2, 2, 2, PELLET_COLOR);
      tft.fillRect(cx + 1, cy - 2, 2, 2, PELLET_COLOR);
      return;
    }
  }
  tft.fillRect(cx - 4, cy - 3, 3, 3, White);  // the eyes look where the ghost goes
  tft.fillRect(cx + 1, cy - 3, 3, 3, White);
  int dx = DX[ghost[g].dir], dy = DY[ghost[g].dir];
  tft.drawPixel(cx - 3 + dx, cy - 2 + dy, 0x001F);
  tft.drawPixel(cx + 2 + dx, cy - 2 + dy, 0x001F);
}

static void drawStatus() {
  tft.fillRect(0, 0, 320, FY - 2, BackgroundColor);
  tftPrint(ALEFT, "SCORE " + String(score), 6, 4, PrimaryColor, PrimaryColorSmooth, 16);
  for (byte i = 0; i < lives; i++) tft.fillCircle(170 + i * 14, 12, 5, PAC_COLOR);
  tftPrint(ARIGHT, "LEVEL " + String(level), 314, 4, SecondaryColor, SecondaryColorSmooth, 16);
  scoreShown = score;
  livesShown = lives;
}

static void updateStatus() {
  if (score != scoreShown) {
    tftReplace(ALEFT, "SCORE " + String(scoreShown), "SCORE " + String(score), 6, 4, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
    scoreShown = score;
  }
  if (lives != livesShown) {
    tft.fillRect(160, 2, 80, 20, BackgroundColor);
    for (byte i = 0; i < lives; i++) tft.fillCircle(170 + i * 14, 12, 5, PAC_COLOR);
    livesShown = lives;
  }
}

static void redrawAll() {
  tft.fillScreen(BackgroundColor);
  drawWalls(WALL_COLOR);
  for (byte cy = 0; cy < ROWS; cy++) {
    for (byte cx = 0; cx < COLS; cx++) if (grid[cy][cx] == '.' || grid[cy][cx] == 'o' || grid[cy][cx] == '-') drawCell(cx, cy);
  }
  if (fruitOn) drawFruit();
  drawStatus();
  drawPac();
  for (byte g = 0; g < 4; g++) drawGhost(g);
}

// ---------------------------------------------------------------- movers
static bool aligned(const Mover &m) {
  return m.x % CELL == 0 && m.y % CELL == 0;
}

static void moveBy(Mover &m, byte dir, int step) {
  m.x += DX[dir] * step;
  m.y += DY[dir] * step;
  if (m.x < -CELL / 2) m.x += COLS * CELL;        // the tunnel
  if (m.x >= COLS * CELL - CELL / 2) m.x -= COLS * CELL;
}

static void placeMovers() {
  pac.x = 15 * CELL;
  pac.y = 15 * CELL;
  pac.dir = LEFT;
  pacTurn = TURN_NONE;
  pacStopped = false;
  mouth = 0;
  ghost[0].x = 15 * CELL; ghost[0].y = 8 * CELL; ghost[0].dir = LEFT; ghostMode[0] = CHASE;
  for (byte g = 1; g < 4; g++) {
    ghost[g].x = (11 + g * 2) * CELL;
    ghost[g].y = 10 * CELL;
    ghost[g].dir = UP;
    ghostMode[g] = HOUSE;
    ghostLeave[g] = millis() + 2000 + (g - 1) * 3500;
  }
  frightUntil = 0;
  phaseStart = millis();
  scatter = false;
}

// Target cell of a ghost, the character of each one
static void ghostTarget(byte g, int &tx, int &ty) {
  int pcx = (pac.x + 5) / CELL, pcy = (pac.y + 5) / CELL;
  byte mode = ghostMode[g];
  if (mode == EYES || mode == HOUSE) { tx = 15; ty = mode == EYES ? 10 : 8; return; }
  if (scatter) {
    static const int8_t cornerX[] = {29, 1, 29, 1}, cornerY[] = {1, 1, 19, 19};
    tx = cornerX[g]; ty = cornerY[g];
    return;
  }
  switch (g) {
    case 0: tx = pcx; ty = pcy; break;                                                   // straight at him
    case 1: tx = pcx + 4 * DX[pac.dir]; ty = pcy + 4 * DY[pac.dir]; break;             // ahead of him
    case 2: tx = pcx + random(-3, 4); ty = pcy + random(-3, 4); break;                 // roughly at him
    default:                                                                            // shy: keeps away when close
      if (abs(pcx - ghost[g].x / CELL) + abs(pcy - ghost[g].y / CELL) > 8) { tx = pcx; ty = pcy; } else { tx = 1; ty = 19; }
  }
}

static void steerGhost(byte g) {
  Mover &m = ghost[g];
  int cx = m.x / CELL, cy = m.y / CELL;
  byte mode = ghostMode[g];
  bool door = mode == EYES || mode == HOUSE;
  if (mode == EYES && cx == 15 && cy == 10) { ghostMode[g] = HOUSE; ghostLeave[g] = millis() + 1500; mode = HOUSE; }
  if (mode == HOUSE && cx == 15 && cy == 8) { ghostMode[g] = scatter ? SCATTER : CHASE; mode = ghostMode[g]; m.dir = random(2) ? LEFT : RIGHT; door = false; }
  int tx, ty;
  ghostTarget(g, tx, ty);
  byte back = (m.dir + 2) % 4;
  long bestDist = -1;
  byte bestDir = NONE;
  byte options = 0;
  for (byte d = 0; d < 4; d++) {
    if (d == back) continue;
    if (!passable(cx + DX[d], cy + DY[d], door)) continue;
    options++;
    long dx = cx + DX[d] - tx, dy = cy + DY[d] - ty;
    long dist = dx * dx + dy * dy;
    if (mode == FRIGHT) dist = random(1000);
    if (bestDir == NONE || dist < bestDist) { bestDist = dist; bestDir = d; }
  }
  if (!options) bestDir = back;
  m.dir = bestDir;
}

static void ghostStep(byte g) {
  Mover &m = ghost[g];
  byte mode = ghostMode[g];
  if (mode == HOUSE && millis() < ghostLeave[g]) {  // waiting in the house, facing the door
    m.dir = UP;
    return;
  }
  byte steps = mode == EYES ? 2 : 1;
  if (mode == FRIGHT && (tick & 1)) return;
  if (mode != FRIGHT && mode != EYES && level < 3 && tick % (level == 1 ? 8 : 12) == 0) return;
  for (byte s = 0; s < steps; s++) {
    if (aligned(m)) steerGhost(g);
    moveBy(m, m.dir, 2);
  }
}

static void pacStep() {
  if (aligned(pac)) {
    int cx = pac.x / CELL, cy = pac.y / CELL;
    if (pacTurn != TURN_NONE) {
      byte nd = pacTurn == TURN_LEFT ? (pac.dir + 3) % 4 : (pac.dir + 1) % 4;
      if (passable(cx + DX[nd], cy + DY[nd], false)) {
        pac.dir = nd;
        pacTurn = TURN_NONE;
      }
    }
    pacStopped = !passable(cx + DX[pac.dir], cy + DY[pac.dir], false);
    char c = grid[cy][cx];
    if (c == '.' || c == 'o') {
      grid[cy][cx] = ' ';
      pelletsLeft--;
      pelletsEaten++;
      score = addPoints(score, c == 'o' ? 50 : 10);
      if (c == 'o') {
        frightUntil = millis() + max(2000, 7000 - 500 * level);
        ghostsEaten = 0;
        for (byte g = 0; g < 4; g++) {
          if (ghostMode[g] == CHASE || ghostMode[g] == SCATTER) {
            ghostMode[g] = FRIGHT;
            ghost[g].dir = (ghost[g].dir + 2) % 4;
          }
        }
        sfxPower();
      } else {
        sfxWaka(pelletsEaten & 1);
      }
      if (!fruitOn && (pelletsEaten == 70 || pelletsEaten == 170)) {
        fruitOn = true;
        fruitUntil = millis() + 9000;
        drawFruit();
      }
    }
  }
  if (!pacStopped) {
    moveBy(pac, pac.dir, 2);
    mouth = (mouth + 1) % 3;
  }
}

// ---------------------------------------------------------------- game
static void loadLevel() {
  pelletsLeft = 0;
  for (byte cy = 0; cy < ROWS; cy++) {
    for (byte cx = 0; cx < COLS; cx++) {
      grid[cy][cx] = maze[cy][cx];
      if (grid[cy][cx] == '.' || grid[cy][cx] == 'o') pelletsLeft++;
    }
  }
  grid[15][15] = ' ';  // where he starts
  pelletsLeft--;
  pelletsEaten = 0;
  fruitOn = false;
  powerVisible = true;
}

// The points for a ghost or the fruit, shown a moment where it was
static void showScoreAt(int x, int y, uint16_t points) {
  tftPrint(ACENTER, String(points), px(x + 5), py(y - 4), White, tft.alphaBlend(128, White, BackgroundColor), 16);
  wait(500);
  restoreRect(x - 18, y - 6, 46, 22, true);
}

static void die() {
  sfxDeath();
  int cx = px(pac.x + 4), cy = py(pac.y + 4);
  for (int r = 5; r >= 0; r--) {
    tft.fillCircle(cx, cy, 5, BackgroundColor);
    if (r) tft.fillCircle(cx, cy, r, PAC_COLOR);
    wait(90);
  }
  wait(300);
  lives--;
  updateStatus();
}

// One life; returns 0 when caught, 1 when the maze is empty, 2 for MODE
static byte play() {
  placeMovers();
  redrawAll();
  tick = 0;
  uint32_t next = millis();
  rotary = 0;
  for (;;) {
    sound::update();
    if (rotary) {
      pacTurn = rotary < 0 ? TURN_RIGHT : TURN_LEFT;
      rotary = 0;
    }
    if (pressed(knobPin)) {  // turns round at once
      pac.dir = (pac.dir + 2) % 4;
      pacTurn = TURN_NONE;
      pacStopped = false;
    }
    if (pressed(modePin)) return 2;
    if (pressed(bandPin)) {
      PLAY(SND_PAUSE, 3);
      uint32_t pausedAt = millis();
      box("PAUSED", "Push BAND or the knob", "to go on");
      while (!pressed(bandPin) && !pressed(knobPin)) {
        sound::update();
        if (pressed(modePin)) return 2;
        delay(10);
      }
      uint32_t paused = millis() - pausedAt;  // the clocks of the game stood still meanwhile
      if (frightUntil) frightUntil += paused;
      if (fruitOn) fruitUntil += paused;
      phaseStart += paused;
      for (byte g = 0; g < 4; g++) ghostLeave[g] += paused;
      redrawAll();
      rotary = 0;
      next = millis();
    }
    if (millis() < next) {
      delay(1);
      continue;
    }
    next = millis() + 30;  // from now: a popup or a sound must not be caught up on
    tick++;

    // Timed things: the fright, the fruit, the scatter and chase phases, blinking pellets
    if (frightUntil && millis() >= frightUntil) {
      frightUntil = 0;
      for (byte g = 0; g < 4; g++) if (ghostMode[g] == FRIGHT) ghostMode[g] = scatter ? SCATTER : CHASE;
    }
    if (fruitOn && millis() >= fruitUntil) {
      fruitOn = false;
      drawCell(15, 12);
    }
    if (millis() - phaseStart > (scatter ? 7000UL : 20000UL)) {
      scatter = !scatter;
      phaseStart = millis();
      for (byte g = 0; g < 4; g++) {
        if (ghostMode[g] == CHASE || ghostMode[g] == SCATTER) {
          ghostMode[g] = scatter ? SCATTER : CHASE;
          ghost[g].dir = (ghost[g].dir + 2) % 4;
        }
      }
    }
    if (tick % 10 == 0) {
      powerVisible = !powerVisible;
      for (byte cy = 0; cy < ROWS; cy++) for (byte cx = 0; cx < COLS; cx++) if (grid[cy][cx] == 'o') drawCell(cx, cy);
    }

    // Move everything: wipe, step, redraw
    int oldPx = pac.x, oldPy = pac.y;
    int oldGx[4], oldGy[4];
    for (byte g = 0; g < 4; g++) { oldGx[g] = ghost[g].x; oldGy[g] = ghost[g].y; }
    pacStep();
    for (byte g = 0; g < 4; g++) ghostStep(g);
    restoreArea(oldPx, oldPy);
    for (byte g = 0; g < 4; g++) restoreArea(oldGx[g], oldGy[g]);

    // Fruit and ghosts
    if (fruitOn && abs(pac.x - 15 * CELL) < 6 && abs(pac.y - 12 * CELL) < 6) {
      static const uint16_t fruitPoints[] = {100, 300, 500, 700};
      uint16_t points = fruitPoints[min(level - 1, 3)];
      score = addPoints(score, points);
      fruitOn = false;
      sfxFruit();
      drawCell(15, 12);
      showScoreAt(15 * CELL, 12 * CELL, points);
      next = millis();
    }
    for (byte g = 0; g < 4; g++) {
      if (abs(pac.x - ghost[g].x) >= 7 || abs(pac.y - ghost[g].y) >= 7) continue;
      if (ghostMode[g] == FRIGHT) {
        uint16_t points = 200 << ghostsEaten;
        if (ghostsEaten < 3) ghostsEaten++;
        score = addPoints(score, points);
        ghostMode[g] = EYES;
        sfxGhost();
        showScoreAt(ghost[g].x, ghost[g].y, points);
        next = millis();
      } else if (ghostMode[g] != EYES && ghostMode[g] != HOUSE) {
        for (byte h = 0; h < 4; h++) if (h != g) restoreArea(ghost[h].x, ghost[h].y);
        drawPac();
        die();
        return 0;
      }
    }
    drawPac();
    for (byte g = 0; g < 4; g++) drawGhost(g);
    updateStatus();
    if (!pelletsLeft) return 1;
  }
}

static void levelClear() {
  sfxLevel();
  for (byte n = 0; n < 3; n++) {
    drawWalls(White);
    wait(150);
    drawWalls(WALL_COLOR);
    wait(150);
  }
}

static bool startScreen() {
  tft.fillScreen(BackgroundColor);
  tft.drawRect(7, 7, 306, 226, WALL_COLOR);
  tft.drawRect(9, 9, 302, 222, frameInner);
  tftPrint(ACENTER, "TEFMAN", 160, 22, PAC_COLOR, smoothOf(PAC_COLOR), 28);
  tftPrint(ACENTER, "HALL OF FAME", 160, 56, SecondaryColor, SecondaryColorSmooth, 16);
  tefmanFame.draw(104, 76, 16);
  tftPrint(ACENTER, "Turn: left or right   Push: turn round", 160, 160, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, "BAND: pause   Knob: start   MODE: back", 160, 178, ActiveColor, ActiveColorSmooth, 16);
  // A parade along the bottom
  pac.x = 60; pac.y = 180; pac.dir = RIGHT; mouth = 2; pacStopped = false;
  drawPac();
  for (byte g = 0; g < 4; g++) {
    ghost[g].x = 90 + g * 20; ghost[g].y = 180; ghost[g].dir = RIGHT; ghostMode[g] = CHASE;
    drawGhost(g);
  }
  for (byte i = 0; i < 6; i++) tft.fillRect(px(190 + i * 12), py(184), 2, 2, PELLET_COLOR);
  sound::music(&TUNE_TEFMAN);
  return waitForKnob();
}

static void run() {
  if (!startScreen()) return;
  for (;;) {
    score = 0;
    lives = 3;
    level = 1;
    loadLevel();
    sound::music(nullptr);  // in the maze only the sounds of the game are heard
    sfxStart();
    bool leave = false;
    for (;;) {
      byte result = play();
      if (result == 2) { leave = true; break; }
      if (result == 1) {
        levelClear();
        level++;
        loadLevel();
        continue;
      }
      if (!lives) break;
    }
    if (leave) break;
    sound::music(&TUNE_TEFMAN);
    int rank = tefmanFame.enter(score);
    if (rank >= 0) box("GAME OVER", "Score " + String(score) + ", place " + String(rank + 1), "Push the knob to play again");
    else box("GAME OVER", "Score " + String(score), "Push the knob to play again");
    if (!waitForKnob()) break;
  }
}

}  // namespace tefman

// ============================================================================ invaders
namespace invaders {

// Eleven by five invaders march across the screen above four shields; the cannon at the
// bottom follows the knob, a push fires. Sprites are 12 x 8 bits, pushed through a small
// sprite buffer so a whole step of the formation stays quick.
static const byte INV_COLS = 11, INV_ROWS = 5, SW = 12, SH = 8;
static const int COL_PITCH = 16, ROW_PITCH = 14;
static const int CANNON_Y = 222, SHIELD_Y = 190, TOP = 22;
static const byte MAX_SHOTS = 3;

static const uint16_t sprites[3][2][SH] = {
  {{0x060, 0x0F0, 0x1F8, 0x36C, 0x3FC, 0x090, 0x168, 0x294}, {0x060, 0x0F0, 0x1F8, 0x36C, 0x3FC, 0x168, 0x204, 0x108}},  // squid
  {{0x204, 0x108, 0x3FC, 0x6F6, 0xFFF, 0xBFD, 0xA05, 0x090}, {0x204, 0x108, 0x3FC, 0x6F6, 0xFFF, 0x3FC, 0x402, 0x801}},  // crab
  {{0x0F0, 0x7FE, 0xFFF, 0xE67, 0xFFF, 0x39C, 0x666, 0x30C}, {0x0F0, 0x7FE, 0xFFF, 0xE67, 0xFFF, 0x198, 0x36C, 0xC03}}   // octopus
};
static const uint16_t cannonSprite[SH] = {0x060, 0x0F0, 0x0F0, 0x7FE, 0xFFF, 0xFFF, 0xFFF, 0xFFF};
static const uint16_t burstSprite[SH] = {0x488, 0x251, 0x102, 0x804, 0x102, 0x251, 0x488, 0x000};
static const uint16_t shieldShape[8] = {0x1FC, 0x3FE, 0x7FF, 0x7FF, 0x7FF, 0x7FF, 0x78F, 0x707};
static const uint16_t invColor[3] = {0x07FF, 0xFFE0, 0x07E0}, CANNON_COLOR = 0x07E0, SHIELD_COLOR = 0x07E0, UFO_COLOR = 0xF81F;

static TFT_eSprite spr = TFT_eSprite(&tft);
static bool alive[INV_ROWS][INV_COLS];
static int formX, formY, formDir;
static byte frame, aliveCount, level, lives;
static uint32_t stepAt, stepInterval, shotAt, ufoAt, ufoSoundAt, burstUntil;
static int cannonX, shotX, shotY, burstX, burstY, burstW, burstH;
static bool shotOn;
static struct { int x, y; bool on; } bombs[MAX_SHOTS];
static int ufoX, ufoDir;
static bool ufoOn;
static uint16_t shields[4][8];
static uint16_t score, scoreShown;
static byte livesShown, bass;

static const uint8_t MEL_INVADERS[64] = {74, 0, 74, 0, 77, 0, 74, 0, 69, 197, 197, 197, 0, 0, 0, 0, 74, 0, 74, 0, 77, 0, 79, 0, 81, 209, 209, 209, 0, 0, 0, 0, 82, 0, 81, 0, 79, 0, 77, 0, 76, 204, 204, 204, 73, 201, 201, 0, 74, 0, 77, 0, 81, 0, 86, 0, 85, 213, 86, 214, 214, 214, 0, 0};
static const uint8_t BAS_INVADERS[64] = {62, 190, 0, 62, 0, 57, 185, 0, 62, 190, 0, 62, 0, 57, 185, 0, 62, 190, 0, 62, 0, 57, 185, 0, 53, 181, 0, 53, 0, 57, 185, 0, 58, 186, 0, 58, 0, 57, 185, 0, 57, 185, 0, 57, 0, 57, 185, 0, 62, 190, 0, 62, 0, 65, 193, 0, 57, 185, 0, 57, 0, 62, 190, 0};
static const Tune TUNE_INVADERS = {MEL_INVADERS, BAS_INVADERS, 64, 160};
static const Seg SND_SHOT[] = {{20, 1800, 1200, 0}, {15, 1200, 600, 0}};
static const Seg SND_KILL[] = {{30, 700, 400, 0}, {30, 400, 200, 0}};
static const Seg SND_UFO[] = {{70, 800, 1200, 0}, {70, 1200, 800, 0}};
static const Seg SND_UFO_HIT[] = {{40, 1500, 1900, 0}, {40, 1900, 2300, 0}, {90, 2300, 2300, 1150}};
static const Seg SND_DEATH[] = {{500, 500, 100, 0}, {200, 80, 80, 0}};
static void sfxShot()    { PLAY(SND_SHOT, 1); }
static void sfxKill()    { PLAY(SND_KILL, 1); }
static void sfxUfo()     { if (!sound::seq) PLAY(SND_UFO, 0); }
static void sfxUfoHit()  { PLAY(SND_UFO_HIT, 2); }
static void sfxDeath()   { PLAY(SND_DEATH, 3); }
static void sfxLevel()   { PLAY(SND_FANFARE, 3); }
static void sfxStart()   { PLAY(SND_START, 3); }

// ---------------------------------------------------------------- drawing
static void drawSprite(int x, int y, const uint16_t *rows, uint16_t color) {
  spr.fillSprite(BackgroundColor);
  for (byte r = 0; r < SH; r++) {
    for (byte c = 0; c < SW; c++) if ((rows[r] >> (SW - 1 - c)) & 1) spr.drawPixel(c, r, color);
  }
  spr.pushSprite(x, y);
}

static void eraseSprite(int x, int y) {
  tft.fillRect(x, y, SW, SH, BackgroundColor);
}

static int invX(byte c) { return formX + c * COL_PITCH; }
static int invY(byte r) { return formY + r * ROW_PITCH; }
static byte invType(byte r) { return r == 0 ? 0 : r < 3 ? 1 : 2; }

static void drawInvaders() {
  for (byte r = 0; r < INV_ROWS; r++) {
    for (byte c = 0; c < INV_COLS; c++) if (alive[r][c]) drawSprite(invX(c), invY(r), sprites[invType(r)][frame], invColor[invType(r)]);
  }
}

static void drawShieldBlock(byte s, byte r, byte c) {
  int x = 44 + s * 72 + c * 2, y = SHIELD_Y + r * 2;
  tft.fillRect(x, y, 2, 2, (shields[s][r] >> (10 - c)) & 1 ? SHIELD_COLOR : BackgroundColor);
}

static void drawShields() {
  for (byte s = 0; s < 4; s++) for (byte r = 0; r < 8; r++) for (byte c = 0; c < 11; c++) drawShieldBlock(s, r, c);
}

static void drawCannon() {
  drawSprite(cannonX, CANNON_Y, cannonSprite, CANNON_COLOR);
}

static void drawUfoAt(int x, int y) {
  tft.fillRoundRect(x, y + 2, 16, 5, 2, UFO_COLOR);
  tft.fillRoundRect(x + 4, y, 8, 4, 2, UFO_COLOR);
  tft.drawPixel(x + 3, y + 4, BackgroundColor);
  tft.drawPixel(x + 8, y + 4, BackgroundColor);
  tft.drawPixel(x + 13, y + 4, BackgroundColor);
}

static void drawUfo(bool on) {
  if (on) drawUfoAt(ufoX, TOP); else tft.fillRect(ufoX, TOP, 16, 7, BackgroundColor);
}

static void drawStatus() {
  tft.fillRect(0, 0, 320, 20, BackgroundColor);
  tftPrint(ALEFT, "SCORE " + String(score), 6, 2, PrimaryColor, PrimaryColorSmooth, 16);
  for (byte i = 0; i < lives; i++) drawSprite(160 + i * 16, 6, cannonSprite, CANNON_COLOR);
  tftPrint(ARIGHT, "LEVEL " + String(level), 314, 2, SecondaryColor, SecondaryColorSmooth, 16);
  tft.drawFastHLine(0, 20, 320, FrameColor);
  scoreShown = score;
  livesShown = lives;
}

static void updateStatus() {
  if (score != scoreShown) {
    tftReplace(ALEFT, "SCORE " + String(scoreShown), "SCORE " + String(score), 6, 2, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
    scoreShown = score;
  }
  if (lives != livesShown) {
    tft.fillRect(156, 2, 64, 16, BackgroundColor);
    for (byte i = 0; i < lives; i++) drawSprite(160 + i * 16, 6, cannonSprite, CANNON_COLOR);
    livesShown = lives;
  }
}

static void redrawAll() {
  tft.fillScreen(BackgroundColor);
  drawStatus();
  drawInvaders();
  drawShields();
  drawCannon();
  tft.drawFastHLine(0, 236, 320, FrameColor);
  if (ufoOn) drawUfo(true);
}

// ---------------------------------------------------------------- game
static void setStepInterval() {
  stepInterval = 40 + aliveCount * 12;
}

static void newFormation() {
  for (byte r = 0; r < INV_ROWS; r++) for (byte c = 0; c < INV_COLS; c++) alive[r][c] = true;
  aliveCount = INV_ROWS * INV_COLS;
  formX = 20;
  formY = 36 + min((int)level - 1, 5) * 8;
  formDir = 1;
  frame = 0;
  setStepInterval();
  shotOn = false;
  for (byte i = 0; i < MAX_SHOTS; i++) bombs[i].on = false;
  ufoOn = false;
  burstUntil = 0;
  stepAt = millis() + 500;
  shotAt = millis() + 1500;
  ufoAt = millis() + 15000 + random(10000);
}

static void newShields() {
  for (byte s = 0; s < 4; s++) for (byte r = 0; r < 8; r++) shields[s][r] = shieldShape[r];
}

// A projectile of 2 px wide against the shields, over the h pixel rows it just moved
// through: true when it hit a block, and the shield crumbles a little around it
static bool hitShield(int x, int y, int h) {
  for (byte s = 0; s < 4; s++) {
    int sx = 44 + s * 72;
    if (x + 1 < sx || x >= sx + 22 || y + h <= SHIELD_Y || y >= SHIELD_Y + 16) continue;
    for (int yy = y; yy < y + h; yy++) {
      for (int xx = x; xx <= x + 1; xx++) {
        if (xx < sx || xx >= sx + 22 || yy < SHIELD_Y || yy >= SHIELD_Y + 16) continue;
        byte c = (xx - sx) / 2, r = (yy - SHIELD_Y) / 2;
        if (!((shields[s][r] >> (10 - c)) & 1)) continue;
        for (int dr = -1; dr <= 1; dr++) {
          for (int dc = -1; dc <= 1; dc++) {
            int rr = r + dr, cc = c + dc;
            if (rr < 0 || rr > 7 || cc < 0 || cc > 10 || (dr && dc && random(2))) continue;
            shields[s][rr] &= ~(1 << (10 - cc));
            drawShieldBlock(s, rr, cc);
          }
        }
        return true;
      }
    }
  }
  return false;
}

static void wipeBurst() {
  if (burstUntil) tft.fillRect(burstX, burstY, burstW, burstH, BackgroundColor);
  burstUntil = 0;
}

static void burst(int x, int y) {
  wipeBurst();
  burstX = x;
  burstY = y;
  burstW = SW;
  burstH = SH;
  burstUntil = millis() + 120;
  drawSprite(x, y, burstSprite, White);
}

static void stepInvaders() {
  // The lowest and highest alive columns decide when the formation turns
  int lo = INV_COLS, hi = -1;
  for (byte r = 0; r < INV_ROWS; r++) {
    for (byte c = 0; c < INV_COLS; c++) {
      if (!alive[r][c]) continue;
      if (c < lo) lo = c;
      if (c > hi) hi = c;
    }
  }
  for (byte r = 0; r < INV_ROWS; r++) for (byte c = 0; c < INV_COLS; c++) if (alive[r][c]) eraseSprite(invX(c), invY(r));
  int nextX = formX + formDir * 4;
  if (nextX + lo * COL_PITCH < 4 || nextX + hi * COL_PITCH + SW > 316) {
    formDir = -formDir;
    formY += 8;
  } else {
    formX = nextX;
  }
  frame ^= 1;
  drawInvaders();
  static const uint16_t notes[] = {110, 98, 87, 78};  // the march, the only music of the battle
  if (!sound::seq) blip(aliveCount > 20 ? 30 : 20, notes[bass], notes[bass], 0);
  bass = (bass + 1) & 3;
}

static void fireBomb() {
  byte tries = 0;
  while (tries++ < 10) {
    byte c = random(INV_COLS);
    for (int r = INV_ROWS - 1; r >= 0; r--) {
      if (!alive[r][c]) continue;
      for (byte i = 0; i < MAX_SHOTS; i++) {
        if (bombs[i].on) continue;
        bombs[i].on = true;
        bombs[i].x = invX(c) + 5;
        bombs[i].y = invY(r) + SH;
        return;
      }
      return;
    }
  }
}

static void loseLife() {
  sfxDeath();
  for (byte n = 0; n < 4; n++) {
    drawSprite(cannonX, CANNON_Y, burstSprite, n & 1 ? 0xF800 : White);
    wait(120);
  }
  eraseSprite(cannonX, CANNON_Y);
  lives--;
  updateStatus();
  for (byte i = 0; i < MAX_SHOTS; i++) {
    if (bombs[i].on) tft.fillRect(bombs[i].x, bombs[i].y, 2, 6, BackgroundColor);
    bombs[i].on = false;
  }
  if (shotOn) tft.fillRect(shotX, shotY, 2, 6, BackgroundColor);
  shotOn = false;
  wait(600);
}

// After a pause or a lost life the game clocks start afresh instead of catching up
static void restartClocks() {
  stepAt = millis() + stepInterval;
  shotAt = millis() + 800;
  if (ufoAt < millis()) ufoAt = millis() + 3000;
}

// One wave; 0 = cannon lost (lives left), 1 = wave cleared, 2 = MODE, 3 = invaded
static byte play() {
  cannonX = 154;
  redrawAll();
  restartClocks();
  rotary = 0;
  uint32_t next = millis();
  bool knobWasDown = true;
  for (;;) {
    sound::update();
    if (pressed(modePin)) return 2;
    if (pressed(bandPin)) {
      PLAY(SND_PAUSE, 3);
      box("PAUSED", "Push BAND or the knob", "to go on");
      while (!pressed(bandPin) && !pressed(knobPin)) {
        sound::update();
        if (pressed(modePin)) return 2;
        delay(10);
      }
      redrawAll();
      restartClocks();
      rotary = 0;
      next = millis();
      knobWasDown = true;
    }
    if (millis() < next) {
      delay(1);
      continue;
    }
    next = millis() + 20;

    // The cannon
    if (rotary) {
      int nx = constrain(cannonX + (rotary < 0 ? 6 : -6), 2, 306);
      rotary = 0;
      if (nx != cannonX) {
        eraseSprite(cannonX, CANNON_Y);
        cannonX = nx;
        drawCannon();
      }
    }
    bool knobDown = ReadButton(knobPin) == LOW;
    if (knobDown && !knobWasDown && !shotOn) {
      shotOn = true;
      shotX = cannonX + 5;
      shotY = CANNON_Y - 6;
      sfxShot();
    }
    knobWasDown = knobDown;

    // The shot
    if (shotOn) {
      tft.fillRect(shotX, shotY, 2, 6, BackgroundColor);
      shotY -= 6;
      bool gone = shotY < TOP;
      if (!gone && hitShield(shotX, shotY, 6)) gone = true;
      if (!gone && ufoOn && shotY <= TOP + 7 && shotX >= ufoX - 1 && shotX < ufoX + 17) {
        uint16_t points = 50 * (1 + random(6));
        score = addPoints(score, points);
        drawUfo(false);
        ufoOn = false;
        sfxUfoHit();
        wipeBurst();
        tftPrint(ACENTER, String(points), ufoX + 8, TOP, White, smoothOf(White), 16);
        burstX = ufoX - 8;  // the number goes with the burst wipe
        burstY = TOP;
        burstW = 32;
        burstH = 16;
        burstUntil = millis() + 400;
        gone = true;
      }
      if (!gone) {
        for (byte r = 0; r < INV_ROWS && !gone; r++) {
          for (byte c = 0; c < INV_COLS; c++) {
            if (!alive[r][c]) continue;
            int ix = invX(c), iy = invY(r);
            if (shotX + 1 < ix || shotX > ix + SW - 1 || shotY + 5 < iy || shotY > iy + SH - 1) continue;
            alive[r][c] = false;
            aliveCount--;
            setStepInterval();
            score = addPoints(score, (3 - invType(r)) * 10);
            eraseSprite(ix, iy);
            burst(ix, iy);
            sfxKill();
            gone = true;
            break;
          }
        }
      }
      if (!gone) {
        for (byte i = 0; i < MAX_SHOTS; i++) {  // shot meets bomb: both go
          if (!bombs[i].on || abs(bombs[i].x - shotX) > 2 || abs(bombs[i].y - shotY) > 6) continue;
          tft.fillRect(bombs[i].x, bombs[i].y, 2, 6, BackgroundColor);
          bombs[i].on = false;
          gone = true;
        }
      }
      if (gone) shotOn = false; else tft.fillRect(shotX, shotY, 2, 6, White);
    }

    // The bombs
    for (byte i = 0; i < MAX_SHOTS; i++) {
      if (!bombs[i].on) continue;
      tft.fillRect(bombs[i].x, bombs[i].y, 2, 6, BackgroundColor);
      bombs[i].y += 3;
      bool gone = bombs[i].y > 230 || hitShield(bombs[i].x, bombs[i].y + 3, 3);
      if (!gone && bombs[i].y + 5 >= CANNON_Y && bombs[i].x >= cannonX - 1 && bombs[i].x < cannonX + SW) {
        loseLife();
        return 0;
      }
      if (gone) bombs[i].on = false; else tft.fillRect(bombs[i].x, bombs[i].y, 2, 6, 0xFBE0);
    }
    if (millis() >= shotAt) {
      fireBomb();
      shotAt = millis() + 400 + random(900) - min(level * 60, 300);
    }

    // The formation
    if (millis() >= stepAt) {
      stepInvaders();
      stepAt = millis() + stepInterval;
      for (byte r = 0; r < INV_ROWS; r++) {
        for (byte c = 0; c < INV_COLS; c++) if (alive[r][c] && invY(r) + SH >= SHIELD_Y + 16) return 3;
      }
      if (!aliveCount) return 1;
    }

    // The ufo
    if (ufoOn) {
      if (millis() - ufoSoundAt >= 150) {  // the warble
        sfxUfo();
        ufoSoundAt = millis();
      }
      drawUfo(false);
      ufoX += ufoDir * 2;
      if (ufoX < -16 || ufoX > 320) ufoOn = false; else drawUfo(true);
    } else if (millis() >= ufoAt && aliveCount > 8) {
      ufoOn = true;
      ufoDir = random(2) ? 1 : -1;
      ufoX = ufoDir > 0 ? -16 : 320;
      ufoAt = millis() + 20000 + random(15000);
    }

    if (burstUntil && millis() >= burstUntil) wipeBurst();
    updateStatus();
  }
}

static bool startScreen() {
  tft.fillScreen(BackgroundColor);
  tft.drawRect(7, 7, 306, 226, FrameColor);
  tft.drawRect(9, 9, 302, 222, frameInner);
  tftPrint(ACENTER, "SPACE INVADERS", 160, 22, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, "HALL OF FAME", 160, 56, SecondaryColor, SecondaryColorSmooth, 16);
  invadersFame.draw(104, 76, 16);
  tftPrint(ACENTER, "Turn: move   Push: fire   BAND: pause", 160, 160, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, "Knob: start   MODE: back", 160, 178, ActiveColor, ActiveColorSmooth, 16);
  for (byte t = 0; t < 3; t++) {
    drawSprite(100 + t * 40, 204, sprites[t][0], invColor[t]);
    tftPrint(ALEFT, String((3 - t) * 10), 116 + t * 40, 202, ActiveColor, ActiveColorSmooth, 16);
  }
  drawUfoAt(40, 204);
  tftPrint(ALEFT, "?", 60, 202, ActiveColor, ActiveColorSmooth, 16);
  drawSprite(240, 204, cannonSprite, CANNON_COLOR);
  sound::music(&TUNE_INVADERS);
  return waitForKnob();
}

static void run() {
  spr.setColorDepth(16);
  spr.createSprite(SW, SH);
  if (startScreen()) {
    for (;;) {
      score = 0;
      lives = 3;
      level = 1;
      newShields();
      newFormation();
      sound::music(nullptr);  // the march of the invaders sets the pace, no tune under it
      sfxStart();
      bool leave = false;
      for (;;) {
        byte result = play();
        if (result == 2) { leave = true; break; }
        if (result == 1) {
          sfxLevel();
          wait(800);
          level++;
          newShields();
          newFormation();
        } else if (result == 3) {
          lives = 0;
          updateStatus();
        }
        if (!lives) break;  // after a lost life the wave simply goes on
      }
      if (leave) break;
      sound::music(&TUNE_INVADERS);
      int rank = invadersFame.enter(score);
      if (rank >= 0) box("GAME OVER", "Score " + String(score) + ", place " + String(rank + 1), "Push the knob to play again");
      else box("GAME OVER", "Score " + String(score), "Push the knob to play again");
      if (!waitForKnob()) break;
    }
  }
  spr.deleteSprite();
}

}  // namespace invaders

// ============================================================================ tefbros
namespace tefbros {

// TEF Brothers: a platform game along the bands. The technician runs over rooftops and
// girders, collects signal, stomps the QRM and reaches the transmitter mast at the end of
// every band; the higher he touches the mast, the bigger the bonus. One click of the knob
// starts him running, a click against his direction stops him, the next click turns him.
// A push jumps, held longer for a higher jump. The levels are text maps of 14 rows of
// 16 px tiles, drawn in bands of 32 lines through a sprite while the view scrolls.
static const byte ROWS = 14, TILE = 16, LEVELS = 5, MAX_ENEMIES = 12, MAX_COLS = 128;
static const int HUD = 16, VIEW_W = 320, VIEW_H = ROWS * TILE, BAND_H = 32;
static const int RUN = 3;                  // px per frame
static const int JUMP = -22, GRAVITY = 2;  // quarter px per frame
static const int MAX_FALL = 24;

// Legend of the maps: # ground  = girder  ? bonus box (X once used)  o signal  ^ static
// (deadly)  | mast  A mast top  F finish mast  E walker (QRM)  S spark  P start
struct Band { const char *name; const char *const *rows; byte width; };

static const char *const map1[ROWS] = {
  "                                                                                                ",
  "                                                                                            F   ",
  "                                                                                            F   ",
  "                                                                                      A     F   ",
  "                                                                                      |     F   ",
  "                                                        oooo                          |     F   ",
  "                          ooooo                         ====                          |     F   ",
  "        oooo              =====                                               ooooo   |     F   ",
  "        ====          ?           ===     S     ??          oooo        S     =====   |     F   ",
  "                                                    ooo     ####                      |     F   ",
  "  P       E                   E     ^^         E            ####  E               E   |     F   ",
  "###############   #######################   ###########################   ######################",
  "###############   #######################   ###########################   ######################",
  "###############   #######################   ###########################   ######################"
};

static const char *const map2[ROWS] = {
  "                                                                                                        ",
  "                                                                                                    F   ",
  "                                                                                               A    F   ",
  "                                                                                               |    F   ",
  "                                                                                               |    F   ",
  "                         S                                                 ooo                 |    F   ",
  "            ooo                 oooo                 oooo                  ===                 |    F   ",
  "      ooo   ===                 ====    ooo          ====     ooo     ===               oooo   |    F   ",
  "      ===         ?     ===           ??###    ==             ===             ?         ====   |    F   ",
  "                                        ###        E   E^^^                       S            |    F   ",
  "  P    E         E            E     E   ###      ############       E        E            E    | E  F   ",
  "###########   #########    ###################   ############    ################   ####################",
  "###########   #########    ###################   ############    ################   ####################",
  "###########   #########    ###################   ############    ################   ####################"
};

static const char *const map3[ROWS] = {
  "                                                                                                                ",
  "                                                                                                        A   F   ",
  "                                                                                                        |   F   ",
  "                                                                                                        |   F   ",
  "                                                                                                        |   F   ",
  "         ooo                      S                                      S                              |   F   ",
  "         ===                            ooo                 ooo   ooo               oooo          ooo   |   F   ",
  "     ooo     ooo             ooo        ===                 ###   ===               ====          ===   |   F   ",
  "     ===     ===    ==  ??   ### ===        ooo    ===      ###         ===   ? ?          ===          |   F   ",
  "                             ###            ###          == ###                                         |   F   ",
  "  P     E           E     E  ###      E     ### E       E   ###  E  E         E       ^^E        E     E|   F   ",
  "#############   ################    ###############   #################    ################   ##################",
  "#############   ################    ###############   #################    ################   ##################",
  "#############   ################    ###############   #################    ################   ##################"
};

static const char *const map4[ROWS] = {
  "                                                                                                                    ",
  "                                                                                                                F   ",
  "       A                                                                                      A                 F   ",
  "       |                                        A                                             |                 F   ",
  "       |                                        |                                             |   S             F   ",
  "       |                   S                    |            S                 S              |                 F   ",
  "       |  ooo       ooo             ooo     oo  |                 ooo               ooo       |                 F   ",
  "     ooo  ===       ===                     ==  |   ooo           ===               ===    ooo|  ===   ooo      F   ",
  "     ===        ?         ===       ### ?       |           ===       ??      ===          ===|        === ?    F   ",
  "                               ooo  ###         |   ###                                       |                 F   ",
  "  P   E        E   E  ^^         E  ###  E      |EE ### ^^       E       E^^          E ^^    |E         E      F   ",
  "##########   ############    ##############   #############    ##############    ################   ################",
  "##########   ############    ##############   #############    ##############    ################   ################",
  "##########   ############    ##############   #############    ##############    ################   ################"
};

static const char *const map5[ROWS] = {
  "                                                                                                                        ",
  "                                                                                                                    F   ",
  "      A                                                     A                                                       F   ",
  "      |                                                     |                                      A                F   ",
  "      |                S                                    |                                      |                F   ",
  "      |                                 S                ooo|       S                 S            |                F   ",
  "      |               oo    ooo             ooo  ooo     ===|                 ooo                  |        ooo     F   ",
  "      |   oo          ==    ===             ===  ===        |                 ===                  | ooo    ===     F   ",
  "      |   ==   ?                       ===                  | ==   ===     ?         ==       ?    | ===            F   ",
  "      |                       ??             E            ? |                                      |          ?     F   ",
  "  P  E|         E          E     ^^E      #######      E    ^^  E        E      ^^E        E    ^^ |      E     ^^E F   ",
  "#########    ########    ##############   #######    ##############    ##############    ############   ################",
  "#########    ########    ##############   #######    ##############    ##############    ############   ################",
  "#########    ########    ##############   #######    ##############    ##############    ############   ################"
};

static const uint16_t HERO[3][16] = {
  {0x0FF0, 0x1FF8, 0x3FFC, 0x17E8, 0x1668, 0x17E8, 0x0F70, 0x0FF0, 0x1BD8, 0x1BD8, 0x0BD0, 0x03C0, 0x0E70, 0x0E70, 0x0C30, 0x1C38},
  {0x0FF0, 0x1FF8, 0x3FFC, 0x17E8, 0x1668, 0x17E8, 0x0F70, 0x0FF0, 0x1BD8, 0x1BD8, 0x0BD0, 0x03C0, 0x0E70, 0x1C38, 0x381C, 0x381C},
  {0x0FF0, 0x1FF8, 0x3FFC, 0x17E8, 0x1668, 0x17E8, 0x0F70, 0x2FF4, 0x3BDC, 0x13C8, 0x03C0, 0x03C0, 0x0F78, 0x0E38, 0x0000, 0x0000}
};

static const uint16_t QRM[2][12] = {
  {0x0FF0, 0x3FFC, 0x7FFE, 0xF3CF, 0xF3CF, 0xFFFF, 0xFFFF, 0x7FFE, 0x3FFC, 0x366C, 0x6333, 0xC000},
  {0x0FF0, 0x3FFC, 0x7FFE, 0xF3CF, 0xF3CF, 0xFFFF, 0xFFFF, 0x7FFE, 0x3FFC, 0x366C, 0xCCC6, 0x0003}
};

static const uint8_t SPARK[2][8] = {
  {0x24, 0x18, 0xBD, 0x7E, 0x7E, 0xBD, 0x18, 0x24},
  {0x18, 0x18, 0x18, 0xFF, 0xFF, 0x18, 0x18, 0x18}
};

static const uint8_t SIGNAL[2][8] = {
  {0x04, 0x22, 0x92, 0xAA, 0xAA, 0x92, 0x22, 0x04},
  {0x00, 0x02, 0x12, 0x52, 0x52, 0x12, 0x02, 0x00}
};

static const uint8_t QMARK[8] = {0x7E, 0xC3, 0x03, 0x0E, 0x18, 0x18, 0x00, 0x18};

static const Band bands[LEVELS] = {
  {"LW", map1, 96},
  {"MW", map2, 104},
  {"SW", map3, 112},
  {"OIRT", map4, 116},
  {"FM", map5, 120}
};

enum { WALKER, SPARK_T };
struct Enemy { int x, y, base; int8_t dir; byte type; bool alive; };

static const uint16_t HELMET = 0xFFE0, SKIN = 0xFE75, SUIT = 0x3B9F, BOOTS = 0x4208;
static const uint16_t QRM_COLOR = 0x9CF3, SPARK_COLOR = 0xFFE0, SIGNAL_COLOR = 0x07FF;
static const uint16_t GIRDER = 0xFD20, BOX_COLOR = 0xFBE0, USED = 0x632C, MAST = 0xAD75;
static const uint16_t GROUND[LEVELS] = {0x8A22, 0x5AEB, 0x4C04, 0xA0C3, 0x7138};
static const byte SNOW_LEVEL = 3;  // it snows on the OIRT band

static char grid[ROWS][MAX_COLS];
static byte cols, level, lives, livesShown, anim, finishRow;
static int camX, px, pyq, vyq;             // the hero: x in px, y and vy in quarter px
static int8_t heading;                         // -1 left, 0 standing, 1 right
static bool faceRight, onGround;
static uint16_t score, scoreShown;
static Enemy en[MAX_ENEMIES];
static byte enCount;
static TFT_eSprite band = TFT_eSprite(&tft);

// A one bit image, MSB left, rows r0 to r1 - 1, on the screen or on the band sprite
template <typename T>
static void blit(TFT_eSPI &g, int x, int y, const T *rows, byte w, byte r0, byte r1, uint16_t color, bool flip = false, byte scale = 1) {
  for (byte r = r0; r < r1; r++) {
    T bitsRow = rows[r];
    for (byte c = 0; c < w; c++) {
      if (!((bitsRow >> (w - 1 - c)) & 1)) continue;
      int cx = flip ? w - 1 - c : c;
      if (scale == 1) g.drawPixel(x + cx, y + r, color); else g.fillRect(x + cx * scale, y + r * scale, scale, scale, color);
    }
  }
}

static void drawHero(TFT_eSPI &g, int x, int y, byte frame, bool flip, byte scale = 1) {
  const uint16_t *h = HERO[frame];
  blit(g, x, y, h, 16, 0, 3, HELMET, flip, scale);
  blit(g, x, y, h, 16, 3, 7, SKIN, flip, scale);
  blit(g, x, y, h, 16, 7, 14, SUIT, flip, scale);
  blit(g, x, y, h, 16, 14, 16, BOOTS, flip, scale);
}

// The sounds: {ms, lead from, lead to, second voice}
static const Seg SND_JUMP[] = {{70, 330, 880, 0}, {50, 880, 660, 0}};
static const Seg SND_LAND[] = {{30, 180, 110, 0}};
static const Seg SND_SIGNAL[] = {{40, 1319, 1319, 0}, {90, 1760, 1760, 0}};
static const Seg SND_BOX[] = {{50, 659, 1319, 440}, {90, 1319, 1319, 659}};
static const Seg SND_STOMP[] = {{40, 440, 220, 0}, {40, 220, 110, 0}, {30, 880, 880, 0}, {60, 1109, 1109, 554}};
static const Seg SND_TURN[] = {{30, 523, 659, 0}};
static const Seg SND_PAUSE[] = {{60, 659, 659, 0}, {60, 523, 523, 0}};
static const Seg SND_DIE[] = {{90, 988, 988, 0}, {90, 740, 740, 0}, {110, 587, 587, 0}, {400, 466, 233, 0}};
static const Seg SND_START[] = {{70, 523, 523, 0}, {70, 659, 659, 0}, {70, 784, 784, 0}, {160, 1047, 1047, 523}};
static const Seg SND_CLEAR[] = {{80, 784, 784, 392}, {80, 659, 659, 392}, {80, 784, 784, 392}, {80, 1047, 1047, 523},
                                {80, 988, 988, 494}, {80, 1175, 1175, 587}, {320, 1568, 1568, 784}};
static const Seg SND_OVER[] = {{140, 523, 523, 262}, {140, 494, 494, 247}, {140, 466, 466, 233}, {480, 440, 440, 220}};
// The tunes, one per band: melody and bass in MIDI notes, one step each, looping
static const uint8_t MEL_LW[64] = {69, 197, 72, 200, 76, 204, 74, 72, 71, 199, 199, 199, 0, 0, 64, 67, 69, 197, 72, 200, 76, 204, 79, 76, 74, 202, 202, 202, 0, 0, 0, 0, 77, 205, 76, 204, 74, 202, 72, 71, 72, 200, 200, 200, 0, 0, 69, 71, 72, 200, 71, 199, 69, 197, 67, 69, 69, 197, 197, 197, 197, 197, 0, 0};
static const uint8_t BAS_LW[64] = {57, 185, 185, 185, 64, 192, 192, 192, 55, 183, 183, 183, 62, 190, 190, 190, 57, 185, 185, 185, 64, 192, 192, 192, 55, 183, 183, 183, 59, 187, 187, 187, 62, 190, 190, 190, 57, 185, 185, 185, 53, 181, 181, 181, 60, 188, 188, 188, 57, 185, 185, 185, 52, 180, 180, 180, 57, 185, 185, 185, 185, 185, 185, 185};
static const uint8_t MEL_MW[64] = {72, 74, 76, 79, 207, 207, 76, 79, 81, 209, 79, 207, 76, 204, 72, 0, 74, 76, 77, 81, 209, 209, 77, 81, 79, 207, 207, 207, 0, 0, 67, 67, 72, 74, 76, 79, 207, 207, 76, 79, 81, 209, 84, 212, 83, 211, 79, 0, 81, 79, 76, 74, 72, 74, 76, 74, 72, 200, 200, 200, 0, 0, 0, 0};
static const uint8_t BAS_MW[64] = {60, 0, 67, 0, 60, 0, 67, 0, 57, 0, 64, 0, 57, 0, 64, 0, 53, 0, 60, 0, 53, 0, 60, 0, 55, 0, 62, 0, 55, 0, 62, 0, 60, 0, 67, 0, 60, 0, 67, 0, 57, 0, 64, 0, 53, 0, 60, 0, 53, 0, 60, 0, 55, 0, 62, 0, 60, 0, 67, 0, 60, 188, 188, 188};
static const uint8_t MEL_SW[64] = {74, 0, 77, 0, 81, 209, 79, 77, 76, 0, 72, 0, 76, 204, 204, 0, 74, 0, 77, 0, 81, 209, 84, 81, 79, 207, 77, 76, 74, 202, 202, 0, 77, 0, 81, 0, 84, 212, 81, 77, 79, 0, 76, 0, 72, 200, 200, 0, 69, 72, 74, 77, 76, 74, 72, 69, 74, 202, 202, 202, 0, 0, 0, 0};
static const uint8_t BAS_SW[64] = {62, 190, 0, 62, 0, 62, 190, 0, 60, 188, 0, 60, 0, 60, 188, 0, 62, 190, 0, 62, 0, 62, 190, 0, 55, 183, 0, 55, 0, 57, 185, 0, 53, 181, 0, 53, 0, 53, 181, 0, 60, 188, 0, 60, 0, 60, 188, 0, 53, 181, 0, 55, 0, 57, 185, 0, 62, 190, 0, 62, 0, 62, 190, 0};
static const uint8_t MEL_OIRT[64] = {76, 0, 76, 78, 79, 0, 79, 81, 83, 211, 81, 79, 78, 206, 206, 0, 79, 0, 79, 78, 76, 0, 76, 75, 76, 204, 204, 204, 0, 0, 71, 0, 84, 212, 83, 81, 79, 207, 78, 79, 81, 209, 79, 78, 76, 204, 75, 76, 78, 79, 81, 83, 84, 83, 81, 79, 76, 204, 204, 204, 0, 0, 0, 0};
static const uint8_t BAS_OIRT[64] = {52, 0, 59, 0, 52, 0, 59, 0, 59, 0, 66, 0, 59, 0, 66, 0, 52, 0, 59, 0, 52, 0, 59, 0, 59, 0, 66, 0, 52, 0, 59, 0, 57, 0, 64, 0, 52, 0, 59, 0, 57, 0, 64, 0, 59, 0, 66, 0, 57, 0, 64, 0, 59, 0, 66, 0, 52, 0, 59, 0, 52, 180, 180, 180};
static const uint8_t MEL_FM[64] = {79, 0, 79, 81, 83, 0, 86, 0, 83, 81, 79, 0, 76, 204, 204, 0, 79, 0, 79, 81, 83, 0, 86, 0, 88, 86, 83, 0, 81, 209, 209, 0, 84, 0, 83, 0, 81, 0, 79, 0, 78, 79, 81, 0, 74, 202, 202, 0, 76, 78, 79, 81, 83, 84, 86, 83, 79, 207, 207, 207, 0, 0, 74, 78};
static const uint8_t BAS_FM[64] = {55, 0, 62, 0, 55, 0, 62, 0, 52, 0, 59, 0, 60, 0, 55, 0, 55, 0, 62, 0, 55, 0, 62, 0, 60, 0, 55, 0, 62, 0, 57, 0, 57, 0, 64, 0, 62, 0, 57, 0, 62, 0, 57, 0, 50, 0, 57, 0, 60, 0, 55, 0, 62, 0, 57, 0, 55, 0, 62, 0, 55, 183, 183, 183};
static const Tune tunes[LEVELS] = {{MEL_LW, BAS_LW, 64, 200}, {MEL_MW, BAS_MW, 64, 160}, {MEL_SW, BAS_SW, 64, 140}, {MEL_OIRT, BAS_OIRT, 64, 150}, {MEL_FM, BAS_FM, 64, 120}};

static const Seg SND_WIN[] = {{90, 523, 523, 262}, {90, 659, 659, 330}, {90, 784, 784, 392}, {90, 1047, 1047, 523},
                              {90, 784, 784, 392}, {90, 1047, 1047, 523}, {90, 1319, 1319, 659}, {400, 1568, 1568, 784},
                              {90, 1397, 1397, 698}, {90, 1568, 1568, 784}, {500, 2093, 2093, 1047}};

static int tileOf(int v) { return v >= 0 ? v >> 4 : -((-v + 15) >> 4); }
static int pxOf(int q) { return q >= 0 ? q >> 2 : -((-q + 3) >> 2); }

static bool solidAt(int tx, int ty) {
  if (ty < 0 || ty >= ROWS) return false;    // above the map or down the pit
  if (tx < 0 || tx >= cols) return true;     // the ends of the band are walls
  char c = grid[ty][tx];
  return c == '#' || c == '=' || c == '?' || c == 'X';
}

static void loadLevel() {
  const Band &b = bands[level];
  cols = b.width;
  enCount = 0;
  for (byte r = 0; r < ROWS; r++) {
    for (byte c = 0; c < cols; c++) {
      char ch = b.rows[r][c];
      switch (ch) {
        case 'P': px = c * TILE; pyq = r * TILE * 4; ch = ' '; break;
        case 'E': if (enCount < MAX_ENEMIES) en[enCount++] = {c * TILE, r * TILE + 4, 0, -1, WALKER, true}; ch = ' '; break;
        case 'S': if (enCount < MAX_ENEMIES) en[enCount++] = {c * TILE + 4, r * TILE, r * TILE, 1, SPARK_T, true}; ch = ' '; break;
      }
      grid[r][c] = ch;
    }
  }
  vyq = 0;
  heading = 0;
  faceRight = true;
  onGround = false;
  camX = 0;
  anim = 0;
  sound::music(&tunes[level]);
}

// The tiles, drawn into the band sprite at x, y
static void drawTile(char t, int x, int y, byte row, byte col) {
  uint16_t ground = GROUND[level];
  uint16_t dark = tft.alphaBlend(130, 0x0000, ground), light = tft.alphaBlend(90, White, ground);
  switch (t) {
    case '#':
      band.fillRect(x, y, TILE, TILE, ground);
      band.drawFastHLine(x, y, TILE, light);
      band.drawFastHLine(x, y + 8, TILE, dark);
      band.drawFastVLine(x + (row & 1 ? 4 : 12), y, 8, dark);
      band.drawFastVLine(x + (row & 1 ? 12 : 4), y + 8, 8, dark);
      break;
    case '=':
      band.fillRect(x, y, TILE, 6, GIRDER);
      band.drawFastHLine(x, y, TILE, tft.alphaBlend(90, White, GIRDER));
      band.drawFastHLine(x, y + 5, TILE, tft.alphaBlend(130, 0x0000, GIRDER));
      band.drawFastVLine(x + 3, y + 6, 3, tft.alphaBlend(130, 0x0000, GIRDER));
      band.drawFastVLine(x + 12, y + 6, 3, tft.alphaBlend(130, 0x0000, GIRDER));
      break;
    case '?':
      band.fillRect(x + 1, y + 1, 14, 14, BOX_COLOR);
      band.drawRect(x, y, TILE, TILE, tft.alphaBlend(130, 0x0000, BOX_COLOR));
      blit(band, x + 4, y + 4, QMARK, 8, 0, 8, White);
      break;
    case 'X':
      band.fillRect(x + 1, y + 1, 14, 14, USED);
      band.drawRect(x, y, TILE, TILE, tft.alphaBlend(130, 0x0000, USED));
      break;
    case 'o':
      blit(band, x + 4, y + 4, SIGNAL[(anim >> 3) & 1], 8, 0, 8, SIGNAL_COLOR);
      break;
    case '^':
      for (byte i = 0; i < 4; i++) {
        int top = y + 9 + ((anim + i) & 1) * 3;
        band.drawLine(x + i * 4, y + 15, x + i * 4 + 2, top, SPARK_COLOR);
        band.drawLine(x + i * 4 + 2, top, x + i * 4 + 4, y + 15, SPARK_COLOR);
      }
      break;
    case '|':
      band.fillRect(x + 7, y, 2, TILE, MAST);
      band.drawLine(x + 3, y, x + 12, y + 15, MAST);
      band.drawLine(x + 12, y, x + 3, y + 15, MAST);
      break;
    case 'A':
      band.fillRect(x + 7, y + 6, 2, 10, MAST);
      band.fillTriangle(x + 8, y + 9, x + 2, y + 3, x + 14, y + 3, MAST);
      band.fillCircle(x + 8, y + 2, 2, anim & 8 ? Red : 0x8000);
      break;
    case 'F':
      band.fillRect(x + 6, y, 4, TILE, row & 1 ? Red : White);
      if (row == 0 || grid[row - 1][col] != 'F') band.fillCircle(x + 8, y + 1, 3, anim & 8 ? Red : 0x8000);
      break;
  }
}

static void drawFrame() {
  int py = pxOf(pyq);
  int c0 = camX / TILE, c1 = (camX + VIEW_W - 1) / TILE;
  for (int by = 0; by < VIEW_H; by += BAND_H) {
    band.fillSprite(BackgroundColor);
    if (level == SNOW_LEVEL) {  // flakes drift down and a little to the left, each on its own path
      for (byte i = 0; i < 40; i++) {
        int fx = (i * 53 + 4096 - (anim >> 2) - (camX >> 1)) % 320, fy = (i * 37 + anim + (i & 3) * 7 + (anim >> 1) * (i & 1)) % VIEW_H - by;
        if (fy >= 0 && fy < BAND_H) band.drawPixel(fx, fy, White);
      }
    }
    for (int r = by / TILE; r <= (by + BAND_H - 1) / TILE && r < ROWS; r++) {
      for (int c = c0; c <= c1 && c < cols; c++) {
        char t = grid[r][c];
        if (t != ' ') drawTile(t, c * TILE - camX, r * TILE - by, r, c);
      }
    }
    for (byte i = 0; i < enCount; i++) {
      Enemy &e = en[i];
      if (!e.alive) continue;
      int ex = e.x - camX, ey = e.y - by;
      if (ex < -16 || ex >= VIEW_W || ey <= -16 || ey >= BAND_H) continue;
      if (e.type == WALKER) blit(band, ex, ey, QRM[(anim >> 3) & 1], 16, 0, 12, QRM_COLOR, e.dir > 0);
      else blit(band, ex, ey, SPARK[(anim >> 2) & 1], 8, 0, 8, SPARK_COLOR);
    }
    int hy = py - by;
    if (hy > -16 && hy < BAND_H) drawHero(band, px - camX, hy, !onGround ? 2 : (heading ? (anim >> 2) & 1 : 0), !faceRight);
    band.pushSprite(0, HUD + by);
  }
}

static void updateHud() {
  if (score != scoreShown) {
    tftReplace(ALEFT, "SCORE " + String(scoreShown), "SCORE " + String(score), 6, 0, PrimaryColor, PrimaryColorSmooth, BackgroundColor, 16);
    scoreShown = score;
  }
  if (lives != livesShown) {
    tft.fillRect(260, 0, 60, HUD, BackgroundColor);
    for (byte i = 0; i < lives; i++) {
      tft.fillRoundRect(302 - i * 16, 3, 12, 6, 3, HELMET);
      tft.fillRect(300 - i * 16, 8, 16, 2, HELMET);
    }
    livesShown = lives;
  }
}

static void drawHud() {
  tft.fillRect(0, 0, 320, HUD, BackgroundColor);
  tftPrint(ACENTER, String("BAND ") + bands[level].name, 160, 0, ActiveColor, ActiveColorSmooth, 16);
  scoreShown = 0;
  tftPrint(ALEFT, "SCORE 0", 6, 0, PrimaryColor, PrimaryColorSmooth, 16);
  livesShown = 255;
  updateHud();
}

static void bump(int tx, int ty) {
  grid[ty][tx] = 'X';
  score = addPoints(score, 100);
  PLAY(SND_BOX, 2);
}

// One frame of the game; 0 = playing, 1 = the finish mast, 2 = lost a life
static byte step(bool jumpPressed, bool jumpHeld) {
  anim++;
  int py = pxOf(pyq);
  if (heading) {
    int nx = px + heading * RUN;
    int tx = tileOf(heading > 0 ? nx + 13 : nx + 2);
    bool blocked = false;
    for (int ty = tileOf(py); ty <= tileOf(py + 15); ty++) if (solidAt(tx, ty)) blocked = true;
    if (blocked) nx = heading > 0 ? tx * TILE - 14 : tx * TILE + TILE - 2;
    px = nx;
  }
  if (jumpPressed && onGround) {
    vyq = JUMP;
    onGround = false;
    PLAY(SND_JUMP, 1);
  }
  if (!(jumpHeld && vyq < 0 && (anim & 1))) vyq += GRAVITY;   // a held knob halves the gravity on the way up
  if (vyq > MAX_FALL) vyq = MAX_FALL;
  pyq += vyq;
  py = pxOf(pyq);
  int tx0 = tileOf(px + 2), tx1 = tileOf(px + 13);
  if (vyq > 0) {
    // The tile under the feet: standing on a tile keeps him grounded every frame
    int ty = tileOf(py + 16);
    if (solidAt(tx0, ty) || solidAt(tx1, ty)) {
      pyq = (ty * TILE - TILE) * 4;
      if (!onGround && vyq >= 16) PLAY(SND_LAND, 0);
      vyq = 0;
      onGround = true;
    } else {
      onGround = false;
    }
  } else if (vyq < 0) {
    int ty = tileOf(py);
    bool hit = false;
    for (int tx = tx0; tx <= tx1; tx++) {
      if (!solidAt(tx, ty)) continue;
      hit = true;
      if (ty >= 0 && tx >= 0 && tx < cols && grid[ty][tx] == '?') bump(tx, ty);
    }
    if (hit) {
      pyq = (ty * TILE + TILE) * 4;
      vyq = 0;
    }
  }
  py = pxOf(pyq);
  if (py > VIEW_H) return 2;

  // The tiles under the hero: signal, static and the finish mast
  for (int ty = tileOf(py); ty <= tileOf(py + 15); ty++) {
    for (int tx = tx0; tx <= tx1; tx++) {
      if (ty < 0 || ty >= ROWS || tx < 0 || tx >= cols) continue;
      char &c = grid[ty][tx];
      if (c == 'o') {
        c = ' ';
        score = addPoints(score, 10);
        PLAY(SND_SIGNAL, 1);
      } else if (c == '^') {
        return 2;
      } else if (c == 'F') {
        finishRow = ty;
        return 1;
      }
    }
  }

  // The enemies near the view: the QRM walks and turns at walls and edges, the sparks bounce
  int speed = level < 2 ? 1 : 2;
  for (byte i = 0; i < enCount; i++) {
    Enemy &e = en[i];
    if (!e.alive || e.x < camX - 64 || e.x > camX + VIEW_W + 64) continue;
    if (e.type == WALKER) {
      int ahead = e.dir > 0 ? e.x + 16 + speed - 1 : e.x - speed;
      int tx = tileOf(ahead), ty = tileOf(e.y + 11);
      if (solidAt(tx, ty) || !solidAt(tx, ty + 1)) e.dir = -e.dir; else e.x += e.dir * speed;
    } else {
      e.y += e.dir * 2;
      if (e.y > e.base + 24 || e.y < e.base - 24) e.dir = -e.dir;
    }
    int ew = e.type == WALKER ? 16 : 8, eh = e.type == WALKER ? 12 : 8;
    if (px + 13 < e.x || px + 2 > e.x + ew - 1 || py + 15 < e.y || py > e.y + eh - 1) continue;
    if (e.type == WALKER && vyq > 0 && py + 15 <= e.y + 8) {   // a stomp from above
      e.alive = false;
      vyq = -14;
      score = addPoints(score, 100);
      PLAY(SND_STOMP, 2);
    } else {
      return 2;
    }
  }
  camX = constrain(px - 128, 0, cols * TILE - VIEW_W);
  return 0;
}

// One attempt at a band; 0 = lost a life, 1 = band cleared, 2 = MODE
static byte play() {
  loadLevel();
  drawHud();
  rotary = 0;
  bool knobWasDown = true;
  uint32_t next = millis();
  for (;;) {
    sound::update();
    if (pressed(modePin)) return 2;
    if (pressed(bandPin)) {
      PLAY(SND_PAUSE, 3);
      box("PAUSED", "Push BAND or the knob", "to go on");
      while (!pressed(bandPin) && !pressed(knobPin)) {
        sound::update();
        if (pressed(modePin)) return 2;
        delay(10);
      }
      drawHud();
      rotary = 0;
      next = millis();
      knobWasDown = true;
    }
    if (millis() < next) {
      delay(1);
      continue;
    }
    next = millis() + 40;
    if (rotary) {
      int8_t turn = rotary < 0 ? 1 : -1;   // clockwise runs to the right
      rotary = 0;
      if (heading == -turn) {
        heading = 0;
      } else {
        if (heading && onGround) PLAY(SND_TURN, 0);
        heading = turn;
        faceRight = turn > 0;
      }
    }
    bool knobDown = ReadButton(knobPin) == LOW || ReadButton(bwPin) == LOW;  // both jump
    byte result = step(knobDown && !knobWasDown, knobDown);
    knobWasDown = knobDown;
    drawFrame();
    updateHud();
    if (result == 1) return 1;
    if (result == 2) {
      PLAY(SND_DIE, 3);
      sound::finish(900);
      return 0;
    }
  }
}

static bool startScreen() {
  tft.fillScreen(BackgroundColor);
  tft.drawRect(7, 7, 306, 226, FrameColor);
  tft.drawRect(9, 9, 302, 222, frameInner);
  tftPrint(ACENTER, "TEF BROTHERS", 160, 22, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, "HALL OF FAME", 160, 56, SecondaryColor, SecondaryColorSmooth, 16);
  tefbrosFame.draw(104, 76, 16);
  drawHero(tft, 30, 90, 0, false, 3);
  blit(tft, 240, 110, QRM[0], 16, 0, 12, QRM_COLOR, false, 3);
  tftPrint(ACENTER, "Turn: run or stop   Push or BW: jump", 160, 164, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, "Hold jump to go higher   BAND: pause", 160, 182, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, "Knob: start   MODE: back", 160, 206, ActiveColor, ActiveColorSmooth, 16);
  sound::music(&tunes[0]);
  return waitForKnob();
}

static void run() {
  band.setColorDepth(16);
  // The sprites of the main screen hold some 56 kB of heap; the view here needs 20 kB of it
  ReleaseMainSprites();
  if (!band.createSprite(VIEW_W, BAND_H)) {
    RestoreMainSprites();
    box("TEF BROTHERS", "Not enough memory", "Push the knob");
    waitForKnob();
    return;
  }
  if (startScreen()) {
    for (;;) {
      score = 0;
      lives = 3;
      level = 0;
      PLAY(SND_START, 3);
      bool leave = false, won = false;
      for (;;) {
        byte result = play();
        if (result == 2) {
          leave = true;
          break;
        }
        if (result == 1) {
          uint16_t bonus = 200 + (10 - finishRow) * 50;
          score = addPoints(score, bonus);
          updateHud();
          PLAY(SND_CLEAR, 3);
          box("BAND CLEARED", String(bands[level].name) + " done, mast bonus " + String(bonus), "Push the knob to go on");
          if (!waitForKnob()) {
            leave = true;
            break;
          }
          if (++level >= LEVELS) {
            won = true;
            break;
          }
        } else if (--lives == 0) {
          break;
        }
      }
      if (leave) break;
      sound::music(nullptr);
      if (won) PLAY(SND_WIN, 3); else PLAY(SND_OVER, 3);
      sound::finish();
      int rank = tefbrosFame.enter(score);
      box(won ? "ALL BANDS DONE" : "GAME OVER", "Score " + String(score) + (rank >= 0 ? ", place " + String(rank + 1) : ""), "Push the knob to play again");
      if (!waitForKnob()) break;
    }
  }
  sound::stop();
  band.deleteSprite();
  RestoreMainSprites();
}

}  // namespace tefbros

// ============================================================================ rdsquiz
namespace rdsquiz {

// RDS Quiz: the radio tunes to a random FM station with RDS and shows either its PI code or
// its frequency; the player guesses the other one while the station plays. BW gives a hint:
// the first shows the live PS, every next one reveals a character of the answer. Hints and
// wrong guesses cost points, five wrong guesses end the game. A frequency also counts when
// it is one of the alternative frequencies of the station that can be received here: they
// are tried one by one before the round starts.
static const uint16_t ROUND_POINTS = 1000, HINT_COST = 150, MISS_COST = 100, MIN_POINTS = 50;
static const byte MAX_MISSES = 5, MAX_HINTS = 5;
static const int Y_CLUE = 58, Y_PS = 112, Y_MASK = 146, Y_GUESS = 176;

static uint16_t score, scoreShown;
static uint16_t stationFreq, stationPI, lastPI;
static bool askFreq;                    // the PI is shown and the frequency is asked
static byte hints, misses, missesShown, round;
static char answer[5];                  // the digits of the frequency or the PI code
static byte answerLen;
static bool revealed[4];
static uint16_t guessFreq;
static byte digit[4], cursor;
static String psShown;
static const byte MAX_AFS = 25;
static uint16_t afs[MAX_AFS];           // the alternative frequencies that carry the same PI here
static byte afCount;

static const Seg SND_TICK[] = {{20, 1200, 1200, 0}};
static const Seg SND_HINT[] = {{50, 880, 1320, 0}, {60, 1320, 1320, 660}};
static const Seg SND_WRONG[] = {{120, 220, 180, 0}, {200, 180, 120, 0}};
static const Seg SND_RIGHT[] = {{70, 659, 659, 330}, {70, 784, 784, 392}, {70, 988, 988, 494}, {250, 1319, 1319, 659}};
static const Seg SND_OVER[] = {{140, 523, 523, 262}, {140, 494, 494, 247}, {140, 466, 466, 233}, {480, 440, 440, 220}};

static String freqText(uint16_t f) { return String(f / 100) + "." + String((f / 10) % 10); }

static String piText(uint16_t pi) {
  char buf[5];
  snprintf(buf, sizeof(buf), "%04X", pi);
  return String(buf);
}

static void poll() { radio.readRDS(showrdserrors); }

static void frame() {
  tft.fillScreen(BackgroundColor);
  tft.drawRect(0, 0, 320, 240, FrameColor);
  tft.drawRect(1, 1, 318, 238, frameInner);
  tft.drawFastHLine(2, 24, 316, FrameColor);
}

static void drawHud() {
  tft.fillRect(2, 2, 316, 22, BackgroundColor);
  tftPrint(ALEFT, "SCORE " + String(score), 8, 4, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ACENTER, "ROUND " + String(round), 160, 4, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ARIGHT, "MISSES " + String(misses) + "/" + String(MAX_MISSES), 312, 4, misses ? SignificantColor : ActiveColor, misses ? smoothOf(SignificantColor) : ActiveColorSmooth, 16);
  scoreShown = score;
  missesShown = misses;
}

static void updateHud() {
  if (score != scoreShown || misses != missesShown) drawHud();
}

// Steps up the band from a random channel until a station with a PI is found
static bool findStation() {
  uint16_t low = LowEdgeSet * 10, high = HighEdgeSet * 10;
  uint16_t channels = (high - low) / FREQ_FM_STEP_100K + 1;
  uint16_t f = low + random(channels) * FREQ_FM_STEP_100K;
  frame();
  drawHud();
  tftPrint(ACENTER, "Searching the band...", 160, 90, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, "MODE: stop", 160, 200, ActiveColor, ActiveColorSmooth, 16);
  for (uint16_t n = 0; n < channels; n++) {
    if (ReadButton(modePin) == LOW) return false;
    tft.fillRect(100, 136, 120, 8, BackgroundColor);
    tft.fillCircle(104 + (n % 14) * 8 + 4, 140, 3, PrimaryColor);  // a dot on its way, not the frequency
    radio.SetFreq(f);
    radio.clearRDS(fullsearchrds);
    delay(50);
    int16_t level, offset;
    uint16_t usn, wam, bw, mod;
    int8_t snr;
    radio.getStatus(level, usn, wam, offset, bw, mod, snr);
    if (usn < fmscansens * 30 && wam < 230 && offset < 80 && offset > -80) {
      for (byte y = 0; y < 30 && !radio.rds.piLocked; y++) {
        delay(50);
        poll();
      }
      if (radio.rds.piLocked && radio.rds.correctPI != lastPI) {
        stationFreq = f;
        stationPI = radio.rds.correctPI;
        lastPI = stationPI;
        return true;
      }
    }
    f += FREQ_FM_STEP_100K;
    if (f > high) f = low;
  }
  return false;
}

// Tuned to f: does the signal pass and does the same PI come in within a second and a half?
static bool carriesStation(uint16_t f) {
  radio.SetFreq(f);
  radio.clearRDS(fullsearchrds);
  delay(50);
  int16_t level, offset;
  uint16_t usn, wam, bw, mod;
  int8_t snr;
  radio.getStatus(level, usn, wam, offset, bw, mod, snr);
  if (!(usn < fmscansens * 30 && wam < 230 && offset < 80 && offset > -80)) return false;
  for (byte y = 0; y < 30 && !radio.rds.piLocked; y++) {
    delay(50);
    poll();
  }
  return radio.rds.piLocked && radio.rds.correctPI == stationPI;
}

// Listens for the AF list of the station, then tries every alternative on the air; the ones
// that carry the same PI here count as a right answer too
static void checkAFs() {
  afCount = 0;
  tft.fillRect(10, 130, 300, 90, BackgroundColor);
  tftPrint(ACENTER, "Listening for alternatives...", 160, 130, ActiveColor, ActiveColorSmooth, 16);
  uint32_t until = millis() + 3000;
  while (millis() < until && ReadButton(modePin) == HIGH) {
    poll();
    delay(5);
  }
  uint16_t list[MAX_AFS];
  byte n = 0;
  for (byte i = 0; i < radio.af_counter && n < MAX_AFS; i++) {
    uint16_t f = radio.af[i].frequency;
    if (f && f != stationFreq) list[n++] = f;
  }
  if (n == 0 || ReadButton(modePin) == LOW) return;
  bool wasMuted = radio.mute;
  if (!wasMuted) radio.setMute();
  for (byte i = 0; i < n && ReadButton(modePin) == HIGH; i++) {
    tft.fillRect(10, 150, 300, 20, BackgroundColor);
    tftPrint(ACENTER, "Trying alternative " + String(i + 1) + " of " + String(n), 160, 150, ActiveColor, ActiveColorSmooth, 16);
    if (carriesStation(list[i])) afs[afCount++] = list[i];
  }
  radio.SetFreq(stationFreq);
  radio.clearRDS(fullsearchrds);
  if (!wasMuted) radio.setUnMute();
}

// The answer with its revealed characters, the frequency with its decimal point
static String maskText() {
  String s;
  for (byte i = 0; i < answerLen; i++) {
    if (askFreq && i == answerLen - 1) s += ". ";
    s += revealed[i] ? String(answer[i]) : "_";
    s += " ";
  }
  return s;
}

static void drawMask() {
  tft.fillRect(10, Y_MASK, 300, 28, BackgroundColor);
  tftPrint(ACENTER, maskText(), 160, Y_MASK, SecondaryColor, SecondaryColorSmooth, 28);
}

static void drawPS() {
  tft.fillRect(10, Y_PS, 300, 30, BackgroundColor);
  if (hints == 0) {
    tftPrint(ACENTER, "BW: hint", 160, Y_PS + 6, GreyoutColor, smoothOf(GreyoutColor), 16);
  } else {
    tftPrint(ACENTER, psShown.length() ? psShown : "PS ...", 160, Y_PS, ActiveColor, ActiveColorSmooth, 28);
  }
}

// The guess: a frequency as one number, a PI code as four digits with the cursor under one
static void drawGuess() {
  tft.fillRect(10, Y_GUESS, 300, 44, BackgroundColor);
  if (askFreq) {
    tftPrint(ACENTER, freqText(guessFreq) + " MHz", 160, Y_GUESS, PrimaryColor, PrimaryColorSmooth, 28);
  } else {
    for (byte i = 0; i < 4; i++) {
      int x = 160 - 54 + i * 36;
      tftPrint(ACENTER, String("0123456789ABCDEF"[digit[i]]), x, Y_GUESS, i == cursor ? PrimaryColor : ActiveColor, i == cursor ? PrimaryColorSmooth : ActiveColorSmooth, 28);
      if (i == cursor) tft.fillRect(x - 10, Y_GUESS + 32, 20, 3, PrimaryColor);
    }
  }
}

static void drawRound() {
  frame();
  drawHud();
  if (askFreq) {
    tftPrint(ACENTER, "Which frequency carries PI code", 160, 34, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ACENTER, piText(stationPI), 160, Y_CLUE + 10, PrimaryColor, PrimaryColorSmooth, 28);  // the 48 px font has no letters
  } else {
    tftPrint(ACENTER, "Which PI code is sent on", 160, 34, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ACENTER, freqText(stationFreq), 160, Y_CLUE, PrimaryColor, PrimaryColorSmooth, 48);
    tftPrint(ALEFT, "MHz", 244, Y_CLUE + 28, ActiveColor, ActiveColorSmooth, 16);
  }
  drawPS();
  drawMask();
  drawGuess();
  tftPrint(ACENTER, askFreq ? "Turn: tune   Push: answer   MODE: quit" : "Turn: digit   Push: next   BAND: back", 160, 222, GreyoutColor, smoothOf(GreyoutColor), 16);
}

static void newRound() {
  round++;
  hints = 0;
  misses = 0;
  psShown = "";
  askFreq = round & 1;
  String a = askFreq ? String(stationFreq / 10) : piText(stationPI);
  answerLen = a.length();
  for (byte i = 0; i < 4; i++) {
    answer[i] = i < answerLen ? a[i] : ' ';
    revealed[i] = false;
  }
  answer[4] = 0;
  guessFreq = (LowEdgeSet * 10 + HighEdgeSet * 10) / 2 / FREQ_FM_STEP_100K * FREQ_FM_STEP_100K;
  for (byte i = 0; i < 4; i++) digit[i] = 0;
  cursor = 0;
  drawRound();
}

// A hint; true when the last character is out and the round is over without points
static bool hint() {
  if (hints >= MAX_HINTS) return false;
  bool allOut = false;
  if (hints > 0) {  // a character, a random one that is still hidden
    byte hidden = 0;
    for (byte i = 0; i < answerLen; i++) if (!revealed[i]) hidden++;
    if (hidden == 0) return false;
    byte pick = random(hidden);
    for (byte i = 0; i < answerLen; i++) {
      if (revealed[i]) continue;
      if (pick-- == 0) {
        revealed[i] = true;
        break;
      }
    }
    allOut = hidden == 1;
    drawMask();
  }
  hints++;
  PLAY(SND_HINT, 2);
  drawPS();
  return allOut;
}

static bool guessIsRight() {
  if (askFreq) {
    if (guessFreq == stationFreq) return true;
    for (byte i = 0; i < afCount; i++) if (afs[i] == guessFreq) return true;
    return false;
  }
  uint16_t pi = 0;
  for (byte i = 0; i < 4; i++) pi = pi * 16 + digit[i];
  return pi == stationPI;
}

static String stationText() {
  String ps = radio.trimTrailingSpaces(radio.rds.stationName);
  return (ps.length() ? ps + "  " : "") + freqText(stationFreq) + " MHz  PI " + piText(stationPI);
}

// One round; 0 = five misses, 1 = guessed, 2 = MODE
static byte play() {
  newRound();
  rotary = 0;
  uint32_t nextPoll = 0;
  for (;;) {
    sound::update();
    if (pressed(modePin)) return 2;
    if (millis() >= nextPoll) {
      nextPoll = millis() + 40;
      poll();
      String ps = radio.trimTrailingSpaces(radio.rds.stationName);
      if (hints > 0 && ps != psShown) {
        psShown = ps;
        drawPS();
      }
    }
    if (rotary) {
      int8_t turn = rotary < 0 ? 1 : -1;
      rotary = 0;
      if (askFreq) {
        guessFreq += turn * FREQ_FM_STEP_100K;
        if (guessFreq > HighEdgeSet * 10) guessFreq = LowEdgeSet * 10;
        if (guessFreq < LowEdgeSet * 10) guessFreq = HighEdgeSet * 10;
      } else {
        digit[cursor] = (digit[cursor] + 16 + turn) & 15;
      }
      PLAY(SND_TICK, 0);
      drawGuess();
    }
    if (pressed(bwPin) && hint()) {  // everything revealed: on to the next station, no points
      wait(600);
      box("ALL REVEALED", stationText(), "No points   Push the knob");
      if (!waitForKnob()) return 2;
      return 1;
    }
    if (!askFreq && pressed(bandPin) && cursor > 0) {
      cursor--;
      drawGuess();
    }
    if (pressed(knobPin)) {
      if (!askFreq && cursor < 3) {
        cursor++;
        drawGuess();
        continue;
      }
      if (guessIsRight()) {
        int points = ROUND_POINTS - hints * HINT_COST - misses * MISS_COST;
        if (points < MIN_POINTS) points = MIN_POINTS;
        score = addPoints(score, points);
        PLAY(SND_RIGHT, 3);
        box(askFreq && guessFreq != stationFreq ? "CORRECT, AN AF" : "CORRECT", stationText(), "+" + String(points) + "   Push the knob");
        if (!waitForKnob()) return 2;
        return 1;
      }
      misses++;
      PLAY(SND_WRONG, 3);
      updateHud();
      if (misses >= MAX_MISSES) return 0;
      if (!askFreq) {
        cursor = 0;
        drawGuess();
      }
    }
    delay(5);
  }
}

static bool startScreen() {
  tft.fillScreen(BackgroundColor);
  tft.drawRect(7, 7, 306, 226, FrameColor);
  tft.drawRect(9, 9, 302, 222, frameInner);
  tftPrint(ACENTER, "RDS QUIZ", 160, 22, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, "HALL OF FAME", 160, 56, SecondaryColor, SecondaryColorSmooth, 16);
  rdsquizFame.draw(104, 76, 16);
  tftPrint(ACENTER, "Guess the frequency from the PI code,", 160, 160, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, "or the PI code from the frequency", 160, 178, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, "BW: hint   Five misses: game over", 160, 196, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, "Knob: start   MODE: back", 160, 214, ActiveColor, ActiveColorSmooth, 16);
  return waitForKnob();
}

static void run() {
  if (band != BAND_FM) {
    box("RDS QUIZ", "Switch the radio to the FM band first", "Push the knob");
    waitForKnob();
    return;
  }
  uint16_t homeFreq = frequency;
  randomSeed(micros());
  lastPI = 0;
  if (startScreen()) {
    sound::music(nullptr);  // the station is what you listen to here
    sound::setPassRadio(true);
    for (;;) {
      score = 0;
      round = 0;
      bool leave = false;
      for (;;) {
        if (!findStation()) {
          if (ReadButton(modePin) == LOW) {
            leave = true;
          } else {
            box("RDS QUIZ", "No station with RDS found", "Push the knob");
            waitForKnob();
            leave = true;
          }
          break;
        }
        checkAFs();
        if (ReadButton(modePin) == LOW) {
          leave = true;
          break;
        }
        byte result = play();
        if (result == 2) {
          leave = true;
          break;
        }
        if (result == 0) break;
      }
      if (leave) break;
      PLAY(SND_OVER, 3);
      sound::finish();
      int rank = rdsquizFame.enter(score);
      box("GAME OVER", stationText(), "Score " + String(score) + (rank >= 0 ? ", place " + String(rank + 1) : "") + "   Knob: again");
      if (!waitForKnob()) break;
    }
  }
  sound::stop();
  sound::setPassRadio(false);
  radio.SetFreq(homeFreq);
  radio.clearRDS(fullsearchrds);
}

}  // namespace rdsquiz

// ============================================================================ menu
// Six cards to choose from; the knob moves, a push starts, MODE goes back to the radio
static void drawBits(int x, int y, const uint16_t *rows, byte width, byte height, byte scale, uint16_t color) {
  for (byte r = 0; r < height; r++) {
    for (byte c = 0; c < width; c++) if ((rows[r] >> (width - 1 - c)) & 1) tft.fillRect(x + c * scale, y + r * scale, scale, scale, color);
  }
}

static void drawCard(byte i, bool selected) {
  int x = 28 + (i & 1) * 140, y = 36 + (i >> 1) * 60;
  tft.fillRoundRect(x, y, 124, 56, 8, BackgroundColor);
  tft.drawRoundRect(x, y, 124, 56, 8, selected ? PrimaryColor : FrameColor);
  tft.drawRoundRect(x + 1, y + 1, 122, 54, 7, selected ? PrimaryColor : frameInner);
  const char *name;
  uint16_t best;
  switch (i) {
    case 0: {  // a little snake with an apple
      static const int8_t sx[] = {0, 1, 2, 2, 2, 3}, sy[] = {2, 2, 2, 1, 0, 0};
      for (byte k = 0; k < 6; k++) tft.fillRoundRect(x + 10 + sx[k] * 6, y + 34 + sy[k] * 6, 6, 6, 1, k == 5 ? PrimaryColor : (k & 1 ? SecondaryColor : tft.alphaBlend(170, SecondaryColor, BackgroundColor)));
      tft.fillCircle(x + 10 + 5 * 6 + 3, y + 34 + 3, 2, SignificantColor);
      name = "SNAKE";
      best = snakeFame.entry[0].score;
    } break;
    case 1: {  // a T and an L
      static const int8_t tx[] = {0, 1, 2, 1}, ty[] = {0, 0, 0, 1};
      for (byte k = 0; k < 4; k++) bevel(x + 10 + tx[k] * 6, y + 36 + ty[k] * 6, 6, tetris::colors[2]);
      static const int8_t lx[] = {4, 4, 4, 5}, ly[] = {0, 1, 2, 2};
      for (byte k = 0; k < 4; k++) bevel(x + 10 + lx[k] * 6, y + 34 + ly[k] * 6, 6, tetris::colors[6]);
      name = "TEFRIS";
      best = tetrisFame.entry[0].score;
    } break;
    case 2: {  // TEFman chasing a pellet, a ghost behind him
      tft.fillCircle(x + 16, y + 43, 6, tefman::PAC_COLOR);
      tft.fillTriangle(x + 16, y + 43, x + 24, y + 38, x + 24, y + 48, BackgroundColor);
      tft.fillRect(x + 28, y + 42, 2, 2, tefman::PELLET_COLOR);
      tft.fillCircle(x + 40, y + 42, 5, tefman::ghostColor[0]);
      tft.fillRect(x + 35, y + 42, 11, 6, tefman::ghostColor[0]);
      tft.fillRect(x + 37, y + 40, 2, 2, White);
      tft.fillRect(x + 42, y + 40, 2, 2, White);
      name = "TEFMAN";
      best = tefmanFame.entry[0].score;
    } break;
    case 3: {  // a crab and the cannon
      drawBits(x + 10, y + 34, invaders::sprites[1][0], 12, 8, 1, invaders::invColor[1]);
      drawBits(x + 30, y + 44, invaders::cannonSprite, 12, 8, 1, invaders::CANNON_COLOR);
      name = "INVADERS";
      best = invadersFame.entry[0].score;
    } break;
    case 4: {  // the technician and a QRM
      tefbros::drawHero(tft, x + 8, y + 34, 0, false);
      tefbros::blit(tft, x + 30, y + 38, tefbros::QRM[0], 16, 0, 12, tefbros::QRM_COLOR);
      name = "TEF BROS";
      best = tefbrosFame.entry[0].score;
    } break;
    default: {  // a PI code with a question mark
      tftPrint(ALEFT, "PI", x + 10, y + 32, SecondaryColor, SecondaryColorSmooth, 16);
      tftPrint(ALEFT, "?", x + 34, y + 30, SignificantColor, smoothOf(SignificantColor), 28);
      name = "RDS QUIZ";
      best = rdsquizFame.entry[0].score;
    }
  }
  tftPrint(ACENTER, name, x + 62, y + 2, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ALEFT, "BEST " + String(best), x + 62, y + 36, ActiveColor, ActiveColorSmooth, 16);
}

static const uint8_t MEL_MENU[64] = {72, 76, 79, 76, 84, 0, 79, 0, 81, 79, 76, 0, 77, 76, 74, 0, 72, 76, 79, 76, 84, 0, 79, 0, 81, 83, 84, 0, 86, 214, 84, 0, 88, 86, 84, 79, 81, 0, 77, 0, 79, 77, 76, 72, 74, 202, 76, 0, 77, 79, 81, 83, 84, 83, 81, 79, 84, 212, 212, 212, 0, 0, 67, 71};
static const uint8_t BAS_MENU[64] = {60, 0, 67, 0, 60, 0, 67, 0, 57, 0, 64, 0, 53, 0, 55, 0, 60, 0, 67, 0, 60, 0, 67, 0, 53, 0, 60, 0, 55, 0, 55, 0, 60, 0, 67, 0, 53, 0, 53, 0, 60, 0, 67, 0, 55, 0, 55, 0, 53, 0, 55, 0, 57, 0, 55, 0, 60, 0, 67, 0, 60, 188, 188, 188};
static const Tune TUNE_MENU = {MEL_MENU, BAS_MENU, 64, 130};

static void drawMenuHelp() {
  tft.fillRect(0, 220, 320, 18, BackgroundColor);
  tftPrint(ACENTER, String("Push: play   BW: music ") + (sound::musicOn ? "ON" : "OFF") + "   MODE: back", 160, 220, ActiveColor, ActiveColorSmooth, 16);
}

static void drawMenu(byte sel) {
  tft.fillScreen(BackgroundColor);
  tftPrint(ACENTER, "GAMES", 160, 6, PrimaryColor, PrimaryColorSmooth, 28);
  for (byte i = 0; i < 6; i++) drawCard(i, sel == i);
  drawMenuHelp();
  sound::music(&TUNE_MENU);
}

void GamesMenu(byte knob, byte mode, byte bw, byte bandbtn) {
  knobPin = knob;
  modePin = mode;
  bwPin = bw;
  bandPin = bandbtn;
  morseStop();
  randomSeed(micros());
  frameInner = tft.alphaBlend(90, FrameColor, BackgroundColor);
  snakeFame.load();
  tetrisFame.load();
  tefmanFame.load();
  invadersFame.load();
  tefbrosFame.load();
  rdsquizFame.load();
  sound::setMusic(EEPROM.readByte(EE_BYTE_GAMES_MUSIC) != 0);  // a fresh EEPROM (0xFF) plays
  sound::setPassRadio(false);
  byte sel = 0;
  drawMenu(sel);
  bool modeHeld = ReadButton(modePin) == LOW;  // still held from the long press that opened the menu
  rotary = 0;
  for (;;) {
    sound::update();
    if (modeHeld) {
      if (ReadButton(modePin) == HIGH) modeHeld = false;
    } else if (pressed(modePin)) {
      break;
    }
    if (rotary) {
      byte old = sel;
      sel = (sel + (rotary < 0 ? 1 : 5)) % 6;
      rotary = 0;
      PLAY(SND_TICK, 1);
      drawCard(old, false);
      drawCard(sel, true);
    }
    if (pressed(bwPin)) {
      sound::setMusic(!sound::musicOn);
      EEPROM.writeByte(EE_BYTE_GAMES_MUSIC, sound::musicOn ? 1 : 0);
      EEPROM.commit();
      drawMenuHelp();
    }
    if (pressed(knobPin)) {
      switch (sel) {
        case 0: snake::run(); break;
        case 1: tetris::run(); break;
        case 2: tefman::run(); break;
        case 3: invaders::run(); break;
        case 4: tefbros::run(); break;
        default: rdsquiz::run(); break;
      }
      drawMenu(sel);
      rotary = 0;
    }
    delay(5);
  }
  sound::stop();
  sound::setPassRadio(true);  // the radio again
  rotary = 0;
}
