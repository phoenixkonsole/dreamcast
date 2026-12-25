// The sound output behind the audio calls in compat/SDL.h. GNU GPL v2.
#ifdef _arch_dreamcast
#include <kos.h>
#undef LIST_HEAD
#endif
#include "SDL.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static SDL_AudioSpec spec;
static bool isOpen = false, paused = true;

#ifdef _arch_dreamcast
#include <kos.h>
#include <dc/sound/sound.h>
#include <dc/sound/stream.h>

static snd_stream_hnd_t stream = SND_STREAM_INVALID;
static unsigned char block[16384] __attribute__((aligned(32)));
static mutex_t lock = MUTEX_INITIALIZER;

static void *Fill( snd_stream_hnd_t, int want, int *got)
{
  if( want>(int)sizeof(block)) want = sizeof(block);
  spec.callback( spec.userdata, block, want);
  *got = want;
  return block;
}

SDL_AudioDeviceID SDL_OpenAudioDevice( const char*, int, const SDL_AudioSpec *want, SDL_AudioSpec *have, int)
{
  if( want->format!=AUDIO_S16LSB) return 0;
  spec = *want;
  spec.size = spec.samples*spec.channels*2;
  *have = spec;
  snd_stream_init();
  stream = snd_stream_alloc( Fill, SND_STREAM_BUFFER_MAX/4);
  if( stream==SND_STREAM_INVALID) return 0;
  isOpen = true;
  return 1;
}
void SDL_PauseAudioDevice( SDL_AudioDeviceID, int pause)
{
  if( !isOpen || paused==(pause!=0)) return;
  paused = pause!=0;
  if( paused) snd_stream_stop(stream); else snd_stream_start( stream, spec.freq, spec.channels==2);
}
void SDL_CloseAudioDevice( SDL_AudioDeviceID)
{
  if( isOpen) snd_stream_destroy(stream);
  isOpen = false;
}
void SDL_LockAudioDevice( SDL_AudioDeviceID)   { mutex_lock(&lock); }
void SDL_UnlockAudioDevice( SDL_AudioDeviceID) { mutex_unlock(&lock); }
void Sam_PollAudio(void) { if( isOpen && !paused) snd_stream_poll(stream); }

#else

// PC: no sound card. The sound is taken in step with the frames and written to
// SAM_WAV (raw samples) if that is set.
static FILE *dump = NULL;

SDL_AudioDeviceID SDL_OpenAudioDevice( const char*, int, const SDL_AudioSpec *want, SDL_AudioSpec *have, int)
{
  spec = *want;
  spec.size = spec.samples*spec.channels*2;
  *have = spec;
  if( getenv("SAM_WAV")) dump = fopen( getenv("SAM_WAV"), "wb");
  isOpen = true;
  return 1;
}
void SDL_PauseAudioDevice( SDL_AudioDeviceID, int pause) { paused = pause!=0; }
void SDL_CloseAudioDevice( SDL_AudioDeviceID) { isOpen = false; if( dump) fclose(dump); dump = NULL; }
void SDL_LockAudioDevice( SDL_AudioDeviceID) {}
void SDL_UnlockAudioDevice( SDL_AudioDeviceID) {}
void Sam_PollAudio(void)
{
  static unsigned char block[8192];
  if( !isOpen || paused) return;
  int len = spec.freq/30*spec.channels*2;
  if( len>(int)sizeof(block)) len = sizeof(block);
  spec.callback( spec.userdata, block, len);
  if( dump) fwrite( block, 1, len, dump);
}
#endif
