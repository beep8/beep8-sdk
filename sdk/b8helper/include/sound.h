#pragma once
/**
 * @file sound.h
 * @brief BEEP-8 sound helper — preset sound effects + MML background music.
 *
 * This is the *game-facing* sound API. It owns the whole APU: once you use it,
 * do not touch @c b8Apu* or the @c B8_APU_* registers yourself, or the two will
 * fight over channels. (The low-level driver in <b8/apu.h> is still there for
 * tools like the sound editor that want raw register control.) A sound the game
 * steers itself frame by frame -- an engine following the revs -- is what
 * pico8::tone() in <pico8.h> is for. The chip has eight wave channels and
 * this API uses all of them, so pico8::tonech(n) lends the top n music tracks
 * (5, 4, ...) to tone() first; a lent track is sequenced but silent, its '@n'
 * drums keep playing, and the effect voices are never touched. sndStopAll()
 * also silences the tones.
 *
 * Two things only:
 *
 *   - @ref sndSfx — fire-and-forget preset sound effects. One call, no state to
 *     keep, no per-frame bookkeeping.
 *   - @ref sndBgmPlay — background music written as MML text (the classic
 *     "t120 o4 l8 cdefg" note-string notation), up to 6 simultaneous tracks,
 *     each with its own vibrato, tremolo, envelope, sweep and portamento.
 *
 * Nothing needs to be initialised and nothing needs to be ticked. The first
 * call that actually asks for a sound resets the APU and starts a small
 * sequencer thread; from then on the music is clocked by the APU itself, one
 * tick per sync interrupt at 120 Hz, with no connection to the game loop at
 * all — so a heavy frame cannot drag the tempo with it, and the frame rate
 * does not have to be 60 to keep time. A game that never calls into this
 * header never touches the APU and never spawns the thread.
 *
 * That thread is the only other thread in the picture, and every entry point
 * below is safe to call while it runs; you do not need a lock of your own.
 *
 * @code
 *   void _init() override {
 *     sndBgmPlay("t130 o4 l8 v11 q7 mp6,35,120 [ceg>c<]2 [dfa>d<]2",  // melody, with vibrato
 *                "t130 o2 l4 v10 me2 [c c]2 [d d]2",                  // bass, long decay
 *                "t130 o4 l2 v7  q8 me0 [e]2 [f]2",                   // pad, held flat
 *                "t130 o4 l2 v7  q8 me0 k7 [g]2 [a]2",                // ... detuned twin
 *                "@n t130 o4 l8 v9 [c r c c]4");                      // drums (noise)
 *   }
 *   void _update() override {
 *     if( btnp(BUTTON_O) ) sndSfx(SFX_JUMP);
 *   }
 * @endcode
 *
 * @note Browsers only start audio after the first tap/click on the page
 *       (autoplay policy), so the opening moment of a game may be silent no
 *       matter what this API does. That is normal — showing a "TAP TO START"
 *       hint until the first input is the usual fix.
 */

/**
 * @brief Preset sound effects for @ref sndSfx.
 *
 * Each one is a short, self-contained blip — waveform, pitch sweep, volume
 * envelope, an LFO on the pitch and the level, and the duration are all baked
 * in, so the same event always sounds the same in every game. Some of the
 * bigger ones are two voices at once (a noise body under a tone, a lead
 * doubled an octave up), which is why the list has no "layer these two"
 * entries: pick the one whose *name* matches the game event, and do not try to
 * build a new effect by firing several of these together.
 */
enum SndSfx {
  // -- player action --
  SFX_JUMP,       /**< Short upward chirp — jumping, hopping, springs.          */
  SFX_DOUBLEJUMP, /**< Higher, shorter chirp — the second jump of a double.     */
  SFX_LAND,       /**< Low thud — landing, something heavy settling.            */
  SFX_STEP,       /**< Soft noise scuff — footsteps, rustle.                    */
  SFX_SWIPE,      /**< Airy whoosh — a melee swing, a dodge.                    */
  SFX_DASH,       /**< Rising whoosh — a dash, a boost, a sudden burst of run.  */
  SFX_SHOOT,      /**< Descending zap — firing a shot.                          */
  SFX_CHARGE,     /**< Long rising hum — charging a shot or a jump.             */

