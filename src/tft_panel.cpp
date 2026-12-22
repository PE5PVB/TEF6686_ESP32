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
