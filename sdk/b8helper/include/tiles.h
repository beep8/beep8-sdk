/**
 * @file tiles.h
 * @brief A ready-made set of 8x8 background tiles, for apps that want a
 *        tilemap without drawing one.
 *
 * BEEP-8's BG layers take their pixels from a pattern bank in video memory,
 * which normally means a sprite sheet (see pico8.h's lsp()). That is a hard
 * requirement for a game that only wants flat terrain -- a maze, a brick wall,
 * a board -- so this header ships a stock bank of 24 tiles and loads it into a
 * region of VRAM reserved for it. It is the tile counterpart of sound.h's
 * SFX_* presets: pick one by name, no assets, no artwork.
 *
 * The bank occupies VRAM cells (16..31, 48..63), which is sprite-bank number
 * @ref tiles::BANK. That number is what pico8::mset() wants as its `bank`
 * argument, and what pico8::sprb() wants if you would rather draw a tile as a
 * sprite. Nothing else uses that region: sprite banks 0-3 sit at cell rows
 * 0-15 and the built-in font at (32..47, 48..63).
 *
 * @code
 *   #include <pico8.h>
 *   #include <tiles.h>
 *   using namespace pico8;
 *
 *   void _init() override {
 *     tiles::Load();                       // once; safe to call again
 *     mapsetup(TILES_16, TILES_32);
 *     for (int y = 0; y < 32; y++)
 *       for (int x = 0; x < 16; x++)
 *         mset(x, y, tiles::BRICK, tiles::BANK);
 *   }
 *   void _draw() override { cls(BLACK); setz(10); map(0, 0); setz(8); }
 * @endcode
 *
 * Colour 0 is transparent in tile pixels, so a tile with transparent areas
 * (COIN, HEART, LADDER ...) shows whatever is drawn behind it -- put a terrain
 * tile on another BG layer underneath, or let cls() show through.
 */
#pragma once

namespace tiles {

  /// The sprite-bank number this set is loaded into. Pass it to
  /// pico8::mset(x, y, tile, tiles::BANK) or pico8::sprb(tiles::BANK, tile, ...).
  enum { BANK = 13 };

  /// Tile ids, i.e. the `v` argument of pico8::mset().
  enum Tile {
    // --- terrain and structure -------------------------------------------
    BLANK   =  0,  ///< Fully transparent -- the background of a tiled screen.
    SOLID   =  1,  ///< Flat light grey. The neutral block; recolour with pal().
    BRICK   =  2,  ///< Offset brickwork, brown with grey mortar.
    STONE   =  3,  ///< A cut stone block with a bevelled edge.
    DIRT    =  4,  ///< Packed earth with specks.
    GRASS   =  5,  ///< Grass, with blades along the top edge.
    WATER   =  6,  ///< Water with two ripple lines.
    SAND    =  7,  ///< Pale sand with grains.
    WOOD    =  8,  ///< Horizontal wooden planks.
    METAL   =  9,  ///< A riveted metal plate.
    ROCK    = 10,  ///< Rough dark rock.
    BUSH    = 11,  ///< A leafy green clump.
    LADDER  = 12,  ///< A ladder, transparent between the rungs.
    SPIKE   = 13,  ///< Upward spikes standing on a floor line.
    DITHER  = 14,  ///< 50% checkerboard, for shadow and fog.
    FLAG    = 15,  ///< A goal flag on a pole.

    // --- objects ----------------------------------------------------------
    COIN    = 16,  ///< A gold coin.
    GEM     = 17,  ///< A cut blue gem.
    KEY     = 18,  ///< A key.
    DOOR    = 19,  ///< A closed door with a handle.
    CHEST   = 20,  ///< A treasure chest.
    HEART   = 21,  ///< A heart -- life, health.
    STAR    = 22,  ///< A five-pointed star.
    BOMB    = 23,  ///< A bomb with a lit fuse.

    // --- added later ------------------------------------------------------
    // An id is part of this header's contract (a game may have written one
    // into savedata, and Art() takes one), so new tiles go on the end rather
    // than into the group they belong to.
    GRID    = 24,  ///< One empty board cell: a line along the top and left
                   ///< edges only, so tiled cells share a 1px lattice.
    PLATFORM= 25,  ///< A thin slab at the top of the cell, empty below — the
                   ///< one-way floor a platformer stands on.
    STARS   = 26,  ///< Three stars on transparent. SCATTER it over a mostly
                   ///< BLANK layer; a screen filled with it is a haze.
    CLOUD   = 27,  ///< A flat-bottomed white cloud.
    TREE    = 28,  ///< A tree with a trunk — scenery and obstacle.
    LAVA    = 29,  ///< The dangerous twin of WATER.
    CRATE   = 30,  ///< A framed wooden box — pushable, breakable.
    TARGET  = 31,  ///< Four corner marks around an empty middle: the place a
                   ///< crate goes, a checkpoint, a landing pad.

    COUNT   = 32   ///< Number of tiles (not a tile).
  };

  /**
   * Upload the tile set to its VRAM region. Call once from _init(), before
   * any mset() that names one of these tiles. Unlike pico8::lsp(), calling
   * this twice is harmless -- the second call returns immediately -- so it is
   * safe on a restart path.
   */
  void Load();

  /**
   * The 64-character pixel string for one tile: 8 rows of 8, one hex digit
   * per pixel, the digit being the palette index (0 = transparent). Returns
   * nullptr for an out-of-range id. Useful to copy a preset into your own
   * bank and retouch it.
   */
  const char* Art( int tile );

}
