// Private helpers shared by b8helper's own sources. Not installed, not part of
// the public API -- apps include headers from ../include only.
#pragma once
#include <b8/type.h>
#include <b8/syscall.h>   // clock_gettime

namespace b8helper_priv {

// Real-time clock in ms. usleep() sleeps to the next OS tick (100Hz), so counting
// spins would stretch a timeout ~10x; measure with the monotonic clock instead.
// Used by the SCI host drivers (httpdrv, savedata) for their wait/drain limits.
static inline u32 now_ms(){
  struct timespec ts;
  clock_gettime( CLOCK_MONOTONIC, &ts );
  return (u32)( ts.tv_sec * 1000 + ts.tv_nsec / 1000000 );
}

// Maps raw bytes written to bgprint/sprprint to what gets drawn (the font has
// only 0x20..0x7f). feed() returns the code to hand the escape decoder, or -1
// to drop the byte:
//   '\n' and ESC pass through, '\r' is dropped, '\t' is one space,
//   any other control byte (incl. DEL 0x7f) becomes '?' -- printable is 0x20..0x7e,
//   a well-formed UTF-8 multibyte character collapses to a single '?'
//   (lead byte -> '?', its expected continuation bytes -> dropped),
//   and a continuation byte 0x80..0xBF that does NOT follow a lead byte
//   (Latin-1 like 0xB0, or the tail of a truncated sequence) is '?' too, so
//   nothing written ever vanishes silently and the column count stays honest.
// Stateful because a UTF-8 character may be split across write() calls.
struct TextSanitizer {
  u8 _cont = 0;   // continuation bytes still expected after a lead byte

  int feed( unsigned char c ){
    if( c >= 0x80 && c < 0xC0 ){            // continuation byte
      if( _cont ){ --_cont; return -1; }
      return '?';                           // stray: show it
    }
    _cont = 0;                              // anything else ends a sequence
    if( c >= 0xC0 ){                        // lead byte
      _cont = ( c >= 0xF8 ) ? 0 : ( c >= 0xF0 ) ? 3 : ( c >= 0xE0 ) ? 2 : 1;
      return '?';
    }
    if( c == '\n' || c == 0x1b ) return c;  // newline / ESC sequences
    if( c == '\r' ) return -1;
    if( c == '\t' ) return ' ';
    if( c < 0x20 || c == 0x7f ) return '?';  // other controls, DEL
    return c;
  }
};

} // namespace b8helper_priv
