#include "theme_editor.h"
#include "constants.h"
#include "pins.h"
#include "icons.h"
#include "audiocues.h"
#include "gui.h"
#include <EEPROM.h>
#include <Preferences.h>
#include <initializer_list>

// A custom theme is a palette: the 22 colour roles of doTheme() plus the 10 smooth colours
// that are derived from them. The palette starts as a copy of a factory theme, every role can
// then be set to one of 96 swatches or to any RGB value. The editor is modal, like the games:
// it polls the keys itself and returns to the menu when done. Its own chrome keeps fixed
// colours so the preview is the only place where the theme shows.

bool themeeditor;

#define ROLES   22
#define SMOOTHS 10
#define NAME_MAX 12

struct Palette {
  uint16_t rgb[ROLES + SMOOTHS];
  uint8_t base, version;
};

static int *const channels[] = {
  &PrimaryColor, &SecondaryColor, &FrameColor, &GreyoutColor, &BackgroundColor, &ActiveColor,
  &FreqColor, &SignificantColor, &InsignificantColor, &StereoColor, &RDSColor, &RDSDropoutColor,
  &BarSignificantColor, &BarInsignificantColor, &ModBarSignificantColor, &ModBarInsignificantColor,
  &BWAutoColor, &BatteryValueColor, &WifiColorLow, &WifiColorHigh, &RDSBarSignificantColor, &RDSBarInsignificantColor,
  &PrimaryColorSmooth, &SecondaryColorSmooth, &ActiveColorSmooth, &FreqColorSmooth, &SignificantColorSmooth,
  &InsignificantColorSmooth, &RDSColorSmooth, &RDSDropoutColorSmooth, &BWAutoColorSmooth, &BatteryValueColorSmooth
};
static const byte paired[SMOOTHS] = {0, 1, 5, 6, 7, 8, 10, 11, 16, 17};                       // Role of every smooth colour

// The roles in the order of the editor: General, Frequency, Signal, RDS, Indicators.
static const byte order[ROLES] = {0, 1, 2, 4, 3, 5, 6, 7, 8, 9, 12, 13, 14, 15, 10, 11, 20, 21, 16, 17, 18, 19};
static const byte groupStart[] = {0, 5, 7, 14, 18, 22};

static Palette slots[THEME_SLOTS];
static char names[THEME_SLOTS][NAME_MAX + 1];
static byte shown;                                                                              // The theme on screen while the list sits on the editor entry
static const char* const prefsName = "themes";

// Swatches, by colour family, light to dark.
static const uint16_t swatches[] = {
  Watermelon, Crimson, Red, SakuraGrey, Cherry, CrimsonDark, SakuraGreySmooth, Blackberry, Tyrian, WatermelonSmooth, CrimsonSmooth, MaroonSmooth,
  Coral, Orange, Tangerine, Copper, Spice, CopperSmooth, Maroon, CoralSmooth, CrimsonDarkSmooth, Chocolate, IndigoSmooth, RedSmooth,
  0xFFF9, 0xFFF2, 0xFFEB, Yellow, 0xFEC0, 0xC620, Yolk, 0x8400, Dallas, YolkSmooth, DallasSmooth, YellowSmooth,
  Honeydew, 0xBFF7, 0xAFE0, 0x87F0, Green, Cabbage, Laurel, 0x0400, LaurelSmooth, GreenDark, CabbageSmooth, GreenSmooth,
  0xBFFF, Turquoise, Teal, Cyan, Skyblue, CyanDark, CyanGrey, CyanDarkSmooth, CyanFrame, TealSmooth, CyanSmooth, SkyblueSmooth,
  Deepsky, Logan, Cove, Ocean, Blue, Cornblue, Meteorite, CoveSmooth, Navy, DeepskySmooth, Prussian, OceanSmooth,
  Pink, Sakura, 0xF81F, Violet, Purple, Indigo, PinkSmooth, 0x8010, Electric, VioletSmooth, PurpleSmooth, SakuraSmooth,
  White, 0xC618, PureGrey, PaleGrey, BlackOlive, LoganSmooth, OrangeSmooth, GreenGrey, WhiteSmooth, Darkgrey, EerieBlack, Black
};
static const int swatchCount = sizeof(swatches) / sizeof(swatches[0]);

static uint16_t Blend565(uint16_t a, uint16_t b, int t, int n) {
  const int u = n - t;
  return (((((a >> 11) * u + (b >> 11) * t) + n / 2) / n) << 11) |
         (((((a >> 5 & 63) * u + (b >> 5 & 63) * t) + n / 2) / n) << 5) |
         (((a & 31) * u + (b & 31) * t + n / 2) / n);
}

