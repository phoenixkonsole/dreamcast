// Silent sound hardware for the host: keeps time so that voices end when they
// should, and pulls stream data at the right pace.
#include "log.h"
#include "port.h"
#include "snd_hw.h"
#include "ssl_lib.h"

static struct { bool on, loop; int64_t end; play_information *stream; } V[64];
static int64_t Now() { return port_TimeUS(); }
bool shw_Init() { return true; }
void shw_Close() {}
bool shw_Load(int file) {
  if (SoundFiles[file].sample_length > 0) return true;
  return SoundLoadWaveFile(SoundFiles[file].name, 1.0f, file, false, true);
}
bool shw_Play(int v, int file, bool loop, int, int, float, float) {
  if (!shw_Load(file)) return false;
  V[v] = {true, loop, Now() + SoundFiles[file].np_sample_length * 1000000LL / 22050, nullptr};
  return true;
}
static int Samples(play_information *i) {
  int n = i->m_stream_size;
  if (i->m_stream_format & (SIF_STREAMING_16_M | SIF_STREAMING_16_S)) n /= 2;
  if (i->m_stream_format & (SIF_STREAMING_8_S | SIF_STREAMING_16_S)) n /= 2;
  return n;
}
bool shw_PlayStream(int v, play_information *i) {
  V[v] = {true, false, Now() + Samples(i) * 1000000LL / 22050, i};
  return true;
}
void shw_Volume(int, float, float) {}
void shw_Pause(int, bool) {}
void shw_EndLoop(int v) { V[v].loop = false; }
void shw_Stop(int v) { V[v].on = false; }
bool shw_Playing(int v) {
  if (V[v].on && !V[v].loop && !V[v].stream && Now() > V[v].end) V[v].on = false;
  return V[v].on;
}
void shw_Frame() {
  for (auto &v : V)
    if (v.on && v.stream && Now() > v.end) {
      auto *i = v.stream;
      i->m_stream_data = i->m_stream_cback(i->user_data, i->m_stream_handle, &i->m_stream_size);
      if (!i->m_stream_data) v.on = false;
      else v.end += Samples(i) * 1000000LL / 22050;
    }
}
