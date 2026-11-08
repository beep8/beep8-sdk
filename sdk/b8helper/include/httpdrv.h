/**
 * @file httpdrv.h
 * @brief HTTP(S) GET as a file driver, layered on the VHttp SCI bridge.
 *
 * The emulator host (js.b8/vhttp.js) performs the actual fetch(); this driver
 * is the ROM-side endpoint. Because the VFS open() does not receive the path,
 * the URL is supplied by writing to the stream, not by the path:
 *
 * @code
 *   #include <httpdrv.h>
 *
 *   http::Reset();                               // once, before first use
 *   FILE* fp = fopen("/http/con0", "r+");
 *   fwrite(url, 1, strlen(url), fp);             // the request URL
 *   fflush(fp);                                  // r+ sync point: send request
 *   int n = fread(buf, 1, buflen, fp);           // blocks until response (EOF)
 *   fclose(fp);
 * @endcode
 *
 * Logical host names: a URL of the form `beep8://<service>/<path>` is resolved by
 * the host bridge (vhttp.js) to the real `https://beep8.org:<port>/<path>`, so one
 * ROM works on both the production player and the .dbg mirror:
 *   - beep8://score/...      -> :8083 (prod) / :9083 (dbg)    leaderboard server
 *   - beep8://cloudsave/...  -> :8086 (prod) / :9086 (dbg)    cloudsave server
 * dbg is chosen when the player page itself is served from port 9443; every
 * other origin (including localhost) uses the production ports. Plain https://
 * URLs are passed through unchanged.
 *
 * GET only for now; the response body is returned verbatim (UTF-8). HTTP
 * status and headers are intentionally not exposed (signal ok/reason in the
 * JSON body). A failed request -- network error, a beep8:// service the host
 * doesn't know, no host answering within 8 s -- makes fread() return 0 with
 * ferror(fp) set and errno = EIO (host reported failure) or ETIMEDOUT (no
 * answer). A zero-length read WITHOUT ferror() is a genuinely empty body --
 * or a player JS older than this protocol (it sends an empty body on failure);
 * the player page cache-busts its scripts so that case stays rare.
 *
 * fread() blocks the calling thread until the response arrives, yielding each
 * poll so the host fetch can progress. Call it from a worker thread (b8 OS
 * pthread) if the game must keep running while the request is in flight.
 *
 * There is ONE channel (/http/con0) and one request in flight at a time: a
 * second fopen() while it is open fails with EBUSY. So serialize requests --
 * one long-lived worker fed from a queue, or a short-lived worker per request
 * started only after the previous one finished (b8 OS reclaims a finished
 * thread's slot and stack; see "Resource limits" in b8/pthread.h).
 *
 * A request that times out may still be answered later; the driver remembers
 * that and discards the late answer, so the next request reads its own.
 */
#pragma once
namespace http {
  void  Reset();
};
