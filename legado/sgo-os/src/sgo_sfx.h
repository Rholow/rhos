/* RhOS interface sounds: original, synthesized at start-up (no sample files), mixed by a background thread
 * and played through sgo_audio (direct ALSA PCM). Never blocks the caller: if the codec is busy or absent the
 * sound is simply skipped. */
#ifndef SGO_SFX_H
#define SGO_SFX_H
#include <stdint.h>

enum { SFX_NAV, SFX_CONFIRM, SFX_BACK, SFX_OPEN, SFX_ERROR, SFX_BOOT, SFX_SLEEP, SFX_WAKE, SFX_TICK, SFX_TOGGLE_ON, SFX_TOGGLE_OFF, SFX_TAB, SFX_COUNT };

void sfx_init(void);                 /* builds every sound (~40 ms of CPU), starts the mixer thread */
void sfx_init_data_only(void);       /* builds the sounds without the mixer (sfx_data only) */
void sfx_play(int id);
void sfx_enable(int on);             /* interface sounds on/off */
void sfx_gain(int pct);              /* 0..100, interface sounds only */
void sfx_suspend(int on);            /* 1 = release the codec now (an app/game takes over), 0 = allowed again */
const int16_t *sfx_data(int id, int *frames);   /* for tests: interleaved stereo 48 kHz */
#endif
