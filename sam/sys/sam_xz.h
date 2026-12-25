// .xz files with a window of 16 KB: what xz -d reads, made and read with little memory.
#ifndef SAM_XZ_H
#define SAM_XZ_H
#include <stddef.h>
#include <stdint.h>

struct XzProbs { uint16_t p[192 + 12 * 4 + 192 + 4 * 64 + 128 + 16 + 2 * (2 + 16 * 8 * 2 + 256) + (0x300 << 2)]; };

struct XzWork {                      // 82 KB while something is packed
    enum { DICT = 16384, HASH = 4096 };
    uint8_t window[2 * DICT + 1024];
    uint16_t head[HASH], prev[DICT];
    XzProbs probs;
};

class XzWriter {
public:
    // The result goes to out; work is only used until Finish.
    void Begin(XzWork *work, uint8_t *out, size_t room);
    void Write(const void *data, size_t size);
    size_t Finish();                 // the size, 0: no room
private:
    void Encode(bool all);
    void Step(int avail);
    void Bit(uint16_t &p, int bit);
    void Direct(uint32_t value, int bits);
    void Tree(uint16_t *p, int bits, unsigned v);
    void Reverse(uint16_t *p, int bits, unsigned v);
    void Length(uint16_t *p, int len, int posState);
    void ShiftLow();
    void Byte(uint8_t b);
    void OpenChunk();
    void CloseChunk();
    int Find(int pos, int avail, unsigned &dist);
    void Enter(int pos);
    XzWork *w;
    uint8_t *out;  size_t room, used;
    int fill, pos;                   // of the window
    uint32_t total, coded, crc;      // bytes
    uint64_t low;  uint32_t range, cacheSize;  uint8_t cache;
    size_t chunk;  uint32_t chunkStart;
    unsigned rep[4];  int state;
    int nextLen;  unsigned nextDist; bool haveNext;
};

class XzReader {
public:
    bool Begin(const uint8_t *data, size_t size);
    bool Read(void *to, size_t size);
    bool Back(size_t size);          // up to 8 KB
    bool End();                      // all read, and the sum is right
    bool Whole();                    // reads all of it for that
    XzReader() : w(0) {}
    ~XzReader();
private:
    struct Work { uint8_t window[32768]; XzProbs probs; } *w;
    bool Decode();
    int Bit(uint16_t &p);
    unsigned Tree(uint16_t *p, int bits);
    unsigned Reverse(uint16_t *p, int bits);
    int Length(uint16_t *p, int posState);
    bool Chunk();
    void Put(uint8_t b);
    const uint8_t *in, *end, *next;    // of the chunk
    uint32_t made, taken, limit, crc;  // positions in the unpacked data
    uint32_t range, code;
    unsigned rep[4];  int state;  unsigned match;
    int lc, lp, pb;  bool ready, bad, over;
};

uint32_t Sam_Crc32(uint32_t crc, const void *data, size_t size);
#endif