  // -- weapons --
  SFX_LASER,      /**< Bright doubled zap — an energy weapon, a beam.           */
  SFX_MISSILE,    /**< Rising whoosh with a body — a rocket or missile launch.  */
  SFX_ZAP,        /**< Electric buzz and crackle — lightning, shocks, tesla.    */
  SFX_RELOAD,     /**< Click-clack — reloading, cocking, a mechanism latching.  */

  // -- impact and destruction --
  SFX_HIT,        /**< Dry noise tick — bullet connects, small impact.          */
  SFX_BOUNCE,     /**< Short round blip — ball off a wall or paddle.            */
  SFX_BREAK,      /**< Bright noise burst — bricks, glass, crates.              */
  SFX_BLOCK,      /**< Metallic clink — a parry, a shield, a hit that failed.   */
  SFX_CRUSH,      /**< Heavy grinding crunch — something large flattened.       */
  SFX_DAMAGE,     /**< Falling buzz — the player taking damage.                 */
  SFX_EXPLODE,    /**< Mid-sized blast — the everyday explosion.                */
  SFX_BOOM,       /**< Deep, long, low blast — a big explosion, a bomb.         */
  SFX_BLAST,      /**< Sharp crack falling into a low tail — a shell, a mine.   */
  SFX_RUMBLE,     /**< Slow low roar — a distant blast, a collapse.             */

  // -- pickups and rewards --
  SFX_COIN,       /**< Two-note ping — coins, pickups, score.                   */
  SFX_GEM,        /**< Bright crystalline three-note — a gem, a rare drop.      */
  SFX_HEAL,       /**< Soft rise — healing, recovery, a shield going up.        */
  SFX_POWERUP,    /**< Rising sweep — power-ups, weapon upgrades.               */
  SFX_LEVELUP,    /**< Three-note rise in harmony — levelling up, a milestone.  */
  SFX_UNLOCK,     /**< Bright three-note — a door, a switch, something opening. */
  SFX_EXTRALIFE,  /**< Octave-doubled rise — a 1UP, an extra life.              */

  // -- menus and UI --
  SFX_SELECT,     /**< Tiny click — moving the cursor between menu items.       */
  SFX_CONFIRM,    /**< Two-note rise — accepting, starting, OK.                 */
  SFX_CANCEL,     /**< Two-note fall — backing out of a menu.                   */
  SFX_DENY,       /**< Low buzz — an action that is not allowed right now.      */
  SFX_BLIP,       /**< Very short neutral blip — advancing a message, ticks.    */
  SFX_TEXT,       /**< Tiny dry tick — one character of a typewriter crawl.     */
  SFX_PAUSE,      /**< Two-note chime — pausing and unpausing.                  */

  // -- game state --
  SFX_ALARM,      /**< Alternating two-tone — warning, low health, timer low.   */
  SFX_COUNTDOWN,  /**< One flat beep — a tick of a 3-2-1 countdown.             */
  SFX_START,      /**< Doubled rise — GO!, the round starting.                  */
  SFX_CLEAR,      /**< Rising two-note fanfare — stage clear, success.          */
  SFX_VICTORY,    /**< Long fanfare in harmony — winning, the ending.           */
  SFX_GAMEOVER,   /**< Slow descending tone — game over.                        */

  // -- environment --
  SFX_SPLASH,     /**< Wet noise wash — water, liquid.                          */
  SFX_BUBBLE,     /**< Round rising bloop — bubbles, drips, surfacing.          */
  SFX_WIND,       /**< Long swirling noise — wind, a storm, an empty place.     */
  SFX_FIRE,       /**< Crackling noise over a low body — flames, a torch.       */
  SFX_DOOR,       /**< Low grinding slide — a heavy door or gate moving.        */
  SFX_ENGINE,     /**< Buzzing motor — a vehicle, a machine, a conveyor.        */
  SFX_MAGIC,      /**< Shimmering rise — a spell, a sparkle, an enchantment.    */
  SFX_WARP,       /**< Fast rising sweep — teleport, warp, entering a pipe.     */

  SFX_COUNT       /**< Number of presets (not a sound).                         */
};

/**
 * @brief Play a preset sound effect once.
 *
 * Fire-and-forget: call it on the frame the event happens and forget about it.
 * Safe to call every frame if you want (it retriggers), safe to call while
 * music is playing, and safe to call more often than there are voices — the
 * oldest effect is dropped to make room. There are two tone voices and one
 * noise voice; the rest of the chip belongs to the music. A layered preset
 * (@ref SFX_BOOM, @ref SFX_VICTORY and friends) takes two of those three at
 * once, so two big effects on the same frame will clip each other's tails —
 * which is the right trade for a chip this size, and inaudible in practice.
 *
 * @param id  One of @ref SndSfx.
 */
