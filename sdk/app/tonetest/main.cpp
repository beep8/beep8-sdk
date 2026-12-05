// tonetest -- pico8::tone() demo: an engine whose pitch follows the revs,
// played on top of preset music. tonech(2) lends music tracks 5 and 4 to the
// engine; the music plays on in tracks 0..3 and the effects keep their voices.
//
//   hold O / Z key / touch : throttle
//   X key                  : music on / off
#include <pico8.h>
#include <sound.h>
using namespace pico8;

class App : public Pico8 {
  int rpm   = 3000;   // 3000 idle .. 12000 redline
  int gear  = 1;
  int frame = 0;
  bool music = true;

  void _init() override {
    tonech( 2 );
    sndBgmPreset( BGM_ACTION );
  }

  void _update() override {
    ++frame;
    const bool throttle = btn( BUTTON_O ) || btn( BUTTON_MOUSE_LEFT );

    if( btnp( BUTTON_X ) ){
      music = !music;
      if( music ) sndBgmPreset( BGM_ACTION ); else sndBgmStop();
    }

    if( throttle ){
      rpm += 260 / gear + 20;
      if( rpm >= 12000 ){                  // upshift at the redline
        if( gear < 6 ){ ++gear; rpm = 8500; sndSfx( SFX_SELECT ); }
        else rpm = 12000 - rndi( 200 );    // limiter bounce in top gear
      }
    } else {
      rpm -= 120;
      if( rpm < 3000 ){
        rpm = 3000;
        if( gear > 1 ) --gear;
      }
    }

    // A V10 fires five times per revolution: rpm / 60 * 5 = rpm / 12 Hz.
    // A little jitter keeps it from sounding like a pure test tone.
    const fx8 hz = fx8( rpm ) / fx8( 12 ) + fx8( rndi( 4 ) );
    const int vol = throttle ? 170 : 110;
    tone( 0, 1, hz, vol );                 // saw: the scream
    tone( 1, 0, hz / fx8( 2 ), vol / 2 ); // square an octave down: the body
  }

  void _draw() override {
    cls( BLACK );
    const int w = ( rpm - 3000 ) * 100 / 9000;
    rectfill( 14, 60, 14 + w, 72, rpm > 11000 ? RED : GREEN );
    rect( 14, 60, 115, 73, WHITE );

    scursor( 14, 40, WHITE );
    sprint( "RPM %5d", rpm );
    scursor( 14, 48, WHITE );
    sprint( "GEAR %d", gear );
    scursor( 14, 90, LIGHT_GREY );
    sprint( "O/TOUCH: GAS" );
    scursor( 14, 100, LIGHT_GREY );
    sprint( "X: MUSIC %s", music ? "ON" : "OFF" );
  }
};

int main(){
  App app;
  app.run();
  return 0;
}
