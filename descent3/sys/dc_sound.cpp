// The AICA behind snd_hw.h. Effects are ADPCM and stay in sound memory until
// somebody else needs the room. Music and speech come as 16 bit samples from
// the engine's decoder and run through a ring for each channel.
#include <algorithm>
#include <cmath>
#include <cstring>

#include <kos.h>
#include <dc/sound/aica_comm.h>
#include <dc/sound/sound.h>
#include <dc/spu.h>

#include "log.h"
#include "pack.h"
#include "port.h"
#include "snd_hw.h"
#include "ssl_lib.h"

namespace {
constexpr int kVoices = 32, kStreams = 4, kRing = 16384; // samples, 0.74 s
constexpr int kFirst = 2, kStreamFirst = kFirst + kVoices;

struct Effect { uint32_t mem; int bytes, samples, rate; uint32_t used; };
Effect Fx[MAX_SOUND_FILES];
uint32_t Arena, Clock;
int ArenaSize;
bool Up;

struct Voice {
  bool on, loop, ending, paused;
  int file, stream;
  int64_t start, stop;
  int loopStart, loopEnd, rate, vol, pan, set; // set: what the channel has, see Even()
} V[kVoices];

struct Stream {
  int voice = -1; // or -1
  play_information *info;
  uint32_t ring[2];
  const int16_t *data;
  int left;       // samples per channel of data that are not in the ring yet
  int channels, rate, write, lastRead, queued;
  bool started, over;
} St[kStreams];

alignas(32) uint8_t Buffer[16384];

void Command(int channel, uint32_t what, uint32_t base, int type, int samples, bool loop, int from, int to, int rate,
             int vol, int pan) {
  AICA_CMDSTR_CHANNEL(tmp, cmd, chan);
  memset(tmp, 0, sizeof(tmp));
  cmd->cmd = AICA_CMD_CHAN;
  cmd->size = AICA_CMDSTR_CHANNEL_SIZE;
  cmd->cmd_id = channel;
  chan->cmd = what;
  chan->base = base;
  chan->type = type;
  chan->length = samples;
  chan->loop = loop;
  chan->loopstart = from;
  chan->loopend = to;
  chan->freq = rate;
  chan->vol = vol;
  chan->pan = pan;
  snd_sh4_to_aica(tmp, cmd->size);
}
void Update(int channel, int vol, int pan) {
  Command(channel, AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_VOL | AICA_CH_UPDATE_SET_PAN, 0, 0, 0, false, 0, 0, 0, vol,
          pan);
}
void Quiet(int channel) { Command(channel, AICA_CH_CMD_STOP, 0, 0, 0, false, 0, 0, 0, 0, 0); }

void Levels(Voice &v, float left, float right) {
  left = std::clamp(left, 0.0f, 1.0f), right = std::clamp(right, 0.0f, 1.0f);
  const float m = std::max(left, right);
  v.vol = (int)(m * 255);
  v.pan = m <= 0 ? 128 : right < left ? (int)(128 * right / left) : 255 - (int)(127 * left / right);
}

// Several machines that hum with the same sound add up beat for beat, four of
// them to more than the output can take. Together they get what as many
// different sounds would have, and all that hums leaves room for the rest.
int Even(const Voice &v) {
  if (!v.loop || v.stream >= 0)
    return v.vol;
  constexpr float kMost = 200;
  float all = 0, share = 1;
  for (int i = 0; i < kVoices; i++) {
    auto hums = [](const Voice &o) { return o.on && o.loop && !o.paused && o.stream < 0; };
    if (!hums(V[i]))
      continue;
    float sum = 0, squares = 0;
    bool first = true;
    for (int k = 0; k < kVoices; k++)
      if (hums(V[k]) && V[k].file == V[i].file) {
        first = first && k >= i;
        sum += V[k].vol, squares += V[k].vol * V[k].vol;
      }
    if (!first) // this sound is counted already
      continue;
    all += squares;
    if (V[i].file == v.file && sum > 0)
      share = sqrtf(squares) / sum;
  }
  if (all > kMost * kMost)
    share *= kMost / sqrtf(all);
  return (int)(v.vol * share);
}

bool Used(int file) {
  for (auto &v : V)
    if (v.on && v.stream < 0 && v.file == file && (v.loop || v.paused || port_TimeUS() < v.stop))
      return true;
  return false;
}

// First gap that is big enough. The list is short, so no bookkeeping.
uint32_t Gap(int bytes) {
  uint32_t at = Arena;
  for (bool moved = true; moved;) {
    moved = false;
    for (auto &f : Fx)
      if (f.mem && at < f.mem + f.bytes && f.mem < at + bytes) {
        at = f.mem + f.bytes;
        moved = true;
      }
  }
  return at + bytes <= Arena + ArenaSize ? at : 0;
}

void StreamStart(Stream &s) {
  const Voice &v = V[s.voice];
  for (int c = 0; c < s.channels; c++)
    Command(kStreamFirst + (&s - St) * 2 + c, AICA_CH_CMD_START, s.ring[c], AICA_SM_16BIT, kRing, true, 0, kRing,
            s.rate, v.vol, s.channels == 1 ? v.pan : c ? 255 : 0);
  s.started = true;
  s.lastRead = 0;
}

void NextData(Stream &s) {
  const int size = s.info->m_stream_size;
  const int f = s.info->m_stream_format;
  s.data = (const int16_t *)s.info->m_stream_data;
  s.channels = f & (SIF_STREAMING_16_S | SIF_STREAMING_8_S) ? 2 : 1;
  s.left = s.data ? size / (2 * s.channels) : 0;
}

void Feed(Stream &s) {
  Voice &v = V[s.voice];
  if (v.paused)
    return;
  if (s.started) {
    const int read = snd_get_pos(kStreamFirst + (&s - St) * 2);
    s.queued -= (read - s.lastRead) & (kRing - 1);
    s.lastRead = read;
    if (s.queued < 0) { // ran dry: go on right in front of the player
      s.write = (read + 1024) & (kRing - 32) & (kRing - 1);
      s.queued = 1024;
    }
    if (s.over && s.queued <= 64) {
      shw_Stop(s.voice);
      return;
    }
  }
  while (s.queued < kRing - 2048) {
    int n = std::min({2048, kRing - s.write, kRing - 1024 - s.queued});
    n &= ~15;
    if (n <= 0)
      break;
    int16_t *out = (int16_t *)Buffer; // n for the left one, then n for the right one
    int done = 0;
    while (done < n) {
      if (!s.left && !s.over) {
        s.info->m_stream_data = s.info->m_stream_cback(s.info->user_data, s.info->m_stream_handle, &s.info->m_stream_size);
        NextData(s);
        if (!s.left)
          s.over = true;
      }
      if (s.over) {
        memset(out + done, 0, (n - done) * 2);
        memset(out + n + done, 0, (n - done) * 2);
        break;
      }
      const int k = std::min(n - done, s.left);
      if (s.channels == 1) {
        memcpy(out + done, s.data, k * 2);
      } else {
        for (int i = 0; i < k; i++)
          out[done + i] = s.data[i * 2], out[n + done + i] = s.data[i * 2 + 1];
      }
      s.data += k * s.channels;
      s.left -= k;
      done += k;
    }
    for (int c = 0; c < s.channels; c++)
      spu_memload_sq(s.ring[c] + s.write * 2, out + c * n, n * 2);
    s.write = (s.write + n) & (kRing - 1);
    if (s.over && done == 0)
      break; // silence behind the end, the player runs into it
    s.queued += done;
  }
  if (!s.started)
    StreamStart(s);
}
} // namespace

