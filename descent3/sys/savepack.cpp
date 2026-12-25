#include "savepack.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace savepack {

constexpr uint32_t kTop = 1u << 24;

void Models::Reset() {
  uint16_t *p = reinterpret_cast<uint16_t *>(this);
  std::fill_n(p, sizeof(*this) / 2, 1024);
}

static int LenClass(int n) { return std::min(n - kMinMatch, 3); }
static int LitClass(uint8_t prev) { return prev >> 5; }

// Distances as in LZMA: a slot of two leading bits and their place, the rest plain.
static int SlotOf(uint32_t d) {
  if (d < 4)
    return d;
  const int top = 31 - __builtin_clz(d);
  return top * 2 + (d >> (top - 1) & 1);
}

// --------------------------------------------------------------- writer

Writer::Writer(size_t head) : Used(head), Room(head + 49152) {
  M.Reset();
  std::fill_n(Head, 4096, uint16_t(0xffff));
  std::fill_n(Prev, kWindow, uint16_t(0xffff));
  Out = static_cast<uint8_t *>(calloc(1, Room));
  Ok = Out != nullptr;
}

Writer::~Writer() { free(Out); }

void Writer::Put(uint8_t b) {
  if (Used == Room && Ok) {
    uint8_t *n = static_cast<uint8_t *>(realloc(Out, Room + 16384));
    if (n) {
      Out = n;
      Room += 16384;
    }
    Ok = n != nullptr;
  }
  if (Ok)
    Out[Used++] = b;
}

void Writer::ShiftLow() {
  if (uint32_t(Low) < 0xff000000u || Low >> 32) {
    uint8_t c = Cache;
    do {
      Put(c + uint8_t(Low >> 32));
      c = 0xff;
    } while (--CacheSize);
    Cache = uint8_t(Low >> 24);
  }
  CacheSize++;
  Low = uint32_t(Low) << 8;
}

void Writer::Bit(uint16_t &p, int bit) {
  const uint32_t bound = (Range >> 11) * p;
  if (!bit) {
    Range = bound;
    p += (2048 - p) >> 5;
  } else {
    Low += bound;
    Range -= bound;
    p -= p >> 5;
  }
  while (Range < kTop) {
    Range <<= 8;
    ShiftLow();
  }
}

void Writer::Direct(uint32_t v, int bits) {
  while (bits--) {
    Range >>= 1;
    if (v >> bits & 1)
      Low += Range;
    while (Range < kTop) {
      Range <<= 8;
      ShiftLow();
    }
  }
}

void Writer::Tree(uint16_t *p, int bits, uint32_t v) {
  uint32_t m = 1;
  while (bits--) {
    const int b = v >> bits & 1;
    Bit(p[m], b);
    m = m * 2 + b;
  }
}

void Writer::Length(int kind, int n, int pos) {
  n -= kMinMatch;
  Bit(M.choice[kind][0], n >= 8);
  if (n < 8)
    return Tree(M.low[kind][pos], 3, n);
  Bit(M.choice[kind][1], n >= 16);
  if (n < 16)
    return Tree(M.mid[kind], 3, n - 8);
  Tree(M.high[kind], 8, n - 16);
}

static unsigned Hash(const uint8_t *p) {
  return ((p[0] | p[1] << 8 | p[2] << 16) * 0x9e3779b1u) >> 20;
}

void Writer::Insert(int at) {
  if (at + kMinMatch > Fill)
    return;
  uint16_t &h = Head[Hash(Buf + at)];
  Prev[at & (kWindow - 1)] = h;
  h = at;
}

int Writer::Find(int at, int end, int *dist) {
  const int most = std::min(end - at, kMaxMatch);
  if (most < kMinMatch)
    return 0;
  int best = 0;
  const uint8_t *s = Buf + at;
  if (Rep <= at) {
    int n = 0;
    while (n < most && s[n] == s[n - Rep])
      n++;
    if (n >= kMinMatch) {
      best = n;
      *dist = Rep;
      if (n > 32)
        return n;
      best++; // the last distance is cheap
    }
  }
  int c = Head[Hash(s)];
  for (int tries = 24; c != 0xffff && c < at && at - c < kWindow && tries; tries--) {
    const uint8_t *p = Buf + c;
    if (best < most && p[best] == s[best]) {
      int n = 0;
      while (n < most && s[n] == p[n])
        n++;
      if (n > best && n >= kMinMatch && (n > 3 || at - c < 2048)) {
        best = n;
        *dist = at - c;
      }
    }
    const int next = Prev[c & (kWindow - 1)];
    if (next >= c)
      break;
    c = next;
  }
  if (*dist == Rep && best) { // take back the bonus
    int n = 0;
    while (n < most && s[n] == s[n - Rep])
      n++;
    best = n;
  }
  return best;
}

void Writer::Encode(bool all) {
  while (Ok && At < Fill && (all || Fill - At >= kMaxMatch)) {
    int dist = 0;
    const int n = Find(At, Fill, &dist);
    const int p = Pos & 3;
    if (n < kMinMatch) {
      Bit(M.match[p][State], 0);
      Tree(M.literal[p][LitClass(At ? Buf[At - 1] : 0)], 8, Buf[At]);
      State = 0;
      Insert(At++);
      Pos++;
      continue;
    }
    Bit(M.match[p][State], 1);
    Bit(M.rep[State], dist == Rep);
    if (dist == Rep) {
      Length(1, n, p);
    } else {
      Length(0, n, p);
      const uint32_t d = dist - 1;
      const int slot = SlotOf(d);
      Tree(M.slot[LenClass(n)], 6, slot);
      if (slot >= 4) {
        const int bits = slot / 2 - 1;
        const uint32_t rest = d & ((1u << bits) - 1);
        if (bits > 4)
          Direct(rest >> 4, bits - 4);
        Tree(M.align, 4, bits > 4 ? rest & 15 : rest);
      }
      Rep = dist;
    }
    State = 1;
    for (int i = 0; i < n; i++)
      Insert(At + i);
    At += n;
    Pos += n;
  }
}

