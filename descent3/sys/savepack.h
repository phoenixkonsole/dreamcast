// Compression for saved games: LZ77 with a 16 KB window and an adaptive range
// coder. Both directions work on a stream, so a game of half a megabyte never
// has to be in memory: the writer needs 90 KB and the reader 36 KB.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace savepack {

constexpr int kWindow = 16384, kMinMatch = 3, kMaxMatch = 273;

struct Models {
  uint16_t match[4][2], rep[2];
  uint16_t literal[4][8][256];
  uint16_t choice[2][2], low[2][4][8], mid[2][8], high[2][256];
  uint16_t slot[4][64], align[16];
  void Reset();
};

class Writer {
public:
  // The first head bytes of the result are left to the caller.
  explicit Writer(size_t head);
  bool Write(const void *data, size_t n); // false: no memory
  // Ends the stream. The buffer is allocated with malloc and belongs to the caller.
  uint8_t *Finish(size_t *size, size_t extra);
  size_t Packed() const { return Used; }
  ~Writer();

private:
  void Encode(bool all);
  void Put(uint8_t b);
  void Bit(uint16_t &p, int bit);
  void Direct(uint32_t v, int bits);
  void Tree(uint16_t *p, int bits, uint32_t v);
  void ShiftLow();
  void Length(int kind, int n, int pos);
  int Find(int at, int end, int *dist);
  void Insert(int at);

  Models M;
  uint8_t Buf[2 * kWindow + kMaxMatch];
  uint16_t Head[4096], Prev[kWindow];
  int Fill = 0, At = 0; // in Buf
  uint32_t Pos = 0;     // of At in the data
  int Rep = 1, State = 0;
  uint8_t *Out;
  size_t Used, Room;
  uint64_t Low = 0;
  uint32_t Range = 0xffffffffu, CacheSize = 1;
  uint8_t Cache = 0;
  bool Ok = true;
};

class Reader {
public:
  using Source = int (*)(void *arg); // the next byte of the stream, -1 at the end
  void Start(Source s, void *arg);
  bool Seek(uint32_t to, uint32_t size); // false: it has to be started again
  size_t Read(void *to, size_t n, uint32_t size);
  uint32_t Tell() const { return Pos; }

private:
  bool Step();
  int Bit(uint16_t &p);
  uint32_t Direct(int bits);
  uint32_t Tree(uint16_t *p, int bits);
  int Next();

  Models M;
  uint8_t Win[kWindow];
  Source Src;
  void *Arg;
  uint32_t Range, Code;
  uint32_t Pos, Done; // read, unpacked
  int Rep, State, Left;
  bool Bad;
};

} // namespace savepack
