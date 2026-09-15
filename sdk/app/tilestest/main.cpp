// Round-trip check for <tiles.h> after the 2026-09-16 additions: every one of
// the 32 names exists, Art() returns 64 valid characters for each and nullptr
// past the end, and the whole set is visible on screen at once so the new art
// can be judged by eye. Two BG layers: the set on BG_0, a GRASS floor on BG_1
// behind it, so the transparent tiles (GRID, TARGET, STARS, PLATFORM) show what
// they actually look like in use.
#include <pico8.h>
#include <tiles.h>
#include <string.h>
using namespace pico8;

static const char* NAME[tiles::COUNT] = {
  "BLANK","SOLID","BRICK","STONE","DIRT","GRASS","WATER","SAND",
  "WOOD","METAL","ROCK","BUSH","LADDER","SPIKE","DITHER","FLAG",
  "COIN","GEM","KEY","DOOR","CHEST","HEART","STAR","BOMB",
  "GRID","PLATFORM","STARS","CLOUD","TREE","LAVA","CRATE","TARGET",
};

class App : public Pico8 {
public:
  int sel;
  int badart;      // tiles whose Art() string is not 64 hex characters
  bool tailnull;   // Art(COUNT) must be nullptr

  void _init() override {
    sel = 0;
    tiles::Load();

    // Check the art table from the app's side of the header.
    badart = 0;
    for (int i = 0; i < tiles::COUNT; i++) {
      const char* a = tiles::Art(i);
      if (!a || strlen(a) != 64) { badart++; continue; }
      for (int k = 0; k < 64; k++) {
        const char c = a[k];
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!hex) { badart++; break; }
      }
    }
    tailnull = (tiles::Art(tiles::COUNT) == nullptr) && (tiles::Art(-1) == nullptr);

    // BG_1: a floor behind everything, so transparent tiles read correctly.
    mapsetup(TILES_16, TILES_32, std::nullopt,
             B8_PPU_BG_WRAP_CLAMP, B8_PPU_BG_WRAP_CLAMP, BG_1);
    for (int y = 0; y < 32; y++)
      for (int x = 0; x < 16; x++)
        mset(x, y, tiles::GRASS, tiles::BANK, BG_1);

    // BG_0: all 32 tiles, one per cell, on a 4-wide grid with a gap between.
    mapsetup(TILES_16, TILES_32);
    for (int y = 0; y < 32; y++)
      for (int x = 0; x < 16; x++) mset(x, y, tiles::BLANK, tiles::BANK);
    for (int i = 0; i < tiles::COUNT; i++)
      mset(2 + (i & 3) * 3, 4 + (i >> 2) * 2, (u8)i, tiles::BANK);
  }

  void _update() override {
    if (btnp(BUTTON_LEFT)  && sel > 0)                sel--;
    if (btnp(BUTTON_RIGHT) && sel < tiles::COUNT - 1) sel++;
    if (btnp(BUTTON_UP)    && sel >= 4)               sel -= 4;
    if (btnp(BUTTON_DOWN)  && sel < tiles::COUNT - 4) sel += 4;
  }

  void _draw() override {
    cls(DARK_BLUE);
    const int z = setz(11);
    map(0, 0, BG_1);
    setz(10);
    map(0, 0, BG_0);
    setz(z);

    scursor(2, 2, WHITE);
    sprint("TILES %d", (int)tiles::COUNT);
    scursor(64, 2, badart ? RED : GREEN);
    sprint("ART %d %s", badart, tailnull ? "OK" : "BAD");

    // Frame the selected tile and name it.
    const int cx = (2 + (sel & 3) * 3) * 8, cy = (4 + (sel >> 2) * 2) * 8;
    rect(cx - 1, cy - 1, cx + 9, cy + 9, YELLOW);
    scursor(2, 226, YELLOW);
    sprint("%d %s", sel, NAME[sel]);
  }
};

int main(){ App app; app.run(); return 0; }