// The smooth colour of an ink: the hand-picked one where the theme table has it, otherwise
// a blend towards the background.
static uint16_t Smooth(uint16_t ink, uint16_t bg) {
  static const uint16_t known[][2] = {
    {Cabbage, CabbageSmooth}, {Coral, CoralSmooth}, {Crimson, CrimsonSmooth}, {Cyan, CyanSmooth}, {Cherry, CherrySmooth},
    {Deepsky, DeepskySmooth}, {Green, GreenSmooth}, {Indigo, IndigoSmooth}, {Maroon, MaroonSmooth}, {Ocean, OceanSmooth},
    {Orange, OrangeSmooth}, {Pink, PinkSmooth}, {Purple, PurpleSmooth}, {Red, RedSmooth}, {Sakura, SakuraSmooth},
    {Skyblue, SkyblueSmooth}, {Tangerine, TangerineSmooth}, {Teal, TealSmooth}, {Violet, VioletSmooth}, {Watermelon, WatermelonSmooth},
    {White, WhiteSmooth}, {Yellow, YellowSmooth}, {Yolk, YolkSmooth}, {Copper, CopperSmooth}, {Cove, CoveSmooth},
    {CrimsonDark, CrimsonDarkSmooth}, {CyanDark, CyanDarkSmooth}, {Dallas, DallasSmooth}, {Laurel, LaurelSmooth}, {Logan, LoganSmooth},
    {SakuraGrey, SakuraGreySmooth}
  };
  for (auto &k : known) if (ink == k[0]) return k[1];
  return Blend565(bg, ink, 1, 6);
}

static void Derive(Palette &p) {
  for (int i = 0; i < SMOOTHS; i++) p.rgb[ROLES + i] = Smooth(p.rgb[paired[i]], p.rgb[4]);
}

static bool Valid(const Palette &p) {
  return p.version == 1 && p.base < THEME_FACTORY;
}

static void Capture(Palette &p, byte base) {
  for (int i = 0; i < ROLES + SMOOTHS; i++) p.rgb[i] = *channels[i];
  p.base = base;
  p.version = 1;
}

// The colours of a factory theme, through doTheme().
static void BasePalette(Palette &p, byte base) {
  byte was = CurrentTheme;
  CurrentTheme = base;
  doTheme();
  Capture(p, base);
  CurrentTheme = was;
  doTheme();
}

static String SlotKey(const char* prefix, int slot) {
  return String(prefix) + String(slot);
}

void ThemeLoad() {
  Preferences prefs;
  for (int i = 0; i < THEME_SLOTS; i++) {
    strcpy(names[i], "Custom 1");
    names[i][7] = '1' + i;
    slots[i] = {};
  }
  if (prefs.begin(prefsName, true)) {
    for (int i = 0; i < THEME_SLOTS; i++) {
      Palette &p = slots[i];
      if (prefs.getBytesLength(SlotKey("slot", i).c_str()) == sizeof p && prefs.getBytes(SlotKey("slot", i).c_str(), &p, sizeof p) == sizeof p && Valid(p)) {
        Derive(p);
        prefs.getString(SlotKey("name", i).c_str(), names[i]).toCharArray(names[i], sizeof names[i]);
      } else {
        p = {};
      }
    }
    prefs.end();
  }
  if (CurrentTheme == THEME_EDITOR || !ThemeAvailable(CurrentTheme)) CurrentTheme = 0;
  shown = CurrentTheme;
}

void ThemeReset() {
  Preferences prefs;
  if (prefs.begin(prefsName)) {
    prefs.clear();
    prefs.end();
  }
}

bool ThemeAvailable(byte n) {
  if (n < THEME_FACTORY || n == THEME_EDITOR) return true;
  return n < THEME_EDITOR && Valid(slots[n - THEME_FACTORY]);
}

const char* ThemeName(byte n) {
  if (n == THEME_EDITOR) return textUI(360);
  if (n >= THEME_FACTORY && n < THEME_EDITOR) return names[n - THEME_FACTORY];
  return Theme[n < THEME_FACTORY ? n : 0];
}

byte ThemeShown() {
  return CurrentTheme == THEME_EDITOR ? shown : CurrentTheme;
}

byte ThemeBase() {
  byte n = ThemeShown();
  if (n < THEME_FACTORY) return n;
  return n < THEME_EDITOR && Valid(slots[n - THEME_FACTORY]) ? slots[n - THEME_FACTORY].base : 0;
}

void ThemeApply() {
  byte n = ThemeShown();
  if (n < THEME_FACTORY || n >= THEME_EDITOR || !Valid(slots[n - THEME_FACTORY])) return;
  const Palette &p = slots[n - THEME_FACTORY];
  for (int i = 0; i < ROLES + SMOOTHS; i++) *channels[i] = p.rgb[i];
}

void ThemeNext(bool dir) {
  do {
    CurrentTheme = (CurrentTheme + (dir ? 1 : THEME_EDITOR)) % (THEME_EDITOR + 1);
  } while (!ThemeAvailable(CurrentTheme));
  if (CurrentTheme != THEME_EDITOR) shown = CurrentTheme;
}