bool shw_Init() {
  if (Up)
    return true;
  if (snd_init() < 0)
    return false;
  for (auto &s : St)
    for (auto &r : s.ring)
      if (!(r = snd_mem_malloc(kRing * 2)))
        return false;
  for (int n = 1700 * 1024; !Arena && n > 65536; n -= 16384)
    if ((Arena = snd_mem_malloc(n)))
      ArenaSize = n;
  LOG_INFO.printf("Sound memory: %d KB for effects", ArenaSize / 1024);
  pack_Meanwhile = shw_Frame;
  return Up = Arena != 0;
}
void shw_Close() {}

bool shw_Load(int file) {
  Effect &f = Fx[file];
  const PackEntry *e = pack_Find(SoundFiles[file].name);
  if (!e || e->kind() != PACK_SOUND)
    return false;
  f.used = ++Clock;
  const int bytes = (e->size + 31) & ~31;
  if (f.mem && f.bytes == bytes)
    return true;
  f.mem = 0;
  uint32_t at;
  while (!(at = Gap(bytes))) {
    Effect *oldest = nullptr;
    for (auto &o : Fx)
      if (o.mem && (!oldest || o.used < oldest->used) && !Used(&o - Fx))
        oldest = &o;
    if (!oldest)
      return false;
    oldest->mem = 0;
  }
  for (uint32_t done = 0; done < e->size; done += sizeof(Buffer)) {
    const uint32_t n = std::min<uint32_t>(sizeof(Buffer), e->size - done);
    alignas(32) static uint8_t part[sizeof(Buffer)]; // reading may feed the streams
    if (!pack_Read(e->offset + done, part, n))
      return false;
    spu_memload_sq(at + done, part, (n + 31) & ~31);
  }
  f = {at, bytes, (int)e->a, 22050 >> e->format(), f.used};
  return true;
}