void sndSfx( SndSfx id );

/**
 * @brief Start background music from MML text, looping forever.
 *
 * Up to six tracks play simultaneously; pass @c nullptr (or just omit) for the
 * ones you don't need. Any previously playing music is replaced. Six is enough
 * for a melody, a counter-melody, a three-note chord and a bass at once, or for
 * a lead doubled by a second track a few cents away (see @c k) over a smaller
 * arrangement.
 *
 * @note There is only *one* noise generator behind @c \@n. Two tracks that both
 *       switch to it will overwrite each other's drum hits, so keep the
 *       percussion on a single track — and note that a track which has gone
 *       @c \@n leaves its own tone channel silent, so a piece with drums has
 *       five melodic voices and one drum track rather than six and one.
 *
 * @warning The strings are read as the music plays, so they must stay alive for
 *          as long as the music does. String literals (the normal case) always
 *          satisfy this; a local @c char[] buffer does not.
 *
 * ### MML syntax
 *
 * Whitespace and @c | are ignored, so you can lay music out readably.
 * Letters may be upper or lower case.
 *
 * | Command      | Meaning                                                       |
 * |--------------|---------------------------------------------------------------|
 * | @c t120      | Tempo in BPM, 20–300 (global — the last track to say it wins). Default 120. |
 * | @c o4        | Octave, 1–7. @c o4&nbsp;c is middle C. Default 4.              |
 * | @c &gt; / @c &lt; | Octave up / down by one.                                 |
 * | @c l8        | Default note length: 1, 2, 4, 8, 16, 32 (whole … 32nd). Default 8. |
 * | @c v10       | Volume, 0–15. Default 10.                                     |
 * | @c q6        | Gate time, 1–8: the note sounds for q/8 of its length, the rest is a gap. 8 = fully legato. Default 6. |
 * | @c \@0       | Waveform, 0–15. 0 = pulse/square, 1 = saw, 2–7 = shaped tones, 8–15 = your own (see @ref sndSetWave). Default 0. |
 * | @c \@n       | Switch this track to the noise generator — use it for drums and hats. |
 * | @c \@w8={…}  | Define waveform 8 right here, as 32 hex digits — see "Defining your own waveforms" below. |
 * | @c cdefgab   | A note. Optionally followed by @c + or @c # (sharp), @c - (flat), then a length (@c c16), then dots (@c c4.). |
 * | @c r         | A rest, with the same optional length (@c r4).                 |
 * | @c ^         | Tie: extend the previous note by another length (@c c4^8).     |
 * | @c [ … ]4    | Repeat the bracketed part 4 times (2 if the count is omitted). Nests up to 4 deep. |
 * | @c n60       | A note by absolute key number, 0–95 (48 = @c o4&nbsp;a = A4 440 Hz). A length needs a comma: @c n60,16. |
 *
 * ### Shaping the sound
 *
 * These are per-track and stay set until changed, so they normally sit at the
 * head of a track — though changing one mid-track is how a voice changes
 * character partway through a piece.
 *
 * | Command       | Meaning                                                      |
 * |---------------|--------------------------------------------------------------|
 * | @c mp6,40     | Vibrato: 6 Hz, ±40 cents. Full form @c mp&lt;hz&gt;,&lt;cents&gt;,&lt;delay_ms&gt;,&lt;shape&gt; — the last two are optional. @c mp0 turns it off. |
 * | @c mv5,50     | Tremolo: 5 Hz, dipping 50 % at the bottom of each cycle. Same four arguments. @c mv0 turns it off. |
 * | @c me4        | Volume envelope decay, 0–15. @c me0 holds the level for the whole note (organ, pad); higher decays faster, @c me12 is a hard pluck. Default 6. |
 * | @c me0,300    | … with a 300 ms fade-in: @c me&lt;decay&gt;,&lt;attack_ms&gt;. |
 * | @c ms-600     | Pitch sweep, in cents per second, from the start of every note. Negative falls, positive rises. @c ms0 off. |
 * | @c mg80       | Portamento: every note slides in from the previous one over 80 ms. @c mg0 off. |
 * | @c k-8        | Detune the whole track by ±cents (−2400…2400). Two tracks a few cents apart read as one thick voice. |
 *
 * LFO shapes are @c 0 sine (the default), @c 1 triangle, @c 2 square — that is
 * a trill rather than a waver — and @c 3 a falling ramp.
 *
 * Both LFOs are sampled on the sequencer's own 120 Hz tick, so 1–10 Hz is the
 * range that sounds like a smooth waver; past that it becomes a deliberately
 * stepped effect, and 20 Hz is the ceiling. On an @c \@n noise track only
 * @c mp does anything: that generator's volume moves in 6 dB steps, far too
 * coarse for a tremolo or an envelope, so a drum keeps the flat level its
 * @c v gave it.
 *
 * ### Defining your own waveforms
 *
 * @c \@0 … @c \@15 pick one of the chip's 16 waveform slots. Slots 0–7 hold
 * the factory tones; slots **8–15 start silent and are yours**. Fill one and
 * the track playing it changes timbre — this is the one knob that changes what
 * a voice *is* rather than how it moves.
 *
 * A waveform is 32 samples of 4 bits, so it is written as **32 hex digits**,
 * @c 0 the bottom of the wave, @c f the top and @c 8 the middle (silence).
 * Either write it in the music …
 *
 * @code
 *   //                     rise from the middle ... and fall back
 *   sndBgmPlay("@w8={89abcdeffedcba98 7654321001234567} @8 t120 o4 l8 cdefg");
 * @endcode
 *
 * … or set it from code with @ref sndSetWave, which takes the same digits:
 *
 * @code
 *   sndSetWave( 8, "89abcdeffedcba98 7654321001234567" );   // a triangle
 *   sndSetWave( 9, "ffffffffffffffff 0000000000000000" );   // a hard square
 *   sndBgmPlay("@8 t120 o4 l8 cdefg", "@9 t120 o3 l4 c g");
 * @endcode
 *
 * Whitespace and @c | between digits are ignored, so a shape can be grouped
 * however it reads best. Fewer than 32 digits are padded with @c 8, and the
 * definition is free to sit anywhere in a track — a looping piece re-reads it
 * on every wrap at no cost, since nothing is sent to the chip unless the shape
 * actually changed.
 *
 * @note Waveform slots are global, not per track: @c \@w8 in one track
 *       redefines slot 8 for every track using it, which is what makes it
 *       usable as a shared instrument. Redefining a slot *while* it sounds
 *       changes the note in flight.
 *
 * @warning Slots 0–7 can be overwritten too, but @ref sndSfx builds its presets
 *          out of them — change those and the sound effects change with them.
 *          Keep your own timbres in 8–15 unless that is what you want.
 *
 * @param t0  Track 0 (usually the melody). Required.
 * @param t1  Track 1 (usually the bass), or @c nullptr.
 * @param t2  Track 2 (usually harmony), or @c nullptr.
 * @param t3  Track 3, or @c nullptr.
 * @param t4  Track 4, or @c nullptr.
 * @param t5  Track 5 (often @c \@n drums), or @c nullptr.
 */