// Input. The buttons go through ReadButton() so the Attaky keys work too; a press is reported
// on release, short or long. On the Attaky the key poller of the main loop is called here since
// that loop does not run while the editor is open.
enum ThemeKey { TK_NONE, TK_BACK, TK_BAND, TK_HOLDBAND, TK_WIDTH, TK_HOLDWIDTH, TK_CLICK, TK_HOLDCLICK, TK_PREV, TK_NEXT, TK_TAP };
#define LONG_PRESS 700
static uint16_t tapX, tapY;
static bool finger;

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

static void Release() {
  while (Buttons()) delay(5);
  rotary = 0;
  touchrepeat = false;
  uint16_t x, y;
  finger = TouchRead(x, y);
  screensavertimer = tottimer = millis();
}

static ThemeKey Poll() {
  static int held;
  static unsigned long since;
  delay(1);
#ifdef ATTAKY
  AttakyKeyEvents();
#endif
  int b = Buttons();
  if (b == 1) {                                                                                 // MODE acts at once
    held = 0;
    Release();
    return TK_BACK;
  }
  if (held) {
    if (b) return TK_NONE;
    int k = held;
    held = 0;
    bool longpress = millis() - since >= LONG_PRESS;
    if (k == 2) return longpress ? TK_HOLDBAND : TK_BAND;
    if (k == 3) return longpress ? TK_HOLDWIDTH : TK_WIDTH;
    return longpress ? TK_HOLDCLICK : TK_CLICK;
  }
  if (b) {
    held = b;
    since = millis();
    return TK_NONE;
  }
  if (rotary) {
    int d = rotary;
    rotary = 0;
    return (d < 0) == (hardwaremodel == BASE_ILI9341) ? TK_NEXT : TK_PREV;                      // Through a list the portable models turn the other way, as in the menu
  }
  uint16_t x, y;
  if (TouchRead(x, y)) {
    if (!finger) {
      finger = true;
      tapX = x;
      tapY = y;
      return TK_TAP;
    }
  } else {
    finger = false;
  }
  return TK_NONE;
}

// Drawing helpers: the lists take the look of the menu, the other screens the colours of the
// theme on the radio.
static void Print(const String &s, int x, int y, int color, int bg) {
  tftPrint(ACENTER, s, x, y, color, bg, 16);
}

static void Tile(int x, int y, int w, int h, const String &s, bool on) {
  int bg = on ? ActiveColor : FrameColor;
  tft.fillRoundRect(x + 1, y + 1, w - 2, h - 2, 4, bg);
  tft.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 4, ActiveColor);
  Print(s, x + w / 2, y + (h - 16) / 2, on ? BackgroundColor : ActiveColor, bg);
}

// The menu header: the back hint at the left, the title at the right. The touch model has its
// back button in the corner, as in the menu.
static void Header(const String &title) {
  bool touchui = hardwaremodel == PORTABLE_TOUCH_ILI9341;
  const char* back = textUI(184);
  if (FullLineSprite.textWidth(back) + FullLineSprite.textWidth(title) > (touchui ? 284 : 296)) back = textUI(333);
  MenuLineBackground(2, false);
  FullLineSprite.setTextDatum(TL_DATUM);
  FullLineSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
  FullLineSprite.drawString(back, touchui ? 12 : 0, 2);
  FullLineSprite.setTextDatum(TR_DATUM);
  FullLineSprite.setTextColor(ActiveColor, ActiveColorSmooth, false);
  FullLineSprite.drawString(title, 304, 2);
  FullLineSprite.pushSprite(8, 4);
  if (touchui) {
    tft.fillRoundRect(4, 4, 15, 20, 3, FrameColor);
    tft.drawRoundRect(4, 4, 15, 20, 3, ActiveColor);
    tft.fillTriangle(12, 8, 8, 14, 12, 20, (ThemeBase() == 7 ? White : ActiveColor));
  }
}

