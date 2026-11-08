// HTTP(S) GET file driver. See httpdrv.h for the usage contract.
//
// Wire protocol over SCI channel 2 (must match js.b8/vhttp.js):
//   ROM -> host : URL bytes, then 0x0a ('\n')
//   host -> ROM : response body bytes (UTF-8), then 0xff (EOF)
//                 or, when the request failed: 0xfe (ERR), then 0xff (EOF)
#include <stdio.h>
#include <sys/errno.h>
#include <b8/assert.h>
#include <b8/syscall.h>   // usleep
#include <crt/crt.h>
#include <beep8.h>        // B8_FIFO_SCI_* (register.h)
#include <sublibc.h>
#include <string>
#include "helper_priv.h"

using namespace std;

#define SCI_CH_HTTP   (2)          // must match idx_vhttp in js.b8/beep8.js
#define HTTP_REQ_EOL  (0x0a)
#define HTTP_RES_EOF  (0xff)
#define HTTP_RES_ERR  (0xfe)        // host: request failed (never occurs in UTF-8)
#define SIG_DRV       (0x48545450) // 'HTTP'
#define POLL_USEC     (1000)       // yield granularity while waiting for the host
#define TIMEOUT_MS    (8000)       // give up if no byte arrives (host absent/down): real ms
#define DRAIN_MS      (2000)       // close(): max real ms spent draining an unread response

using b8helper_priv::now_ms;   // helper_priv.h

struct DriverWork {
  u32   _sig  = SIG_DRV;
  u8    _stale = 0;              // responses still owed for requests we gave up on (timeout)
  bool  _lock = false;             // one request in flight at a time (serial)
};

struct FileWork {
  string  _req;                    // URL accumulated via write()
  bool    _sent = false;
  bool    _eof  = false;
  int     _err  = 0;               // errno to report once EOF arrives (EIO / ETIMEDOUT)
};

static  int     http_open( File* filep ){
  DriverWork* dw = (DriverWork*)filep->d_priv;
  if( dw->_sig != SIG_DRV ) return -EINVAL;
  if( dw->_lock ) return -EBUSY;
  dw->_lock = true;
  filep->f_priv = new FileWork;
  return 0;
}

static  ssize_t http_write( File* filep, const char* buffer, size_t buflen ){
  FileWork* pw = (FileWork*)filep->f_priv;
  pw->_req.append( buffer, buflen );
  return buflen;
}

static  void    http_send( FileWork* pw ){
  for( char c : pw->_req ) B8_FIFO_SCI_TX( SCI_CH_HTTP ) = (u8)c;
  B8_FIFO_SCI_TX( SCI_CH_HTTP ) = HTTP_REQ_EOL;
  pw->_sent = true;
}

static  ssize_t http_read( File* filep, char* buffer, size_t buflen ){
  DriverWork* dw = (DriverWork*)filep->d_priv;
  FileWork* pw = (FileWork*)filep->f_priv;
  if( !pw->_sent ) http_send( pw );   // lazy: the URL is sent on the first read
  if( pw->_eof ) return 0;

  size_t got   = 0;
  u32    t0    = now_ms();
  while( got < buflen ){
    while( got < buflen && B8_FIFO_SCI_RX_LEN( SCI_CH_HTTP ) > 0 ){
      u8 b = B8_FIFO_SCI_RX( SCI_CH_HTTP );
      // A late answer to an earlier request that timed out arrives first
      // (the host has no cancel): discard it, up to and including its EOF.
      if( dw->_stale ){ if( b == HTTP_RES_EOF ) --dw->_stale; continue; }
      if( b == HTTP_RES_ERR ){ pw->_err = EIO; continue; }
      if( b == HTTP_RES_EOF ){ pw->_eof = true; break; }
      buffer[ got++ ] = (char)b;
    }
    if( got > 0 || pw->_eof ) break;  // return what we have; stdio calls us again
    if( (u32)( now_ms() - t0 ) > TIMEOUT_MS ){  // host absent/down
      pw->_eof = true;
      pw->_err = ETIMEDOUT;
      if( dw->_stale < 255 ) ++dw->_stale;     // its answer may still come later
      break;
    }
    usleep( POLL_USEC );              // yield: let the frame complete + host fetch
  }
  // A failed request carries no body, so the error lands on a read that got
  // nothing: report it as -1 + errno, which stdio turns into ferror(fp).
  if( got == 0 && pw->_err ){
    set_errno( pw->_err );
    return -1;
  }
  return (ssize_t)got;
}

static  int     http_close( File* filep ){
  DriverWork* dw = (DriverWork*)filep->d_priv;
  FileWork*   pw = (FileWork*)filep->f_priv;

  // Drain to EOF so a partially-read response doesn't poison the next
  // request -- plus any late answers still owed for timed-out requests. What
  // doesn't arrive within DRAIN_MS stays owed in _stale and is skipped by the
  // next read.
  u32 owed = dw->_stale + ( ( pw->_sent && !pw->_eof ) ? 1 : 0 );
  if( owed ){
    u32 t0 = now_ms();
    while( owed && (u32)( now_ms() - t0 ) < DRAIN_MS ){
      while( owed && B8_FIFO_SCI_RX_LEN( SCI_CH_HTTP ) > 0 ){
        if( B8_FIFO_SCI_RX( SCI_CH_HTTP ) == HTTP_RES_EOF ) --owed;
      }
      if( owed ) usleep( POLL_USEC );
    }
    dw->_stale = (u8)( owed > 255 ? 255 : owed );
  }

  delete pw;
  dw->_lock = false;
  return 0;
}

// Streaming device: pretend seek succeeds so stdio's r+ read/write transition
// (which calls lseek) doesn't log EBADF. The offset is ignored.
static  off_t   http_seek( File* filep, int ptr, int dir ){
  (void)filep; (void)ptr; (void)dir;
  return 0;
}

static const file_operations http_fops =
{
  http_open,  /* open  */
  http_close, /* close */
  http_read,  /* read  */
  http_write, /* write */
  http_seek,  /* seek  */
  NULL        /* ioctl */
};

namespace http {
  void  Reset(){
    static bool _is_reset = false;
    if( false == _is_reset ){
      char name[32];
      memsetz( name, sizeof(name) );
      snprintf( name, sizeof(name), "/http/con0" );
      fs_register_driver(
        name,
        &http_fops,
        0666,
        new DriverWork
      );
      _is_reset = true;
    }
  }
}
