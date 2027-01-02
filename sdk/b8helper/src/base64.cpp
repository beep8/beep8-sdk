// Base64url encode/decode. See base64.h for the usage contract.
#include <base64.h>
#include <b8/type.h>

static const char ENC_TABLE[] =
  "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

// The inverse of ENC_TABLE, -1 for invalid chars. Constant rather than built on
// first use, so that no thread can ever decode through a half-built table.
static const s8 DEC_TABLE[256] = {
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0x00
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0x10
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  62,  -1,  -1,  // 0x20
   52,  53,  54,  55,  56,  57,  58,  59,  60,  61,  -1,  -1,  -1,  -1,  -1,  -1,  // 0x30
   -1,   0,   1,   2,   3,   4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,  // 0x40
   15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  -1,  -1,  -1,  -1,  63,  // 0x50
   -1,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,  36,  37,  38,  39,  40,  // 0x60
   41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  -1,  -1,  -1,  -1,  -1,  // 0x70
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0x80
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0x90
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0xa0
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0xb0
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0xc0
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0xd0
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0xe0
   -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  -1,  // 0xf0
};

int base64::encodedLen( int len ){
  return ( len + 2 ) / 3 * 4 - ( (3 - len % 3) % 3 );
}

int base64::decodedLen( int len ){
  return len * 3 / 4;
}

int base64::encode( const void* src, int srclen, char* dst, int dstcap ){
  const u8* s = (const u8*)src;
  int       need = encodedLen( srclen );
  if( need + 1 > dstcap ) return -1;

  int di = 0;
  int i  = 0;
  for( ; i + 3 <= srclen ; i += 3 ){
    u32 v = ( (u32)s[i] << 16 ) | ( (u32)s[i+1] << 8 ) | (u32)s[i+2];
    dst[di++] = ENC_TABLE[ (v >> 18) & 0x3f ];
    dst[di++] = ENC_TABLE[ (v >> 12) & 0x3f ];
    dst[di++] = ENC_TABLE[ (v >> 6)  & 0x3f ];
    dst[di++] = ENC_TABLE[ v & 0x3f ];
  }
  int rem = srclen - i;
  if( rem == 1 ){
    u32 v = (u32)s[i] << 16;
    dst[di++] = ENC_TABLE[ (v >> 18) & 0x3f ];
    dst[di++] = ENC_TABLE[ (v >> 12) & 0x3f ];
  } else if( rem == 2 ){
    u32 v = ( (u32)s[i] << 16 ) | ( (u32)s[i+1] << 8 );
    dst[di++] = ENC_TABLE[ (v >> 18) & 0x3f ];
    dst[di++] = ENC_TABLE[ (v >> 12) & 0x3f ];
    dst[di++] = ENC_TABLE[ (v >> 6)  & 0x3f ];
  }
  dst[di] = 0;
  return di;
}

int base64::decode( const char* src, int srclen, void* dst, int dstcap ){
  if( srclen % 4 == 1 ) return -1;           // never a valid base64 length

  u8* d    = (u8*)dst;
  int need = decodedLen( srclen );
  if( need > dstcap ) return -1;

  int di = 0;
  int i  = 0;
  for( ; i + 4 <= srclen ; i += 4 ){
    s8 a = DEC_TABLE[ (u8)src[i]   ];
    s8 b = DEC_TABLE[ (u8)src[i+1] ];
    s8 c = DEC_TABLE[ (u8)src[i+2] ];
    s8 e = DEC_TABLE[ (u8)src[i+3] ];
    if( a < 0 || b < 0 || c < 0 || e < 0 ) return -1;
    u32 v = ( (u32)a << 18 ) | ( (u32)b << 12 ) | ( (u32)c << 6 ) | (u32)e;
    d[di++] = (u8)( v >> 16 );
    d[di++] = (u8)( v >> 8 );
    d[di++] = (u8)v;
  }
  int rem = srclen - i;
  if( rem == 2 ){
    s8 a = DEC_TABLE[ (u8)src[i]   ];
    s8 b = DEC_TABLE[ (u8)src[i+1] ];
    if( a < 0 || b < 0 ) return -1;
    u32 v = ( (u32)a << 18 ) | ( (u32)b << 12 );
    d[di++] = (u8)( v >> 16 );
  } else if( rem == 3 ){
    s8 a = DEC_TABLE[ (u8)src[i]   ];
    s8 b = DEC_TABLE[ (u8)src[i+1] ];
    s8 c = DEC_TABLE[ (u8)src[i+2] ];
    if( a < 0 || b < 0 || c < 0 ) return -1;
    u32 v = ( (u32)a << 18 ) | ( (u32)b << 12 ) | ( (u32)c << 6 );
    d[di++] = (u8)( v >> 16 );
    d[di++] = (u8)( v >> 8 );
  }
  return di;
}