// A list like a menu page: ten rows a page, on the touch model two columns of five buttons
// like its menu, at the right a value or, with a palette, the colour of the role. Returns the
// row, -1 for back.
static int Choose(const String &title, const String *labels, const String *values, int n, int pos = 0, const Palette *p = nullptr, int start = 0) {
  const int rows = 10;
  bool touchui = hardwaremodel == PORTABLE_TOUCH_ILI9341;
  int old = -1;
  auto row = [&](int i) {
    byte position = ITEM1 + ITEM_GAP * (i % rows);
    bool sample = p != nullptr, value = !sample && values != nullptr;
    if (touchui) {
      MenuButtonBackground();
      PSSprite.setTextDatum(TC_DATUM);
      PSSprite.setTextColor(ActiveColor, ActiveColorSmooth, false);
      PSSprite.drawString(labels[i], 75, sample || value ? 1 : 8);
      if (sample) {
        PSSprite.fillRect(55, 18, 40, 12, p->rgb[order[start + i]]);
        PSSprite.drawRect(55, 18, 40, 12, PrimaryColor);
      } else if (value) {
        PSSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
        PSSprite.drawString(values[i], 75, 15);
      }
      int x = position > ITEM5 ? 163 : 8, y = position * 2 - 22 - (position > ITEM5 ? 200 : 0);
      PSSprite.pushSprite(x, y);
      if (i == pos) {
        tft.drawRect(x, y, 150, 32, PrimaryColor);
        tft.drawRect(x + 1, y + 1, 148, 30, PrimaryColor);
      }
      return;
    }
    MenuLineBackground(position, i == pos);
    FullLineSprite.setTextDatum(TL_DATUM);
    FullLineSprite.setTextColor(ActiveColor, ActiveColorSmooth, false);
    FullLineSprite.drawString(labels[i], 6, 2);
    if (sample) {
      FullLineSprite.fillRect(258, 3, 40, 13, p->rgb[order[start + i]]);
      FullLineSprite.drawRect(258, 3, 40, 13, PrimaryColor);
    } else if (value) {
      FullLineSprite.setTextDatum(TR_DATUM);
      FullLineSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
      FullLineSprite.drawString(values[i], 298, 2);
    }
    FullLineSprite.pushSprite(8, 2 + position);
  };
  for (;;) {
    int page = pos / rows * rows;
    if (old < 0 || old / rows != pos / rows) {
      MenuPageBackground();
      Header(n > rows ? title + " " + String(pos / rows + 1) + "/" + String((n + rows - 1) / rows) : title);
      for (int i = page; i < page + rows && i < n; i++) row(i);
    } else if (old != pos) {
      row(old);
      row(pos);
    }
    old = pos;
    ThemeKey k = Poll();
    if (k == TK_BACK || (k == TK_TAP && tapY < ITEM1 && tapX < 160)) return -1;
    if (k == TK_CLICK) return pos;
    if (k == TK_TAP && tapY < ITEM1) k = TK_BAND;                                               // The title: next page
    if (k == TK_TAP) {
      int i = -1;
      if (touchui) {                                                                            // The two button columns of the touch menu
        int col = tapX > 8 && tapX < 158 ? 0 : tapX > 163 && tapX < 313 ? 1 : -1;
        if (col >= 0 && tapY > 38 && tapY < 230 && (tapY - 38) % 40 < 32) i = page + col * 5 + (tapY - 38) / 40;
      } else {
        i = page + (tapY - ITEM1) / ITEM_GAP;
      }
      if (i >= page && i < page + rows && i < n) return i;
    }
    if (k == TK_PREV || k == TK_NEXT) pos = (pos + n + (k == TK_NEXT ? 1 : -1)) % n;
    if (k == TK_BAND) pos = page + rows < n ? page + rows : 0;
  }
}

static bool Ask(const String &title) {
  String a[] = {textUI(344), textUI(345)};
  return Choose(title, a, nullptr, 2) == 1;
}

static String GroupName(int g) {
  return g == 3 ? String("RDS") : textUI(g < 3 ? 367 + g : 370);
}

static String FieldName(int role) {
  switch (role) {
    case 6: return textUI(368);
    case 9: return "Stereo";
    case 10: return "RDS";
    case 11: return textUI(379);
    case 16: return "AUTO BW";
    case 17: return "BAT %";
    case 7: case 8: return String("US / MP  ") + textUI(role == 7 ? 377 : 378);
    case 12: case 13: return String("S  ") + textUI(role == 12 ? 377 : 378);
    case 14: case 15: return String("A  ") + textUI(role == 14 ? 377 : 378);
    case 18: case 19: return String("Wi-Fi  ") + textUI(role == 19 ? 377 : 378);
    case 20: case 21: return String("RDS  ") + textUI(role == 21 ? 377 : 378);
  }
  return textUI(371 + role);                                                                    // Primary, Secondary, Frame, Inactive, Background, Active
}

