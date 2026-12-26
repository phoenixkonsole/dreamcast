// The AICA behind snd_hw.h. Effects are ADPCM and stay in sound memory until
// somebody else needs the room. Music and speech come as 16 bit samples from
// the engine's decoder and run through a ring for each channel. So do effects
// that are longer than what a channel can play in one go: they wait in sound
// memory like the others, and the SH4 decodes them bit by bit.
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
constexpr int kVoices = 32, kMusic = 4, kLong = 6, kStreams = kMusic + kLong;
constexpr int kRing = 16384, kLongRing = 8192; // samples, 0.74 s and 0.37 s
constexpr int kLongest = 65534;                // samples of a channel
constexpr int kFirst = 2, kStreamFirst = kFirst + kVoices;

struct Effect { uint32_t mem; int bytes, samples, rate; uint32_t used; };
Effect Fx[MAX_SOUND_FILES];
uint32_t Arena, Clock;
int ArenaSize;
bool Up;
bool Busy; // a stream is being fed; its decoder reads from the disc, which calls shw_Frame()

struct Voice {
  bool on, loop, ending, paused;
  int file, stream;
  int64_t start, stop;
  int loopStart, loopEnd, rate, vol, pan, set; // set: what the channel has, see Even()
} V[kVoices];

struct Adpcm { int value = 0, step = 127; };

