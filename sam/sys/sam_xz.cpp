// See sam_xz.h. LZMA2 with lc=0 lp=2 pb=2: saved games are made of 32-bit words. GNU GPL v2.
#include "sam_xz.h"
#include <stdlib.h>
#include <string.h>

uint32_t Sam_Crc32(uint32_t crc, const void *data, size_t size) {
    static uint32_t table[256];
    if (!table[1]) for (unsigned i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
        table[i] = c;
    }
    crc = ~crc;
    for (const uint8_t *p = (const uint8_t *)data; size--; ++p) crc = crc >> 8 ^ table[(crc ^ *p) & 255];
    return ~crc;
}

namespace {

enum { LC = 0, LP = 2, PB = 2, MINLEN = 2, MAXLEN = 273 };
// places in XzProbs
enum { IS_MATCH = 0, IS_REP = 192, IS_REP0 = 204, IS_REP1 = 216, IS_REP2 = 228, REP0_LONG = 240, SLOT = 432, SPECIAL = 688,
       ALIGN = 816, LEN = 832, REPLEN = LEN + 2 + 256 + 256, LITERAL = REPLEN + 2 + 256 + 256 };

void Reset(XzProbs &p) { for (unsigned i = 0; i < sizeof(p.p) / 2; ++i) p.p[i] = 1024; }
void Put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = v >> 8 * i; }
uint32_t Get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
int AfterLiteral(int s) { return s < 4 ? 0 : s < 10 ? s - 3 : s - 6; }
const uint8_t MAGIC[12] = { 0xFD, '7', 'z', 'X', 'Z', 0, 0, 1, 0x69, 0x22, 0xDE, 0x36 };
int Vli(uint8_t *p, uint32_t v) { int n = 0; while (v > 127) p[n++] = v | 128, v >>= 7; p[n++] = v; return n; }

}  // namespace

// ------------------------------------------------------------------ writing

void XzWriter::Byte(uint8_t b) { if (used < room) out[used] = b; ++used; }

void XzWriter::ShiftLow() {
    if (low < 0xFF000000u || low >> 32) {
        const uint8_t carry = low >> 32;
        do { Byte(cache + carry); cache = 0xFF; } while (--cacheSize);
        cache = low >> 24;
    }
    ++cacheSize;
    low = (low & 0x00FFFFFF) << 8;
}

void XzWriter::Bit(uint16_t &p, int bit) {
    const uint32_t bound = (range >> 11) * p;
    if (bit) low += bound, range -= bound, p -= p >> 5;
    else range = bound, p += (2048 - p) >> 5;
    while (range < 1u << 24) range <<= 8, ShiftLow();
}

void XzWriter::Direct(uint32_t v, int bits) {
    while (bits--) {
        range >>= 1;
        if (v >> bits & 1) low += range;
        while (range < 1u << 24) range <<= 8, ShiftLow();
    }
}

void XzWriter::Tree(uint16_t *p, int bits, unsigned v) {
    unsigned m = 1;
    while (bits--) { const int b = v >> bits & 1; Bit(p[m], b); m = m << 1 | b; }
}

void XzWriter::Reverse(uint16_t *p, int bits, unsigned v) {
    unsigned m = 1;
    for (; bits--; v >>= 1) { Bit(p[m], v & 1); m = m << 1 | (v & 1); }
}

void XzWriter::Length(uint16_t *p, int len, int ps) {
    len -= MINLEN;
    if (len < 8) { Bit(p[0], 0); Tree(p + 2 + ps * 8, 3, len); return; }
    Bit(p[0], 1);
    if (len < 16) { Bit(p[1], 0); Tree(p + 2 + 128 + ps * 8, 3, len - 8); return; }
    Bit(p[1], 1);
    Tree(p + 2 + 256, 8, len - 16);
}

void XzWriter::OpenChunk() {
    chunk = used;  chunkStart = coded;
    used += coded ? 5 : 6;
    low = 0;  range = 0xFFFFFFFFu;  cache = 0;  cacheSize = 1;
}