// A mock-up of the main screen in the top half with sample data, the role under edit framed.
// With a role given only the elements that show that role are drawn again, in place, so the
// rest of the picture stands still; -1 draws the whole picture.
static void Preview(const Palette &p, int sel, int role = -1) {
  const uint16_t *c = p.rgb;
  const int bg = c[4];
  bool full = role < 0 || role == 4;
  auto need = [&](int a, int b = -1, int d = -1) { return full || role == a || role == b || role == d; };
  auto focus = [&](int id, int x, int y, int w, int h) {
    if (id != sel) return;
    tft.drawRect(x, y, w, h, White);
    tft.drawRect(x + 1, y + 1, w - 2, h - 2, Black);
  };
  auto text = [&](int8_t align, const char* s, int x, int y, int id, uint8_t size) {
    tftPrint(align, s, x, y, c[id], Smooth(c[id], bg), size);
  };
  auto badge = [&](int x, int y, int w, const char* name, int id) {
    tft.fillRoundRect(x, y, w, 18, 2, c[id]);
    tftPrint(ACENTER, name, x + w / 2, y + 2, bg, c[id], 16);
  };
  if (full) tft.fillRect(0, 0, 320, 120, bg);
  if (need(2)) {                                                                                // Frame: dividers of the top bar and the band lines
    for (int x : {30, 66, 105, 162, 248}) tft.drawFastVLine(x, 0, 31, c[2]);
    tft.drawFastHLine(0, 30, 320, c[2]);
    tft.drawFastHLine(0, 100, 320, c[2]);
    if (sel != 2) tft.drawRect(0, 0, 320, 120, c[2]);                                           // The focus frame covers the outline while it is edited
  }
  if (need(3)) {
    tft.fillTriangle(3, 3, 12, 15, 3, 27, c[3]);
    tft.fillTriangle(27, 3, 18, 15, 27, 27, c[3]);
  }
  if (need(8)) tft.fillCircle(15, 15, 3, c[8]);
  int oldBg = BackgroundColor;
  BackgroundColor = bg;
  if (need(9)) drawIcon(32, 5, Stereo, 32, 22, c[9]);
  if (need(10)) drawIcon(68, 5, RDSLogo, 35, 22, c[10]);
  if (need(3)) drawIcon(249, 4, Speaker, 28, 24, c[3]);
  if (sel == 18 || sel == 19) {
    if (need(18, 19)) drawIcon(282, 3, sel == 18 ? WiFi2 : WiFi4, 30, 25, c[sel]);
  } else {
    if (need(5)) {
      tft.drawRoundRect(277, 6, 37, 20, 2, c[5]);
      tft.fillRoundRect(313, 13, 4, 6, 2, c[5]);
    }
    if (need(17)) text(ALEFT, "93%", 279, 9, 17, 16);
  }
  BackgroundColor = oldBg;
  if (need(16)) text(ARIGHT, "236", 203, 4, 16, 28);
  if (need(5)) text(ALEFT, "kHz", 205, 4, 5, 28);
  if (need(0)) {
    text(ACENTER, "20:38", 133, 1, 0, 16);
    text(ACENTER, "13-12-26", 133, 15, 0, 16);
    text(ALEFT, "FM", 68, 31, 0, 16);
  }
  if (need(6)) {
    LoadFrequencyFont();
    FrequencySprite.fillSprite(bg);
    FrequencySprite.setTextDatum(TR_DATUM);
    FrequencySprite.setTextColor(c[6], Smooth(c[6], bg), false);
    FrequencySprite.drawString("101.60 ", 218, -6);
    FrequencySprite.pushSprite(46, 46);
    FrequencySprite.unloadFont();
  }
  if (need(1)) {
    badge(2, 36, 40, "MAN", 1);
    badge(248, 36, 69, "AUTO BW", 1);
    badge(248, 57, 32, "iMS", 1);
    badge(285, 57, 32, "EQ", 1);
  }
  if (need(3)) {
    badge(2, 58, 40, "AUTO", 3);
    badge(2, 80, 40, "MEM", 3);
  }
  if (need(5)) text(ALEFT, "MHz", 258, 76, 5, 28);
  if (sel == 10 || sel == 11 || sel == 20 || sel == 21) {                                       // The RDS row with the quality bar
    int ink = sel == 11 ? 11 : 10;
    if (need(5)) {
      text(ALEFT, "PI:", 2, 102, 5, 16);
      text(ALEFT, "PS:", 80, 102, 5, 16);
    }
    if (need(ink)) {
      text(ALEFT, "10B6", 28, 102, ink, 16);
      text(ALEFT, "*LEGEND*", 107, 102, ink, 16);
    }
    if (need(20, 21, 3)) for (int i = 0; i < 4; i++) tft.fillRoundRect(187 + 6 * i, 113 - i * 4, 4, 5 + i * 4, 2, sel == 20 && i >= 2 ? c[3] : c[sel == 20 ? 20 : 21]);
  } else {                                                                                      // The signal or modulation bar with the quality values
    int id = (sel == 14 || sel == 15) ? 14 : 12;
    if (need(5)) {
      Print(id == 14 ? "A" : "S", 7, 101, c[5], bg);
      tft.drawFastHLine(16, 114, 173, c[5]);
      text(ALEFT, "US:", 197, 102, 5, 16);
      text(ALEFT, "MP:", 258, 102, 5, 16);
    }
    if (need(id + 1)) tft.fillRect(16, 103, 103, 9, c[id + 1]);
    if (need(id)) tft.fillRect(119, 103, 70, 9, c[id]);
    if (need(7)) text(ARIGHT, "24%", 254, 102, 7, 16);
    if (need(8)) text(ARIGHT, "2%", 315, 102, 8, 16);
  }
  if (!full) return;                                                                            // The focus frame stands still, nothing below it moved
  focus(9, 31, 2, 34, 27);
  focus(10, 67, 2, 37, 27);
  focus(16, 163, 1, 42, 29);
  for (int i : {17, 18, 19}) focus(i, 277, 2, 41, 27);
  focus(0, 65, 31, 31, 18);
  focus(1, 247, 35, 71, 20);
  focus(3, 1, 57, 42, 42);
  focus(5, 251, 76, 67, 24);
  focus(6, 45, 45, 202, 52);
  focus(11, 26, 101, 51, 18);
  for (int i : {20, 21}) focus(i, 184, 100, 28, 20);
  focus(sel == 14 || sel == 15 ? 14 : 12, 118, 101, 72, 13);
  focus(sel == 14 || sel == 15 ? 15 : 13, 15, 101, 105, 13);
  focus(7, 225, 101, 32, 18);
  focus(8, 286, 101, 32, 18);
  focus(2, 0, 0, 320, 120);
  focus(4, 2, 31, 316, 68);
}

