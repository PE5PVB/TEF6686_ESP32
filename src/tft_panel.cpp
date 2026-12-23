#include "tft_panel.h"

// TFT_eSPI keeps a table with the sizes of every glyph in RAM for each font it loads, 8.4 kB for the
// normal fonts, and every sprite loads its own. With Wi-Fi on there is no room for that. Here the
// display and the sprites that use the same font share one table; the last one to let go frees it.

struct SharedFont {
  const uint8_t *font;
  uint8_t users;
  TFT_eSPI::fontMetrics metrics;
  uint16_t *unicode;
  uint8_t *height, *width, *advance;
  int16_t *dY;
  int8_t *dX;
  uint32_t *bitmap;
};

static SharedFont shared[6];

void LoadSharedFont(TFT_eSPI &target, const uint8_t *font) {
  if (font == nullptr) return;
  if (target.fontLoaded) UnloadSharedFont(target);

  SharedFont *slot = nullptr;
  for (SharedFont &entry : shared) {
    if (entry.users && entry.font == font) {
      target.gFont = entry.metrics;
      target.gUnicode = entry.unicode;
      target.gHeight = entry.height;
      target.gWidth = entry.width;
      target.gxAdvance = entry.advance;
      target.gdY = entry.dY;
      target.gdX = entry.dX;
      target.gBitmap = entry.bitmap;
      target.fontLoaded = true;
#ifdef FONT_FS_AVAILABLE
      target.fs_font = false;                                       // It starts as true and only loadFont() clears it
#endif
      entry.users++;
      return;
    }
    if (!entry.users) slot = &entry;
  }

  // The library does not check if it gets its memory. A text in the small built-in font is better than a restart
  uint32_t count = font[2] << 8 | font[3];
  if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < count * 4 || heap_caps_get_free_size(MALLOC_CAP_8BIT) < count * 12 + 512) return;

  target.loadFont(font);
  // The places of the bitmaps are whole words, so they can live in the memory that only takes those (see rft.cpp)
  uint32_t *places = target.gBitmap ? (uint32_t *)heap_caps_malloc(count * 4, MALLOC_CAP_EXEC | MALLOC_CAP_32BIT) : nullptr;
  if (places) {
    for (uint32_t i = 0; i < count; i++) places[i] = target.gBitmap[i];
    free(target.gBitmap);
    target.gBitmap = places;
  }
  if (slot) *slot = {font, 1, target.gFont, target.gUnicode, target.gHeight, target.gWidth, target.gxAdvance, target.gdY, target.gdX, target.gBitmap};
}

void UnloadSharedFont(TFT_eSPI &target) {
  for (SharedFont &entry : shared) {
    if (!entry.users || entry.unicode != target.gUnicode) continue;
    if (--entry.users) {                                            // Still in use: only let go of it
      target.gUnicode = nullptr;
      target.gHeight = target.gWidth = target.gxAdvance = nullptr;
      target.gdY = nullptr;
      target.gdX = nullptr;
      target.gBitmap = nullptr;
    }
    break;
  }
  target.unloadFont();
}

// ---- The block of the main screen sprites ----
static uint8_t *arenaBase = nullptr;
static size_t arenaSize = 0, arenaUsed = 0;
static int arenaLive = 0;

void FontSprite::ArenaInit(size_t bytes) {
  if (arenaBase) return;
  arenaBase = (uint8_t *) heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
  arenaSize = arenaBase ? bytes : 0;
}

void *FontSprite::ArenaFree(size_t bytes) {
  return (arenaBase && arenaLive == 0 && bytes <= arenaSize) ? arenaBase : nullptr;
}

void *FontSprite::createSpriteArena(int16_t w, int16_t h) {
  if (_created) return _img8_1;
  const size_t size = (((size_t) w * h * 2 + 2) + 3) & ~(size_t) 3;
  if (_bpp != 16 || w < 1 || h < 1 || !arenaBase || arenaUsed + size > arenaSize) return createSprite(w, h);
  _iwidth = _dwidth = _bitwidth = w;                                                            // As TFT_eSprite::createSprite() does it
  _iheight = _dheight = h;
  cursor_x = 0;
  cursor_y = 0;
  _sx = 0;
  _sy = 0;
  _sw = w;
  _sh = h;
  _scolor = TFT_BLACK;
  _img8 = arenaBase + arenaUsed;
  memset(_img8, 0, size);
  arenaUsed += size;
  arenaLive++;
  _img8_1 = _img8;
  _img8_2 = _img8;
  _img = (uint16_t *) _img8;
  _img4 = _img8;
  _created = true;
  fromArena = true;
  rotation = 0;
  setViewport(0, 0, _dwidth, _dheight);
  setPivot(_iwidth / 2, _iheight / 2);
  return _img8_1;
}

void FontSprite::deleteSprite() {
  if (!(_created && fromArena)) {
    TFT_eSprite::deleteSprite();
    return;
  }
  fromArena = false;
  _img8 = nullptr;
  _created = false;
  _vpOoB = true;
  if (--arenaLive == 0) arenaUsed = 0;                                                          // All back: the block is free as a whole
}