void XzWriter::CloseChunk() {
    for (int i = 0; i < 5; ++i) ShiftLow();
    const bool first = chunkStart == 0;
    const uint32_t raw = coded - chunkStart - 1, packed = used - chunk - (first ? 6 : 5) - 1;
    if (used > room) return;
    uint8_t *p = out + chunk;
    p[0] = (first ? 0xE0 : 0x80) | raw >> 16;
    p[1] = raw >> 8;  p[2] = raw;  p[3] = packed >> 8;  p[4] = packed;
    if (first) p[5] = (PB * 5 + LP) * 9 + LC;
}

void XzWriter::Begin(XzWork *work, uint8_t *o, size_t n) {
    w = work;  out = o;  room = n;  used = 0;
    fill = pos = 0;  total = coded = crc = 0;  state = 0;  haveNext = false;
    memset(rep, 0, sizeof(rep));
    memset(w->head, 0xFF, sizeof(w->head));
    Reset(w->probs);
    for (int i = 0; i < 12; ++i) Byte(MAGIC[i]);
    uint8_t h[12] = { 2, 0, 0x21, 1, 4 };          // LZMA2, 16 KB
    Put32(h + 8, Sam_Crc32(0, h, 8));
    for (int i = 0; i < 12; ++i) Byte(h[i]);
    OpenChunk();
}

static inline unsigned Hash(const uint8_t *p) { return ((p[0] | p[1] << 8 | p[2] << 16) * 0x9E3779B1u) >> 20; }

void XzWriter::Enter(int at) {
    if (at + 3 > fill) return;
    const unsigned h = Hash(w->window + at);
    w->prev[at & (XzWork::DICT - 1)] = w->head[h];
    w->head[h] = at;
}

// the longest match for this place, which is not entered yet
int XzWriter::Find(int at, int avail, unsigned &dist) {
    if (avail < 3) return 0;
    const uint8_t *const p = w->window + at;
    int best = 0;
    unsigned c = w->head[Hash(p)];
    for (int tries = 48; c != 0xFFFF && (int)c < at && at - (int)c < XzWork::DICT && tries; --tries) {
        const uint8_t *q = w->window + c;
        if (q[best] == p[best]) {
            int n = 0;
            while (n < avail && q[n] == p[n]) ++n;
            // a longer way costs more than a byte more is worth
            if (n > best && (n >= 4 || at - c < 512) && !(n == best + 1 && (at - c) >> 7 > dist)) {
                best = n;  dist = at - c - 1;
                if (n == avail) break;
            }
        }
        const unsigned next = w->prev[c & (XzWork::DICT - 1)];
        if (next == 0xFFFF || next >= c) break;
        c = next;
    }
    return best;
}