// One role: the preview on top, below it the swatch pages or the RGB sliders. BW switches
// between the two, BAND turns the swatch page or picks the slider, the encoder moves, its
// push keeps the colour and MODE drops the change. Only what changed is redrawn.
static void EditField(Palette &p, int id) {
  uint16_t &v = p.rgb[id], original = v;
  int sw = 0, axis = 0, rgb[3] = {};
  for (int i = 0; i < swatchCount; i++) if (swatches[i] == v) sw = i;
  bool fine = false;
  auto unpack = [&]() {
    rgb[0] = (v >> 11) * 255 / 31;
    rgb[1] = (v >> 5 & 63) * 255 / 63;
    rgb[2] = (v & 31) * 255 / 31;
  };
  auto value = [&]() {                                                                          // Hex code and sample of the colour
    char hex[8];
    snprintf(hex, sizeof hex, "#%04X", unsigned(v));
    tft.fillRect(200, 121, 76, 18, BackgroundColor);
    tftPrint(ARIGHT, hex, 270, 123, PrimaryColor, PrimaryColorSmooth, 16);
    tft.fillRect(278, 122, 37, 18, v);
    tft.drawRect(278, 122, 37, 18, PrimaryColor);
  };
  auto swatch = [&](int n) {                                                                    // One tile of the current page
    int i = n % 12, x = 24 + (i % 6) * 46, y = 143 + i / 6 * 31;
    tft.fillRect(x, y, 45, 30, BackgroundColor);
    if (n >= swatchCount) return;
    tft.fillRect(x + 3, y + 3, 39, 24, swatches[n]);
    tft.drawRect(x + 2, y + 2, 41, 26, sw == n ? White : GreyoutColor);
    if (sw == n) tft.drawRect(x, y, 45, 30, ActiveColor);
  };
  auto page = [&]() {
    tft.fillRect(1, 141, 318, 66, BackgroundColor);
    for (int i = 0; i < 12; i++) swatch(sw / 12 * 12 + i);
    Print("<", 11, 165, PrimaryColor, BackgroundColor);
    Print(">", 308, 165, PrimaryColor, BackgroundColor);
    Print(String(sw / 12 + 1) + "/" + String((swatchCount + 11) / 12), 11, 187, ActiveColor, BackgroundColor);
  };
  auto slider = [&](int i) {
    int y = 143 + i * 21;
    tft.fillRect(1, y - 2, 318, 21, BackgroundColor);
    Print(String("RGB"[i]) + " " + rgb[i], 34, y, i == axis ? ActiveColor : PrimaryColor, BackgroundColor);
    tft.fillRect(72, y + 3, 242, 12, FrameColor);
    tft.fillRect(72, y + 3, rgb[i] * 242 / 255, 12, i == 0 ? Red : i == 1 ? Green : Blue);
    if (i == axis) tft.drawRect(70, y + 1, 246, 16, ActiveColor);
  };
  auto mode = [&]() {                                                                           // Swatches or sliders, with the key tile that toggles them
    if (fine) {
      tft.fillRect(1, 141, 318, 66, BackgroundColor);
      for (int i = 0; i < 3; i++) slider(i);
    } else {
      page();
    }
    Tile(69, 207, 159, 33, fine ? textUI(380) : "RGB", false);
  };
  unpack();
  Preview(p, id);
  tft.fillRect(0, 120, 320, 120, BackgroundColor);
  tft.drawRect(0, 120, 320, 120, FrameColor);
  tftPrint(ALEFT, FieldName(id), 5, 123, ActiveColor, ActiveColorSmooth, 16);
  value();
  Tile(0, 207, 69, 33, "X", false);
  Tile(228, 207, 92, 33, "OK", true);
  mode();
  for (;;) {
    ThemeKey k = Poll();
    if (k == TK_NONE) continue;
    if (k == TK_BACK || (k == TK_TAP && tapY >= 207 && tapX < 69)) {
      v = original;
      return;
    }
    if (k == TK_CLICK || (k == TK_TAP && tapY >= 207 && tapX >= 228)) return;
    if (k == TK_WIDTH || (k == TK_TAP && tapY >= 207)) {
      fine = !fine;
      unpack();
      mode();
      continue;
    }
    if (k == TK_TAP && tapY < 143) continue;
    int d = k == TK_NEXT ? 1 : k == TK_PREV ? -1 : 0;
    uint16_t was = v;
    if (fine) {
      if (hardwaremodel != BASE_ILI9341) d = -d;                                                // A value goes the same way on every model, as in the menu
      int oldaxis = axis;
      if (k == TK_BAND) axis = (axis + 1) % 3;
      if (k == TK_TAP) {
        axis = constrain((int(tapY) - 143) / 21, 0, 2);
        if (tapX >= 70) rgb[axis] = constrain((int(tapX) - 72) * 255 / 241, 0, 255);
      }
      rgb[axis] = constrain(rgb[axis] + d * (axis == 1 ? 4 : 8), 0, 255);                     // One native RGB565 level per click
      v = (rgb[0] >> 3) << 11 | (rgb[1] >> 2) << 5 | (rgb[2] >> 3);
      if (oldaxis != axis) slider(oldaxis);
      slider(axis);
    } else {
      int oldsw = sw;
      if (k == TK_BAND || (k == TK_TAP && tapX >= 300)) {
        sw = (sw / 12 + 1) * 12 >= swatchCount ? 0 : (sw / 12 + 1) * 12;
      } else if (k == TK_TAP && tapX < 24) {
        sw = sw < 12 ? (swatchCount - 1) / 12 * 12 : (sw / 12 - 1) * 12;
      } else if (k == TK_TAP) {
        int n = (sw / 12) * 12 + (tapY - 143) / 31 * 6 + (tapX - 24) / 46;
        if (n >= swatchCount || tapY >= 205) continue;
        sw = n;
      } else if (d) {
        sw = (sw + swatchCount + d) % swatchCount;
      } else {
        continue;
      }
      v = swatches[sw];
      if (oldsw / 12 != sw / 12) {
        page();
      } else if (oldsw != sw) {
        swatch(oldsw);
        swatch(sw);
      }
    }
    if (v != was) {
      value();
      Preview(p, id, id);
    }
  }
}

