// Minimal score-server client over the /http file driver. See leaderboard.h.
#include <leaderboard.h>
#include <httpdrv.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// Logical URL; the host bridge (vhttp.js) resolves it to :8083 (prod) or :9083 (dbg mirror).
#define LB_BASE "beep8://score"

static int http_get( const char* url, char* buf, int buflen ){
  http::Reset();                       // idempotent: register /http on first use
  FILE* fp = fopen( "/http/con0", "r+" );
  if( !fp ) return -1;
  fwrite( url, 1, strlen(url), fp );
  fflush( fp );
  int n = (int)fread( buf, 1, buflen - 1, fp );
  if( n < 0 ) n = 0;
  buf[ n ] = 0;
  bool failed = ferror( fp );          // the transfer broke off part-way
  fclose( fp );
  return failed ? -1 : n;
}

// Parse {"board":[{"name":"ZEP","score":9800},...]} into out[0..max).
static int parse_board( const char* json, leaderboard::Entry* out, int max ){
  const char* p = strstr( json, "\"board\"" );
  if( !p ) return 0;
  int n = 0;
  while( n < max ){
    p = strstr( p, "\"name\":\"" );
    if( !p ) break;
    p += 8;                            // past "name":"
    int i = 0;
    while( *p && *p != '"' && i < (int)sizeof(out[n].name) - 1 )
      out[n].name[ i++ ] = *p++;
    out[n].name[ i ] = 0;

    const char* s = strstr( p, "\"score\":" );
    if( !s ) break;
    s += 8;                            // past "score":
    out[n].score = atoi( s );
    p = s;
    ++n;
  }
  return n;
}

static const char* window_str( int window ){
  if( window == leaderboard::ALLTIME ) return "alltime";
  if( window == leaderboard::WEEKLY  ) return "weekly";
  return "daily";
}

int leaderboard::board( const char* game, int window, Entry* out, int max ){
  char url[160];
  snprintf( url, sizeof(url), "%s/board?game=%s&window=%s",
            LB_BASE, game, window_str( window ) );

  static char buf[2048];
  int n = http_get( url, buf, sizeof(buf) );
  if( n <= 0 ) return -1;
  if( !strstr( buf, "\"ok\":true" ) ) return -1;
  return parse_board( buf, out, max );
}

bool leaderboard::start( const char* game, char* tokenOut, int tokenCap,
                         unsigned* seedOut ){
  char url[160];
  snprintf( url, sizeof(url), "%s/start?game=%s", LB_BASE, game );

  static char buf[1024];
  int n = http_get( url, buf, sizeof(buf) );
  if( n <= 0 ) return false;
  if( !strstr( buf, "\"ok\":true" ) ) return false;

  if( seedOut ){
    const char* s = strstr( buf, "\"seed\":" );
    *seedOut = s ? (unsigned)strtoul( s + 7, nullptr, 10 ) : 0;
  }

  const char* t = strstr( buf, "\"token\":\"" );
  if( !t ) return false;
  t += 9;                                // past "token":"
  int i = 0;
  while( *t && *t != '"' && i < tokenCap - 1 ) tokenOut[ i++ ] = *t++;
  tokenOut[ i ] = 0;
  return i > 0;
}

int leaderboard::submit( const char* game, const char* name, int score,
                         const char* token, int window,
                         Entry* out, int max, int* rankOut ){
  if( rankOut ) *rankOut = -1;           // holds on every failure path below

  // name (A-Z only) and the base64url token are URL-safe, so no escaping needed.
  char url[320];
  snprintf( url, sizeof(url), "%s/submit?game=%s&name=%s&score=%d&token=%s&window=%s",
            LB_BASE, game, name, score, token, window_str( window ) );

  static char buf[2048];
  int n = http_get( url, buf, sizeof(buf) );
  if( n <= 0 ) return -1;
  if( !strstr( buf, "\"ok\":true" ) ) return -1;

  if( rankOut ){
    const char* r = strstr( buf, "\"rank\":" );
    if( r ) *rankOut = atoi( r + 7 );
  }
  return parse_board( buf, out, max );
}