struct Stream {
  int voice = -1; // or -1
  int size;       // of the ring
  play_information *info;
  uint32_t ring[2];
  const int16_t *data;
  int left;       // samples per channel of data that are not in the ring yet
  int channels, rate, write, lastRead, queued, silence; // the silence behind the end is a part of what is queued
  int at;         // a long effect: the next sample
  Adpcm now, atLoop;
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
  if (!v.loop)
    return v.vol;
  constexpr float kMost = 200;
  float all = 0, share = 1;
  for (int i = 0; i < kVoices; i++) {
    auto hums = [](const Voice &o) { return o.on && o.loop && !o.paused; };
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
    if (v.on && v.file == file && (v.loop || v.paused || v.stream >= 0 || port_TimeUS() < v.stop))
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
  Voice &v = V[s.voice];
  v.set = Even(v);
  for (int c = 0; c < s.channels; c++)
    Command(kStreamFirst + (&s - St) * 2 + c, AICA_CH_CMD_START, s.ring[c], AICA_SM_16BIT, s.size, true, 0, s.size,
            s.rate, v.set, s.channels == 1 ? v.pan : c ? 255 : 0);
  s.started = true;
  s.lastRead = 0;
}

// The next samples of a long effect, not more than n.
void Decode(Stream &s, int n) {
  static int16_t out[2048];
  alignas(32) static uint8_t in[1024 + 32];
  const Voice &v = V[s.voice];
  const Effect &f = Fx[v.file];
  if (v.loop && s.at >= v.loopEnd)
    s.at = v.loopStart, s.now = s.atLoop;
  const int end = v.loop || v.ending ? v.loopEnd : f.samples;
  if (v.loop && s.at < v.loopStart)
    n = std::min(n, v.loopStart - s.at);
  n = std::clamp(end - s.at, 0, std::min(n, 2048));
  s.data = out;
  s.left = n;
  if (!n)
    return;
  const int first = s.at / 2 & ~3;
  spu_memread(in, f.mem + first, (s.at + n + 1) / 2 - first);
  static const int16_t faster[8] = {230, 230, 230, 230, 307, 409, 512, 614};
  int value = s.now.value, step = s.now.step;
  for (int i = 0; i < n; i++) {
    const int k = s.at + i - first * 2, c = in[k >> 1] >> (k & 1) * 4 & 15;
    const int d = std::min(step * ((c & 7) * 2 + 1) >> 3, 32767);
    value = std::clamp(value + (c & 8 ? -d : d), -32768, 32767);
    step = std::clamp(step * faster[c & 7] >> 8, 127, 24576);
    out[i] = value;
  }
  s.now = {value, step};
  s.at += n;
  if (s.at == v.loopStart)
    s.atLoop = s.now;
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
    s.queued -= (read - s.lastRead) & (s.size - 1);
    s.lastRead = read;
    if (s.queued < 0) { // ran dry: go on right in front of the player
      s.write = (read + 1024) & (s.size - 32);
      s.queued = 1024;
    }
    if (s.over && s.queued - s.silence <= 64) {
      shw_Stop(s.voice);
      return;
    }
  }
  while (s.queued < s.size - 2048) {
    int n = std::min({2048, s.size - s.write, s.size - 1024 - s.queued});
    n &= ~15;
    if (n <= 0)
      break;
    int16_t *out = (int16_t *)Buffer; // n for the left one, then n for the right one
    int done = 0;
    while (done < n) {
      if (!s.left && !s.over) {
        if (s.info) {
          s.info->m_stream_data =
              s.info->m_stream_cback(s.info->user_data, s.info->m_stream_handle, &s.info->m_stream_size);
          NextData(s);
        } else {
          Decode(s, n - done);
        }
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
    s.write = (s.write + n) & (s.size - 1);
    s.queued += n;
    s.silence += n - done; // the player runs into it before it is stopped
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
  for (int i = 0; i < kStreams; i++) {
    St[i].size = i < kMusic ? kRing : kLongRing;
    for (int c = 0; c < (i < kMusic ? 2 : 1); c++)
      if (!(St[i].ring[c] = snd_mem_malloc(St[i].size * 2)))
        return false;
  }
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
  f = {at, bytes, (int)e->a, 22050, f.used};
  return true;
}

bool shw_Play(int n, int file, bool loop, int from, int to, float left, float right) {
  if (!shw_Load(file))
    return false;
  const Effect &f = Fx[file];
  Voice &v = V[n];
  v = Voice{true, loop, false, false, file, -1};
  v.loopStart = from, v.loopEnd = to, v.rate = f.rate;
  if (v.loopEnd <= v.loopStart || v.loopEnd > f.samples)
    v.loopStart = 0, v.loopEnd = f.samples;
  Levels(v, left, right);
  v.start = port_TimeUS();
  if (f.samples > kLongest) {
    for (int i = kMusic; i < kStreams; i++)
      if (Stream &s = St[i]; s.voice < 0) {
        v.stream = i;
        s.voice = n;
        s.info = nullptr;
        s.channels = 1;
        s.rate = f.rate;
        s.left = s.at = s.write = s.lastRead = s.queued = s.silence = 0;
        s.now = s.atLoop = Adpcm{};
        s.started = s.over = false;
        Feed(s);
        return true;
      }
    // all taken: without its end
    v.loopEnd = std::min(v.loopEnd, kLongest);
    if (v.loopStart >= v.loopEnd)
      v.loopStart = 0;
  }
  const int samples = std::min(f.samples, kLongest);
  v.stop = v.start + samples * 1000000LL / f.rate;
  Command(kFirst + n, AICA_CH_CMD_START, f.mem, AICA_SM_ADPCM, samples, loop, v.loopStart, loop ? v.loopEnd : samples,
          f.rate, v.set = Even(v), v.pan);
  return true;
}

bool shw_PlayStream(int n, play_information *info) {
  if (info->m_stream_format & (SIF_STREAMING_8_M | SIF_STREAMING_8_S))
    return false;
  for (int i = 0; i < kMusic; i++)
    if (Stream &s = St[i]; s.voice < 0) {
      V[n] = Voice{true, false, false, false, -1, i};
      Levels(V[n], info->left_volume, info->right_volume);
      s.voice = n;
      s.info = info;
      s.rate = 22050;
      s.write = s.lastRead = s.queued = s.silence = 0;
      s.started = s.over = false;
      const bool was = Busy;
      Busy = true;
      NextData(s);
      Feed(s);
      Busy = was;
      return true;
    }
  return false;
}

static void Send(int n) {
  Voice &v = V[n];
  v.set = Even(v);
  if (v.stream < 0) {
    Update(kFirst + n, v.set, v.pan);
  } else if (const Stream &s = St[v.stream]; s.started) {
    for (int c = 0; c < s.channels; c++)
      Update(kStreamFirst + v.stream * 2 + c, v.set, s.channels == 1 ? v.pan : c ? 255 : 0);
  }
}

void shw_Volume(int n, float left, float right) {
  Voice &v = V[n];
  Levels(v, left, right);
  Send(n);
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
      s.write = s.lastRead = s.queued = s.silence = 0;
      const bool was = Busy;
      Busy = true;
      Feed(s);
      Busy = was;
    }
  } else if (paused) {
    Quiet(kFirst + n);
  } else if (v.loop) {
    const Effect &f = Fx[v.file];
    Command(kFirst + n, AICA_CH_CMD_START, f.mem, AICA_SM_ADPCM, std::min(f.samples, kLongest), true, v.loopStart,
            v.loopEnd, f.rate,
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
  if (Busy || !Up)
    return;
  Busy = true;
  for (auto &s : St)
    if (s.voice >= 0)
      Feed(s);
  for (int i = 0; i < kVoices; i++)
    if (V[i].ending)
      shw_Playing(i);
  for (int i = 0; i < kVoices; i++) // others came or went
    if (const Voice &v = V[i]; v.on && v.loop && !v.paused && Even(v) != v.set)
      Send(i);
  Busy = false;
}