// The name of a theme on an on-screen keyboard: the encoder walks the keys, its push types
// one, BAND deletes, a long BAND switches case, BW keeps the name and MODE drops it.
static void Rename(String &name) {
  bool lower = false, replace = true;
  String draft = name;
  int pos = 0, old = -1;
  MenuPageBackground();
  for (;;) {
    const char *chars = lower ? "abcdefghijklmnopqrstuvwxyz0123456789 -_." : "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_.";
    if (old != pos) {
      Header(draft);
      for (int i = 0; i < 40; i++) {
        if (old < 0 || i == old || i == pos) Tile(i % 8 * 40, 32 + i / 8 * 34, 40, 34, chars[i] == ' ' ? String("SP") : String(chars[i]), i == pos);
      }
      Tile(0, 202, 80, 38, "X", false);
      Tile(80, 202, 80, 38, "Aa", lower);
      Tile(160, 202, 80, 38, "DEL", false);
      Tile(240, 202, 80, 38, "OK", true);
      old = pos;
    }
    ThemeKey k = Poll();
    if (k == TK_BACK || (k == TK_TAP && (tapY < 32 || (tapY >= 202 && tapX < 80)))) return;
    if (k == TK_NEXT || k == TK_PREV) {
      pos = (pos + (k == TK_NEXT ? 1 : 39)) % 40;
      continue;
    }
    if (k == TK_HOLDBAND || (k == TK_TAP && tapY >= 202 && tapX >= 80 && tapX < 160)) {
      lower = !lower;
      old = -1;
      continue;
    }
    if (k == TK_WIDTH || k == TK_HOLDCLICK || (k == TK_TAP && tapY >= 202 && tapX >= 240)) {
      draft.trim();
      if (draft.length()) name = draft;
      return;
    }
    if (k == TK_BAND || (k == TK_TAP && tapY >= 202)) {
      if (draft.length()) draft.remove(draft.length() - 1);
      replace = false;
      old = -1;
    } else if (k == TK_CLICK || k == TK_TAP) {
      if (k == TK_TAP) pos = (tapY - 32) / 34 * 8 + tapX / 40;
      if (replace) draft = "";
      replace = false;
      if (draft.length() < NAME_MAX) draft += chars[pos];
      old = -1;
    }
  }
}