bool Writer::Write(const void *data, size_t n) {
  const uint8_t *s = static_cast<const uint8_t *>(data);
  while (n && Ok) {
    if (Fill == int(sizeof(Buf))) {
      // keep one window before the place that is packed next
      const int drop = kWindow;
      std::copy(Buf + drop, Buf + Fill, Buf);
      Fill -= drop;
      At -= drop;
      for (uint16_t &h : Head)
        h = h == 0xffff || h < drop ? 0xffff : h - drop;
      for (uint16_t &h : Prev)
        h = h == 0xffff || h < drop ? 0xffff : h - drop;
    }
    const size_t k = std::min(n, sizeof(Buf) - Fill);
    std::copy_n(s, k, Buf + Fill);
    Fill += k;
    s += k;
    n -= k;
    Encode(false);
  }
  return Ok;
}

uint8_t *Writer::Finish(size_t *size, size_t extra) {
  Encode(true);
  for (int i = 0; i < 5; i++)
    ShiftLow();
  while (extra-- && Ok)
    Put(0);
  if (!Ok)
    return nullptr;
  *size = Used;
  uint8_t *r = Out;
  Out = nullptr;
  return r;
}

// --------------------------------------------------------------- reader

void Reader::Start(Source s, void *arg) {
  M.Reset();
  Src = s;
  Arg = arg;
  Range = 0xffffffffu;
  Code = 0;
  Pos = Done = 0;
  Rep = 1;
  State = Left = 0;
  Bad = false;
  Next();
  for (int i = 0; i < 4; i++)
    Code = Code << 8 | Next();
}

int Reader::Next() {
  const int c = Bad ? -1 : Src(Arg);
  Bad = c < 0;
  return Bad ? 0 : c;
}

int Reader::Bit(uint16_t &p) {
  const uint32_t bound = (Range >> 11) * p;
  int bit = 0;
  if (Code < bound) {
    Range = bound;
    p += (2048 - p) >> 5;
  } else {
    Code -= bound;
    Range -= bound;
    p -= p >> 5;
    bit = 1;
  }
  while (Range < kTop) {
    Range <<= 8;
    Code = Code << 8 | Next();
  }
  return bit;
}

uint32_t Reader::Direct(int bits) {
  uint32_t v = 0;
  while (bits--) {
    Range >>= 1;
    const int b = Code >= Range;
    if (b)
      Code -= Range;
    v = v * 2 + b;
    while (Range < kTop) {
      Range <<= 8;
      Code = Code << 8 | Next();
    }
  }
  return v;
}

uint32_t Reader::Tree(uint16_t *p, int bits) {
  uint32_t m = 1;
  for (int i = 0; i < bits; i++)
    m = m * 2 + Bit(p[m]);
  return m - (1u << bits);
}

// one more byte in the window
bool Reader::Step() {
  if (!Left) {
    const int p = Done & 3;
    if (!Bit(M.match[p][State])) {
      const uint8_t prev = Done ? Win[(Done - 1) % kWindow] : 0;
      Win[Done % kWindow] = Tree(M.literal[p][LitClass(prev)], 8);
      Done++;
      State = 0;
      return !Bad;
    }
    const int rep = Bit(M.rep[State]);
    int n;
    if (!Bit(M.choice[rep][0]))
      n = Tree(M.low[rep][p], 3);
    else if (!Bit(M.choice[rep][1]))
      n = 8 + Tree(M.mid[rep], 3);
    else
      n = 16 + Tree(M.high[rep], 8);
    n += kMinMatch;
    if (!rep) {
      const int slot = Tree(M.slot[LenClass(n)], 6);
      uint32_t d = slot;
      if (slot >= 4) {
        const int bits = slot / 2 - 1;
        if (bits > 13) {
          Bad = true;
          return false;
        }
        const uint32_t high = bits > 4 ? Direct(bits - 4) << 4 : 0;
        d = (uint32_t(2 | (slot & 1)) << bits) + high + Tree(M.align, 4);
      }
      Rep = d + 1;
    }
    State = 1;
    Left = n;
    if (uint32_t(Rep) > Done || Rep > kWindow)
      Bad = true;
  }
  if (Bad)
    return false;
  Win[Done % kWindow] = Win[(Done - Rep) % kWindow];
  Done++;
  Left--;
  return true;
}

size_t Reader::Read(void *to, size_t n, uint32_t size) {
  uint8_t *d = static_cast<uint8_t *>(to);
  size_t k = 0;
  while (k < n && Pos < size) {
    if (Pos == Done && !Step())
      break;
    d[k++] = Win[Pos++ % kWindow];
  }
  return k;
}

bool Reader::Seek(uint32_t to, uint32_t size) {
  to = std::min(to, size);
  if (to + kWindow < Done)
    return false;
  while (Done < to && Step())
    ;
  Pos = std::min(to, Done);
  return true;
}

} // namespace savepack