void sndBgmPlay( const char* t0,
                 const char* t1 = 0,
                 const char* t2 = 0,
                 const char* t3 = 0,
                 const char* t4 = 0,
                 const char* t5 = 0 );

/**
 * @brief Same as @ref sndBgmPlay, but stops at the end instead of looping.
 *
 * Use this for jingles — stage clear, game over, a fanfare — where the music is
 * a one-shot event rather than a backdrop.
 */
void sndBgmPlayOnce( const char* t0,
                     const char* t1 = 0,
                     const char* t2 = 0,
                     const char* t3 = 0,
                     const char* t4 = 0,
                     const char* t5 = 0 );

/**
 * @brief The ready-made pieces of music, for @ref sndBgmPreset.
 *
 * Four short loops and two jingles, covering what most games actually need, so
 * that a game can have music without anyone writing a note of MML. Each is
 * arranged for this chip: two to four bars a track, and every track either the
 * same length as the shortest or an exact multiple of it — tracks loop
 * independently, and that is what keeps them in phase.
 */
enum SndBgm {
  BGM_TITLE,      /**< Calm and bright — title screens, menus, a quiet hub.    */
  BGM_ACTION,     /**< Driving, with drums — arcade action, a shooter, a chase.*/
  BGM_BOSS,       /**< Minor and urgent, with drums — a boss, a timer running. */
  BGM_PUZZLE,     /**< Slow and sparse — puzzles, a map screen, a calm level.  */
  BGM_CLEAR,      /**< One-shot fanfare — stage clear, a win. Does NOT loop.   */
  BGM_GAMEOVER,   /**< One-shot fall — game over. Does NOT loop.               */