static bool Store(int index, const Palette &p, const String &title) {
  Preferences prefs;
  if (!prefs.begin(prefsName)) return false;
  bool ok = prefs.putBytes(SlotKey("slot", index).c_str(), &p, sizeof p) == sizeof p && prefs.putString(SlotKey("name", index).c_str(), title);
  prefs.end();
  return ok;
}

static void Forget(int index) {
  Preferences prefs;
  if (prefs.begin(prefsName)) {
    prefs.remove(SlotKey("slot", index).c_str());
    prefs.remove(SlotKey("name", index).c_str());
    prefs.end();
  }
  slots[index] = {};
  strcpy(names[index], "Custom 1");
  names[index][7] = '1' + index;
}

static void SaveCurrentTheme() {
  EEPROM.writeByte(EE_BYTE_CURRENTTHEME, CurrentTheme);
  EEPROM.commit();
}

// New, Edit or Delete a slot. A new theme starts from a factory theme; editing walks the
// groups of roles, the name and the save and reset rows.
static void Editor() {
  themeeditor = true;
  Release();
  for (;;) {
    String actions[] = {textUI(364), textUI(365), textUI(366)};
    int action = Choose(textUI(360), actions, nullptr, 3);
    if (action < 0) break;
    String options[THEME_FACTORY], values[THEME_SLOTS];
    int slotlist[THEME_SLOTS], n = 0;
    for (int i = 0; i < THEME_SLOTS; i++) {
      if (Valid(slots[i]) == (action != 0)) {
        slotlist[n] = i;
        options[n] = names[i];
        values[n++] = action ? Theme[slots[i].base] : textUI(382);
      }
    }
    if (!n) {                                                                                   // Nothing to edit, or no free slot
      String hint[] = {action ? textUI(382) : textUI(366)};
      Choose(textUI(360), hint, nullptr, 1);
      continue;
    }
    int pos = Choose(actions[action], options, values, n);
    if (pos < 0) continue;
    int index = slotlist[pos];
    String title = names[index];
    if (action == 2) {
      if (!Ask(String(textUI(366)) + " " + title + "?")) continue;
      Forget(index);
      if (CurrentTheme == THEME_FACTORY + index) {
        CurrentTheme = 0;
        doTheme();
        SaveCurrentTheme();
      }
      cueConfirm();
      break;
    }
    Palette work = slots[index];
    if (action == 0) {
      for (int i = 0; i < THEME_FACTORY; i++) options[i] = Theme[i];
      int base = Choose(textUI(363), options, nullptr, THEME_FACTORY, ThemeShown() < THEME_FACTORY ? ThemeShown() : 0);
      if (base < 0) continue;
      BasePalette(work, base);
    }
    Palette original = work;
    int group = 0;
    for (;;) {
      for (int i = 0; i < 5; i++) options[i] = GroupName(i);
      options[5] = textUI(383);
      options[6] = textUI(362);
      options[7] = textUI(361);
      int choice = Choose(title, options, nullptr, 8, group);
      if (choice < 0) {
        if ((title == names[index] && !memcmp(&work, &original, sizeof work)) || Ask(String(textUI(381)) + "?")) break;
        continue;
      }
      group = choice;
      if (group == 5) {
        Rename(title);
        continue;
      }
      if (group == 6) {
        if (Ask(String(textUI(362)) + "?")) BasePalette(work, work.base);
        continue;
      }
      if (group == 7) {
        Derive(work);
        if (!Store(index, work, title)) {
          cueError();
          String error[] = {"NVS !"};
          Choose(textUI(361), error, nullptr, 1);
          continue;
        }
        title.toCharArray(names[index], sizeof names[index]);
        slots[index] = work;
        CurrentTheme = THEME_FACTORY + index;
        doTheme();
        SaveCurrentTheme();
        cueConfirm();
        Release();
        themeeditor = false;
        return;
      }
      int start = groupStart[group], size = groupStart[group + 1] - start, field = 0;
      for (int i = 0; i < size; i++) options[i] = FieldName(order[start + i]);
      while ((field = Choose(GroupName(group), options, nullptr, size, field, &work, start)) >= 0) EditField(work, order[start + field]);
    }
  }
  Release();
  themeeditor = false;
}

void ThemeMenuLeave() {
  if (CurrentTheme != THEME_EDITOR) return;
  CurrentTheme = shown;
  doTheme();
}

bool ThemeMenuClose() {
  if (CurrentTheme != THEME_EDITOR) return false;
  CurrentTheme = shown;
  cueOpen();
  Editor();
  shown = CurrentTheme;
  doTheme();
  return true;
}
