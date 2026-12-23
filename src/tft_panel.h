#ifndef TFT_PANEL_H
#define TFT_PANEL_H
#include <TFT_eSPI.h>

// Fonts shared by the display and the sprites, see tft_panel.cpp
void LoadSharedFont(TFT_eSPI &target, const uint8_t *font);
void UnloadSharedFont(TFT_eSPI &target);

// The sprites of the main screen take their memory from one block that is reserved first thing at the start, where
// there is still room in one piece. When they are all given back that block is free as a whole, which a decoder
// that needs 45 kB in one piece (PNG) can then use; plain calloc() puts the sprites in different corners of the heap
class FontSprite : public TFT_eSprite {
  public:
    using TFT_eSprite::TFT_eSprite;
    void loadFont(const uint8_t *font) { LoadSharedFont(*this, font); }
    void unloadFont() { UnloadSharedFont(*this); }
    void *createSpriteArena(int16_t w, int16_t h);                                              // From the block, else from the heap
    void deleteSprite();
    static void ArenaInit(size_t bytes);
    static void *ArenaFree(size_t bytes);                                                       // The block when no sprite is in it, else nullptr
  private:
    bool fromArena = false;
};

// The panel size is a runtime setting (Main settings -> Device -> ARS display), so this
// subclass exposes what TFT_eSPI only accepts in its constructor. Standard panels are
// 240 x 320 (landscape at rotation 3 / 1, BGR); the ARS panel is 320 x 240 (landscape
// at rotation 0 / 2, RGB).
class TFTPanel : public TFT_eSPI {
  public:
    using TFT_eSPI::TFT_eSPI;
    void loadFont(const uint8_t *font) { LoadSharedFont(*this, font); }
    void unloadFont() { UnloadSharedFont(*this); }
    void setPanelSize(int16_t w, int16_t h) {
      _init_width = _width = w;
      _init_height = _height = h;
      resetViewport();
    }
};
#endif