bool shw_Play(int n, int file, bool loop, int from, int to, float left, float right) {
  if (!shw_Load(file))
    return false;
  const Effect &f = Fx[file];
  Voice &v = V[n];
  v = Voice{true, loop, false, false, file, -1};
  const int shift = f.rate == 22050 ? 0 : f.rate == 11025 ? 1 : 2;
  v.loopStart = from >> shift, v.loopEnd = to >> shift, v.rate = f.rate;
  if (v.loopEnd <= v.loopStart || v.loopEnd > f.samples)
    v.loopStart = 0, v.loopEnd = f.samples;
  Levels(v, left, right);
  v.start = port_TimeUS();
  v.stop = v.start + f.samples * 1000000LL / f.rate;
  Command(kFirst + n, AICA_CH_CMD_START, f.mem, AICA_SM_ADPCM, f.samples, loop, v.loopStart, loop ? v.loopEnd : f.samples,
          f.rate, v.set = Even(v), v.pan);
  return true;
}

bool shw_PlayStream(int n, play_information *info) {
  if (info->m_stream_format & (SIF_STREAMING_8_M | SIF_STREAMING_8_S))
    return false;
  for (auto &s : St)
    if (s.voice < 0) {
      V[n] = Voice{true, false, false, false, -1, (int)(&s - St)};
      Levels(V[n], info->left_volume, info->right_volume);
      s.voice = n;
      s.info = info;
      s.rate = 22050;
      s.write = s.lastRead = s.queued = 0;
      s.started = s.over = false;
      NextData(s);
      Feed(s);
      return true;
    }
  return false;
}

void shw_Volume(int n, float left, float right) {
  Voice &v = V[n];
  Levels(v, left, right);
  if (v.stream < 0) {
    Update(kFirst + n, v.set = Even(v), v.pan);
  } else if (St[v.stream].started) {
    for (int c = 0; c < St[v.stream].channels; c++)
      Update(kStreamFirst + v.stream * 2 + c, v.vol, St[v.stream].channels == 1 ? v.pan : c ? 255 : 0);
  }
}

void shw_Pause(int n, bool paused) {
  Voice &v = V[n];
  v.paused = paused;
  if (v.stream >= 0) {
    Stream &s = St[v.stream];
    if (paused) {
      for (int c = 0; c < s.channels; c++)
        Quiet(kStreamFirst + v.stream * 2 + c);
      s.started = false;
    } else {
      s.write = s.lastRead = s.queued = 0;
      Feed(s);
    }
  } else if (paused) {
    Quiet(kFirst + n);
  } else if (v.loop) {
    const Effect &f = Fx[v.file];
    Command(kFirst + n, AICA_CH_CMD_START, f.mem, AICA_SM_ADPCM, f.samples, true, v.loopStart, v.loopEnd, f.rate,
            v.set = Even(v), v.pan);
  } else {
    v.stop = 0; // the rest of a short sound is not worth the trouble
  }
}

void shw_EndLoop(int n) {
  Voice &v = V[n];
  if (!v.loop)
    return;
  const int64_t len = (v.loopEnd - v.loopStart) * 1000000LL / v.rate, t = port_TimeUS() - v.start;
  v.loop = false;
  v.ending = true;
  v.stop = port_TimeUS() + (len > 0 ? len - t % len : 0);
}

void shw_Stop(int n) {
  Voice &v = V[n];
  if (!v.on)
    return;
  v.on = false;
  if (v.stream >= 0) {
    Quiet(kStreamFirst + v.stream * 2);
    Quiet(kStreamFirst + v.stream * 2 + 1);
    St[v.stream].voice = -1;
  } else {
    Quiet(kFirst + n);
  }
}

bool shw_Playing(int n) {
  Voice &v = V[n];
  if (v.on && v.stream < 0 && !v.loop && !v.paused && port_TimeUS() >= v.stop)
    shw_Stop(n);
  return v.on;
}

void shw_Frame() {
  static bool busy; // the decoder reads from the disc, which calls this again
  if (busy || !Up)
    return;
  busy = true;
  for (auto &s : St)
    if (s.voice >= 0)
      Feed(s);
  for (int i = 0; i < kVoices; i++)
    if (V[i].ending)
      shw_Playing(i);
  for (int i = 0; i < kVoices; i++) // others came or went
    if (Voice &v = V[i]; v.on && v.loop && !v.paused && v.stream < 0)
      if (const int vol = Even(v); vol != v.set)
        Update(kFirst + i, v.set = vol, v.pan);
  busy = false;
}
