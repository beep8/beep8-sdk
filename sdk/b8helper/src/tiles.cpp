/**
 * @file tiles.cpp
 * @brief The stock 8x8 tile set declared in tiles.h.
 *
 * The artwork is kept in the same notation the tiles are documented in: 8 rows
 * of 8 characters, one hex digit per pixel, the digit being the palette index
 * (0 = transparent). That costs 64 bytes of .rodata per tile against 32 for
 * packed 4bpp, which is a cheap price for art that can be read and edited in
 * place, and it is the notation app authors are pointed at when they want to
 * draw their own.
 *
 * Upload follows fontdata.cpp exactly: expand into a staging 128x128 4bpp
 * image, hand it to the PPU with one b8PpuLoadimg, free the staging buffer.
 * The destination is fixed at cell (16,48) -- sprite bank tiles::BANK -- which
 * is clear of sprite banks 0-3 (cell rows 0-15) and of the font at (32,48).
 */
#include <b8/type.h>
#include <b8/ppu.h>
#include <b8/assert.h>
#include <malloc.h>
#include <sublibc.h>
#include <tiles.h>

namespace {

// Palette indices used below, for readability:
//   0 transparent  1 dark blue   2 dark purple  3 dark green
//   4 brown        5 dark grey   6 light grey   7 white
//   8 red          9 orange      a yellow       b green
//   c blue         d lavender    e pink         f light peach
const char* const _art[ tiles::COUNT ] = {

  /* BLANK  */ "00000000" "00000000" "00000000" "00000000"
               "00000000" "00000000" "00000000" "00000000",

  /* SOLID  */ "66666666" "66666666" "66666666" "66666666"
               "66666666" "66666666" "66666666" "66666666",

  /* BRICK  */ "44444445" "44444445" "44444445" "55555555"
               "44544444" "44544444" "44544444" "55555555",

  /* STONE  */ "66666665" "6ffffff5" "6f666665" "6f666665"
               "6f666665" "6f666665" "65555555" "55555555",

  /* DIRT   */ "44444444" "45444454" "44444444" "44454444"
               "44444445" "45444444" "44444544" "44444444",

  /* GRASS  */ "3b3bb3b3" "bbbbbbbb" "3bb3b3bb" "33b33b33"
               "33333333" "34333433" "33333333" "33433343",

  /* WATER  */ "1cc1c1cc" "cccccccc" "cc7ccc7c" "cccccccc"
               "c1cccc1c" "cccccccc" "c7cccc7c" "cccccccc",

  /* SAND   */ "ffffffff" "ff9fffff" "ffffff9f" "f9ffffff"
               "ffffff9f" "fff9ffff" "f9ffffff" "ffff9fff",

  /* WOOD   */ "44444444" "49999994" "44444444" "55555555"
               "44444444" "49999994" "44444444" "55555555",

  /* METAL  */ "66666665" "67666765" "66666665" "66666665"
               "66666665" "67666765" "66666665" "55555555",

  /* ROCK   */ "55555555" "56655665" "55555555" "55565555"
               "55555555" "55655655" "55555555" "55555555",

  /* BUSH   */ "00333300" "033bb330" "3bbbbbb3" "3b3bb3b3"
               "33bbbb33" "033bb330" "00333300" "00000000",

  /* LADDER */ "04000040" "04000040" "04444440" "04000040"
               "04000040" "04444440" "04000040" "04000040",

  /* SPIKE  */ "00000000" "00600600" "00600600" "06600660"
               "06600660" "66666666" "55555555" "55555555",

  /* DITHER */ "50505050" "05050505" "50505050" "05050505"
               "50505050" "05050505" "50505050" "05050505",

  /* FLAG   */ "06888800" "06888800" "06888000" "06000000"
               "06000000" "06000000" "06000000" "66600000",

  /* COIN   */ "00000000" "000aa000" "00a99a00" "0a9aa9a0"
               "0a9aa9a0" "00a99a00" "000aa000" "00000000",

  /* GEM    */ "000cc000" "00c77c00" "0c7cccc0" "cccccccc"
               "0cccccc0" "00cccc00" "000cc000" "00000000",

  /* KEY    */ "00aaa000" "0a000a00" "0a000a00" "00aaa000"
               "000a0000" "000aa000" "000a0000" "000aa000",

  /* DOOR   */ "44444444" "4ffffff4" "4f6666f4" "4f6666f4"
               "4f66a6f4" "4f6666f4" "4ffffff4" "44444444",

  /* CHEST  */ "00000000" "04444440" "49999994" "4a9999a4"
               "44444444" "49aaa994" "44444444" "00000000",

  /* HEART  */ "00000000" "0e80e800" "e8888e80" "e88888e0"
               "0e8888e0" "00e88e00" "000ee000" "00000000",

  /* STAR   */ "000aa000" "000aa000" "0aaaaaa0" "aaaaaaaa"
               "0aaaaaa0" "00aaaa00" "0aa00aa0" "00000000",

  /* BOMB   */ "00000a00" "00000900" "00555000" "05575500"
               "55555550" "55555550" "05555500" "00555000",

  // Top and left edges only: two neighbouring cells then share one 1px line
  // instead of butting two together, so a board reads as a lattice.
  /* GRID   */ "55555555" "50000000" "50000000" "50000000"
               "50000000" "50000000" "50000000" "50000000",

  /* PLATFORM */ "67777776" "66666666" "55555555" "00000000"
                 "00000000" "00000000" "00000000" "00000000",

  // Three stars, deliberately off-grid so a scattered field has no rhythm.
  /* STARS  */ "00070000" "00000000" "00000000" "00000060"
               "00000000" "00000000" "06000000" "00000000",

  /* CLOUD  */ "00000000" "00077000" "00777700" "07777770"
               "77777777" "77777777" "06666660" "00000000",

  /* TREE   */ "000bb000" "00bbbb00" "0bb33bb0" "bb3bb3bb"
               "0bb33bb0" "00b44b00" "00044000" "00044000",

  /* LAVA   */ "89988988" "99999999" "99a999a9" "99999999"
               "98999899" "99999999" "9a9999a9" "99999999",

  /* CRATE  */ "55555555" "54444445" "54999945" "54944945"
               "54944945" "54999945" "54444445" "55555555",

  /* TARGET */ "0aa00aa0" "0a0000a0" "00000000" "00000000"
               "00000000" "00000000" "0a0000a0" "0aa00aa0",
};

// 2 pixels per byte, HIGH nibble is the even/left pixel, 64 bytes per row of
// the 128-wide staging image -- the layout b8PpuLoadimg expects.
void _setpix( u8* img, u16 x, u16 y, u8 color ){
  u8* pw = img + ( y*64 + (x>>1) );
  if( x & 1 ){ *pw &= ~0x0f; *pw |= color; }
  else       { *pw &= ~0xf0; *pw |= (u8)(color<<4); }
}

bool _is_loaded = false;

#define BUFFSIZE (1024)

}  // namespace