  BGM_COUNT       /**< Number of presets (not a piece of music).               */
};

/**
 * @brief Play one of the ready-made pieces (@ref SndBgm).
 *
 * The loops (@ref BGM_TITLE … @ref BGM_PUZZLE) play forever, exactly as if their
 * tracks had been passed to @ref sndBgmPlay; the two jingles (@ref BGM_CLEAR,
 * @ref BGM_GAMEOVER) stop at the end, like @ref sndBgmPlayOnce. Either way they
 * replace whatever was playing — so once a jingle ends the game is silent until
 * something starts a loop again (@ref sndBgmIsPlaying tells you when).
 *
 * Write your own MML with @ref sndBgmPlay when the game wants a piece of its
 * own; these exist so that it never has to be silent while waiting for one.
 *
 * @param id  One of @ref SndBgm. Anything out of range does nothing.
 */
void sndBgmPreset( SndBgm id );

/** @brief Stop the music immediately (sound effects keep working). */
void sndBgmStop();

/** @brief True while music is still playing — useful after @ref sndBgmPlayOnce. */
bool sndBgmIsPlaying();

/**
 * @brief Master volume trim for music, as a percentage (0–100, default 100).
 * @note Applies from the next note on; it does not re-scale notes already sounding.
 */
void sndBgmVolume( int pct );

/** @brief Master volume trim for sound effects, as a percentage (0–100, default 100). */
void sndSfxVolume( int pct );

/** @brief Echo delay a game gets without asking, in milliseconds. */
#define SND_ECHO_DEFAULT_MS   (100)
/** @brief Echo feedback a game gets without asking, as a percentage. */
#define SND_ECHO_DEFAULT_PCT  (50)

/**
 * @brief Set the echo applied to everything this helper plays.
 *
 * The APU has one global feedback delay on its output: every sound comes back
 * @p ms later at @p pct of its level, then again at @p pct of that, and so on.
 * Games get `sndEcho( SND_ECHO_DEFAULT_MS, SND_ECHO_DEFAULT_PCT )` -- 100 ms at
 * 50% -- by default; call this to change it or to switch it off. It covers
 * music, sound effects and `tone()` alike; there is no per-channel amount.
 *
 * May be called at any time, including before the first sound, and takes
 * effect immediately (echoes already in the air keep their old timing).
 *
 * @param ms   Delay, 1–170 ms (clamped). 0 or less switches the echo off.
 * @param pct  Feedback, 0–90 % (clamped). 0 switches the echo off. The echo
 *             adds to the dry signal, so a loud mix with a high @p pct clips.
 *
 * @code
 *   sndEcho( 0, 0 );      // dry, no echo
 *   sndEcho( 160, 35 );   // a longer, fainter slap-back
 * @endcode
 */
void sndEcho( int ms, int pct );

/**
 * @brief Define one of the 16 waveform slots, as 32 hex digits.
 *
 * The slot is what @c \@0 … @c \@15 select in the MML (and what @ref sndSfx
 * builds its tone presets out of), so this is how a game gives itself an
 * instrument of its own. See "Defining your own waveforms" above.
 *
 * @param slot   Waveform slot, 0–15. Keep to 8–15 unless you mean to change the
 *               factory tones — and with them the sound effects.
 * @param shape  32 hex digits, one per sample: @c 0 is the bottom of the wave,
 *               @c f the top, @c 8 the middle. Whitespace and @c | are ignored;
 *               a short shape is padded with @c 8 (silence).
 *
 * @code
 *   sndSetWave( 8, "89abcdeffedcba98 7654321001234567" );   // triangle
 *   sndBgmPlay ( "@8 t120 o4 l8 cdefg" );
 * @endcode
 */
void sndSetWave( int slot, const char* shape );

/**
 * @brief Same as @ref sndSetWave, from an array rather than a string.
 *
 * For waveforms a game computes rather than writes out — a wavetable sweep, a
 * shape built from a formula, one loaded from a file.
 *
 * @param slot     Waveform slot, 0–15.
 * @param samples  32 samples, each 0–15 (values outside that range are clamped).
 */
void sndSetWaveData( int slot, const unsigned char* samples );

/** @brief Restore all 16 waveform slots to the factory table. */
void sndResetWaves();

/** @brief Stop everything — music and all sound effects. */
void sndStopAll();