void XzWriter::Step(int avail) {
    if (avail > MAXLEN) avail = MAXLEN;
    const uint8_t *const p = w->window + pos;
    uint16_t *const pr = w->probs.p;
    const int ps = coded & 3;
    int repLen = 0, repIndex = 0;
    for (int i = 0; i < 4; ++i) {
        if (rep[i] >= coded || rep[i] >= (unsigned)pos) continue;
        const uint8_t *q = p - rep[i] - 1;
        int n = 0;
        while (n < avail && q[n] == p[n]) ++n;
        if (n > repLen) repLen = n, repIndex = i;
    }
    unsigned dist = 0;
    int len;
    if (haveNext) len = nextLen, dist = nextDist; else len = Find(pos, avail, dist);
    haveNext = false;
    Enter(pos);
    bool useRep = repLen >= 2 && (repLen + 1 >= len || (repLen + 2 >= len && dist >= 512) || (repLen + 3 >= len && dist >= 4096));
    if (!useRep && len >= 3 && len < 64 && avail > len) {
        // is it better one byte later?
        nextDist = 0;
        nextLen = Find(pos + 1, avail - 1, nextDist);
        haveNext = true;
        if (nextLen > len + (nextDist >> 7 > dist ? 1 : 0)) len = 0;
    }
    int done;
    if (useRep) {
        Bit(pr[IS_MATCH + state * 16 + ps], 1);
        Bit(pr[IS_REP + state], 1);
        if (repIndex == 0) { Bit(pr[IS_REP0 + state], 0); Bit(pr[REP0_LONG + state * 16 + ps], 1); }
        else {
            Bit(pr[IS_REP0 + state], 1);
            Bit(pr[IS_REP1 + state], repIndex > 1);
            if (repIndex > 1) Bit(pr[IS_REP2 + state], repIndex > 2);
            const unsigned d = rep[repIndex];
            for (int i = repIndex; i > 0; --i) rep[i] = rep[i - 1];
            rep[0] = d;
        }
        Length(pr + REPLEN, repLen, ps);
        state = state < 7 ? 8 : 11;
        done = repLen;
    } else if (len >= 3) {
        Bit(pr[IS_MATCH + state * 16 + ps], 1);
        Bit(pr[IS_REP + state], 0);
        Length(pr + LEN, len, ps);
        int bits = 0;
        while (dist >> bits > 1) ++bits;                  // the place of the highest bit
        const unsigned slot = dist < 4 ? dist : bits * 2 + (dist >> (bits - 1) & 1);
        Tree(pr + SLOT + (len < 6 ? len - 2 : 3) * 64, 6, slot);
        if (slot >= 4) {
            const int foot = (slot >> 1) - 1;
            const unsigned base = (2 | (slot & 1)) << foot, rest = dist - base;
            if (slot < 14) Reverse(pr + SPECIAL + base - slot, foot, rest);
            else { Direct(rest >> 4, foot - 4); Reverse(pr + ALIGN, 4, rest & 15); }
        }
        rep[3] = rep[2];  rep[2] = rep[1];  rep[1] = rep[0];  rep[0] = dist;
        state = state < 7 ? 7 : 10;
        done = len;
    } else {
        const bool shortRep = repIndex == 0 && repLen == 1;
        Bit(pr[IS_MATCH + state * 16 + ps], shortRep);
        if (shortRep) {
            Bit(pr[IS_REP + state], 1);
            Bit(pr[IS_REP0 + state], 0);
            Bit(pr[REP0_LONG + state * 16 + ps], 0);
            state = state < 7 ? 9 : 11;
        } else {
            uint16_t *l = pr + LITERAL + 0x300 * ps;
            unsigned sym = p[0] | 0x100, m = 1;
            if (state >= 7) {
                unsigned match = p[-(int)rep[0] - 1], offs = 0x100;
                while (m < 0x100) {
                    match <<= 1;
                    const int bit = (p[0] >> (7 - (31 - __builtin_clz(m)))) & 1;
                    const unsigned mb = match & offs;
                    Bit(l[offs + mb + m], bit);
                    m = m << 1 | bit;
                    offs &= bit ? match : ~match;
                }
            } else while (m < 0x100) { const int bit = (sym >> (7 - (31 - __builtin_clz(m)))) & 1; Bit(l[m], bit); m = m << 1 | bit; }
            state = AfterLiteral(state);
        }
        done = 1;
    }
    if (done > 1) { haveNext = false; for (int i = 1; i < done; ++i) Enter(pos + i); }
    pos += done;
    coded += done;
}

void XzWriter::Encode(bool all) {
    while (fill - pos > (all ? 0 : MAXLEN + 1)) {
        Step(fill - pos);
        if (used - chunk + cacheSize > 60000 || coded - chunkStart > 2000000) {
            CloseChunk();
            OpenChunk();
        }
        if (used > room) { pos = fill; return; }          // lost already
    }
}

void XzWriter::Write(const void *data, size_t size) {
    const uint8_t *p = (const uint8_t *)data;
    crc = Sam_Crc32(crc, data, size);
    total += size;
    while (size) {
        if (fill == (int)sizeof(w->window)) {
            // forget the first half
            const int by = XzWork::DICT;
            if (pos < by) Encode(false);
            memmove(w->window, w->window + by, fill - by);
            fill -= by;  pos -= by;
            for (int i = 0; i < XzWork::HASH; ++i) w->head[i] = w->head[i] == 0xFFFF || w->head[i] < by ? 0xFFFF : w->head[i] - by;
            for (int i = 0; i < XzWork::DICT; ++i) w->prev[i] = w->prev[i] == 0xFFFF || w->prev[i] < by ? 0xFFFF : w->prev[i] - by;
        }
        size_t n = sizeof(w->window) - fill;
        if (n > size) n = size;
        memcpy(w->window + fill, p, n);
        fill += n;  p += n;  size -= n;
        Encode(false);
    }
}

