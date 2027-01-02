/**
 * @file cloudsave.h
 * @brief Global (server-backed) key-value storage shared across all clients
 * of an app -- the networked counterpart to the browser-local SaveData.
 *
 * Values persist on the beep8.org VPS (service: beep8.cloudsave), not the
 * browser, so multiple players/devices can read and write the same data
 * (leaderboards, shared galleries, etc.). A "key" is a 16-character alnum
 * string the app developer picks and hardcodes in source: it doubles as both
 * the storage slot's name and its de facto access credential -- keep it
 * secret for private data, or publish/share it to let multiple apps read the
 * same slot. There is no per-key size limit, only a small service-wide cap;
 * the server serializes writes to the same key so concurrent submitters
 * don't lose updates.
 *
 * Values are always opaque strings server-side, and Set()/Get() escape
 * nothing in either direction, so only this round-trips: printable ASCII
 * without space, '"', '\', '#', '&', '%' and '+'. Anything else -- binary
 * (e.g. a PNG), JSON, free player text -- must be base64url-encoded first
 * (see base64.h). What goes wrong otherwise:
 *   - '"' or '\': stored, but Get() returns -1 or altered text.
 *   - '+' or non-ASCII bytes: read back altered.
 *   - '#', '&', '%', space, control bytes: the request can arrive shortened,
 *     and Set() may then return true although nothing was stored.
 * The value is also handled as a C string (the request URL is sent via
 * strlen()), so it must not contain a NUL byte.
 *
 * Transport rides the existing /http file driver (see httpdrv.h), chunked
 * internally in ~4000-byte pieces to stay under the 8KB SCI FIFO that carries
 * requests and responses -- callers never see the chunking.
 *
 * @code
 *   #include <cloudsave.h>
 *   cloudsave::Set( "PIXARTGALLERY001", "hello", 5 );
 *
 *   char buf[64];
 *   int  n = cloudsave::Get( "PIXARTGALLERY001", buf, sizeof(buf) );  // n==5
 * @endcode
 */
#pragma once

namespace cloudsave {

  // Fetch the value stored under `key` (must match ^[0-9A-Za-z]{16}$) into
  // buf (NUL-terminated, up to bufcap-1 bytes; longer values are truncated).
  // Returns the byte length copied (>=0; 0 if the key was never set), or -1
  // on a bad key or transport error -- including one part-way through a long
  // value, when buf may already have been written to and must not be used.
  // A value containing '"' or '\' cannot be read back (see file comment): the
  // JSON escapes in the response are not decoded.
  // Blocking; may issue multiple HTTP round-trips for values larger than ~4000
  // bytes.
  int   Get( const char* key, char* buf, int bufcap );

  // Store `value` (len bytes) under `key` (must match ^[0-9A-Za-z]{16}$),
  // replacing any previous value. The value is sent unescaped: see the file
  // comment for the characters that do not survive ('"' and '\' among them);
  // base64url-encode arbitrary data. Returns true on success, false on a bad
  // key, transport error, or the service's storage cap being full. Blocking;
  // chunks the upload internally.
  bool  Set( const char* key, const char* value, int len );

}