namespace tiles {

const char* Art( int tile ){
  if( tile < 0 || tile >= COUNT ) return nullptr;
  return _art[ tile ];
}

void Load(){
  if( _is_loaded ) return;

  b8PpuCmd  ppu_cmd;
  u32* ppu_cmd_buff = (u32*)malloc( BUFFSIZE );
  _ASSERT( ppu_cmd_buff, "tiles::Load() out of memory" );
  b8PpuCmdSetBuff( &ppu_cmd, ppu_cmd_buff, BUFFSIZE );

  // 16 tiles across, however many rows the set needs (currently 2).
  const u16 htile = (u16)( ( COUNT + 15 ) >> 4 );
  u8* img = (u8*)mallocz( (u32)( (128 * (htile<<3)) >> 1 ) );
  _ASSERT( img, "tiles::Load() out of memory" );

  for( int nn = 0 ; nn < COUNT ; ++nn ){
    const char* art = _art[ nn ];
    const u16 xs = (u16)( (nn & 15) << 3 );
    const u16 ys = (u16)( (nn >> 4) << 3 );
    for( u16 yy = 0 ; yy < 8 ; ++yy ){
      for( u16 xx = 0 ; xx < 8 ; ++xx ){
        const char ch = art[ yy*8 + xx ];
        const u8 col = (u8)( (ch <= '9') ? (ch - '0') : ((ch | 32) - 'a' + 10) );
        if( col ) _setpix( img, (u16)(xs + xx), (u16)(ys + yy), col );
      }
    }
  }

  {
    b8PpuLoadimg* pp = b8PpuLoadimgAlloc( &ppu_cmd );
    pp->cpuaddr = img;

    // src: the staging image is 16 tiles wide
    pp->srcxtile = 0;
    pp->srcytile = 0;
    pp->srcwtile = 16;

    // dst: sprite bank tiles::BANK == cell (16,48)
    pp->dstxtile = (u8)( (BANK & 3) << 4 );
    pp->dstytile = (u8)( (BANK >> 2) << 4 );
    pp->trnwtile = 16;
    pp->trnhtile = htile;
  }

  {
    b8PpuFlush* pp = b8PpuFlushAlloc( &ppu_cmd );
    pp->img = 1;
  }
  b8PpuHaltAlloc( &ppu_cmd );
  b8PpuExec( &ppu_cmd );

  free( img );
  free( ppu_cmd_buff );
  _is_loaded = true;
}

}  // namespace tiles