size_t XzWriter::Finish() {
    Encode(true);
    if (coded > chunkStart) CloseChunk(); else used = chunk;
    Byte(0);
    const uint32_t unpadded = used - 12 + 4;
    while (used & 3) Byte(0);
    uint8_t b[24];
    Put32(b, crc);
    for (int i = 0; i < 4; ++i) Byte(b[i]);
    memset(b, 0, sizeof(b));
    int n = 1;
    b[n++] = 1;
    n += Vli(b + n, unpadded);
    n += Vli(b + n, total);
    n = (n + 3) & ~3;
    Put32(b + n, Sam_Crc32(0, b, n));
    n += 4;
    for (int i = 0; i < n; ++i) Byte(b[i]);
    Put32(b + 4, n / 4 - 1);
    b[8] = 0;  b[9] = 1;  b[10] = 'Y';  b[11] = 'Z';
    Put32(b, Sam_Crc32(0, b + 4, 6));
    for (int i = 0; i < 12; ++i) Byte(b[i]);
    return used > room ? 0 : used;
}

// ------------------------------------------------------------------ reading

XzReader::~XzReader() { free(w); }

bool XzReader::Begin(const uint8_t *data, size_t size) {
    in = data;  end = data + size;
    made = taken = limit = crc = 0;  range = code = 0;  state = 0;  match = 0;  ready = bad = over = false;
    lc = lp = pb = 0;
    memset(rep, 0, sizeof(rep));
    if (size < 32 || memcmp(in, MAGIC, 12)) return false;
    in += 12;
    const unsigned head = (in[0] + 1) * 4;
    if (in + head > end || in[1] || in[2] != 0x21 || in[3] != 1 || in[4] > 4 || Sam_Crc32(0, in, head - 4) != Get32(in + head - 4)) return false;
    in += head;
    if (!w) w = (Work *)malloc(sizeof(Work));
    return w != NULL;
}

void XzReader::Put(uint8_t b) { w->window[made++ & 32767] = b; crc = Sam_Crc32(crc, &b, 1); }

int XzReader::Bit(uint16_t &p) {
    if (range < 1u << 24) { range <<= 8; code = code << 8 | (in < end ? *in++ : (bad = true, 0)); }
    const uint32_t bound = (range >> 11) * p;
    if (code < bound) { range = bound; p += (2048 - p) >> 5; return 0; }
    range -= bound;  code -= bound;  p -= p >> 5;
    return 1;
}

unsigned XzReader::Tree(uint16_t *p, int bits) {
    unsigned m = 1;
    for (int i = 0; i < bits; ++i) m = m << 1 | Bit(p[m]);
    return m - (1u << bits);
}

unsigned XzReader::Reverse(uint16_t *p, int bits) {
    unsigned m = 1, v = 0;
    for (int i = 0; i < bits; ++i) { const int b = Bit(p[m]); m = m << 1 | b; v |= b << i; }
    return v;
}

int XzReader::Length(uint16_t *p, int ps) {
    if (!Bit(p[0])) return 2 + Tree(p + 2 + ps * 8, 3);
    if (!Bit(p[1])) return 10 + Tree(p + 2 + 128 + ps * 8, 3);
    return 18 + Tree(p + 2 + 256, 8);
}

// Only what XzWriter makes: no chunks without packing.
bool XzReader::Chunk() {
    if (ready) in = next;              // the coder may leave a byte
    if (in >= end) return false;
    const unsigned c = *in++;
    if (c == 0) { over = true; return true; }
    if (c < 0x80 || in + 10 > end || (!ready && c < 0xE0)) return false;
    limit = made + ((c & 31) << 16 | in[0] << 8 | in[1]) + 1;
    const unsigned packed = (in[2] << 8 | in[3]) + 1;
    in += 4;
    if (c >= 0xC0) {
        unsigned d = *in++;
        if (d >= 225) return false;
        lc = d % 9;  d /= 9;  lp = d % 5;  pb = d / 5;
        if (lc + lp > 2 || pb > 2) return false;
    }
    if (c >= 0xA0) { Reset(w->probs); state = 0; memset(rep, 0, sizeof(rep)); }
    if (packed < 5 || packed > (size_t)(end - in)) return false;
    ready = true;
    next = in + packed;
    ++in;
    code = in[0] << 24 | in[1] << 16 | in[2] << 8 | in[3];
    in += 4;
    range = 0xFFFFFFFFu;
    return true;
}

bool XzReader::Decode() {
    if (made == limit) return Chunk();
    uint16_t *const pr = w->probs.p;
    if (!match) {
        const int ps = made & ((1 << pb) - 1);
        if (!Bit(pr[IS_MATCH + state * 16 + ps])) {
            const unsigned before = made ? w->window[(made - 1) & 32767] : 0;
            uint16_t *l = pr + LITERAL + 0x300 * (((made & ((1 << lp) - 1)) << lc) + (before >> (8 - lc)));
            unsigned m = 1;
            if (state >= 7) {
                unsigned mb = w->window[(made - rep[0] - 1) & 32767], offs = 0x100;
                while (m < 0x100) {
                    mb <<= 1;
                    const unsigned bit = mb & offs;
                    const int b = Bit(l[offs + bit + m]);
                    m = m << 1 | b;
                    offs &= b ? mb : ~mb;
                }
            } else while (m < 0x100) m = m << 1 | Bit(l[m]);
            Put(m);
            state = AfterLiteral(state);
            return !bad;
        }
        if (!Bit(pr[IS_REP + state])) {
            rep[3] = rep[2];  rep[2] = rep[1];  rep[1] = rep[0];
            match = Length(pr + LEN, ps);
            state = state < 7 ? 7 : 10;
            const unsigned slot = Tree(pr + SLOT + (match < 6 ? match - 2 : 3) * 64, 6);
            unsigned d = slot;
            if (slot >= 4) {
                int foot = (slot >> 1) - 1;
                d = (2 | (slot & 1)) << foot;
                if (slot < 14) d += Reverse(pr + SPECIAL + d - slot, foot);
                else {
                    unsigned v = 0;
                    for (foot -= 4; foot; --foot) {
                        if (range < 1u << 24) { range <<= 8; code = code << 8 | (in < end ? *in++ : (bad = true, 0)); }
                        range >>= 1;
                        const int b = code >= range;
                        if (b) code -= range;
                        v = v << 1 | b;
                    }
                    d += v << 4;
                    d += Reverse(pr + ALIGN, 4);
                }
            }
            rep[0] = d;
        } else {
            if (!Bit(pr[IS_REP0 + state])) {
                if (!Bit(pr[REP0_LONG + state * 16 + ps])) match = 1, state = state < 7 ? 9 : 11;
            } else {
                unsigned d;
                if (!Bit(pr[IS_REP1 + state])) d = rep[1];
                else {
                    if (!Bit(pr[IS_REP2 + state])) d = rep[2];
                    else d = rep[3], rep[3] = rep[2];
                    rep[2] = rep[1];
                }
                rep[1] = rep[0];
                rep[0] = d;
            }
            if (!match) match = Length(pr + REPLEN, ps), state = state < 7 ? 8 : 11;
        }
        if (bad || rep[0] >= made || rep[0] >= 16384 || match > limit - made) return false;
    }
    for (; match; --match) Put(w->window[(made - rep[0] - 1) & 32767]);
    return true;
}

bool XzReader::Read(void *to, size_t size) {
    uint8_t *p = (uint8_t *)to;
    while (size) {
        while (made - taken < 1) if (bad || over || !Decode()) { bad = true; memset(p, 0, size); return false; }
        size_t n = made - taken;
        if (n > size) n = size;
        size -= n;
        for (; n; --n) *p++ = w->window[taken++ & 32767];
    }
    return true;
}

bool XzReader::Back(size_t size) {
    if (size > taken || size > 8192 || bad) return false;
    taken -= size;
    return true;
}

bool XzReader::Whole() {
    while (!over) { if (bad || !Decode()) return false; taken = made; }
    return End();
}

bool XzReader::End() {
    while (!bad && !over && made == limit) if (!Chunk()) bad = true;
    if (bad || !over || taken != made) return false;
    // zeros up to a word of the file, then the sum
    const uint8_t *p = in;
    for (int i = 0; i < 4 && p + 4 <= end; ++i, ++p) if (Get32(p) == crc) return true;
    return false;
}
