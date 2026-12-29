#include "pack.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include <fcntl.h>
#include <unistd.h>

#include "log.h"

unsigned pack_BytesRead;
void (*pack_Meanwhile)(); // keeps the music going while a level is loaded

namespace {
constexpr uint32_t kSector = 2048, kBlock = 8 * kSector, kBlocks = 4;
int File = -1;
PackEntry *Dir;
int Count;
struct Block {
  uint32_t offset, used;
};
Block Cache[kBlocks];
uint8_t *Buffer; // kBlocks * kBlock
uint32_t Clock, FileSize;

bool Direct(uint32_t offset, void *to, uint32_t bytes) {
  pack_BytesRead += bytes;
  if (lseek(File, offset, SEEK_SET) < 0)
    return false;
  uint8_t *p = (uint8_t *)to;
  while (bytes) {
    const ssize_t n = read(File, p, bytes);
    if (n <= 0)
      return false;
    p += n;
    bytes -= n;
  }
  return true;
}

const uint8_t *Cached(uint32_t block) {
  int oldest = 0;
  for (uint32_t i = 0; i < kBlocks; i++) {
    if (Cache[i].used && Cache[i].offset == block) {
      Cache[i].used = ++Clock;
      return Buffer + i * kBlock;
    }
    if (Cache[i].used < Cache[oldest].used)
      oldest = i;
  }
  Cache[oldest].used = 0;
  if (!Direct(block, Buffer + oldest * kBlock, std::min(kBlock, FileSize - block)))
    return nullptr;
  Cache[oldest] = {block, ++Clock};
  return Buffer + oldest * kBlock;
}
} // namespace

bool pack_Open(const char *path) {
  File = open(path, O_RDONLY);
  if (File < 0)
    return false;
  FileSize = lseek(File, 0, SEEK_END);
  Buffer = (uint8_t *)memalign(32, kBlocks * kBlock);
  uint32_t head[4];
  if (!pack_Read(0, head, sizeof(head)) || memcmp(head, "D3P1", 4))
    return false;
  Count = head[1];
  Dir = (PackEntry *)malloc(Count * sizeof(PackEntry));
  if (!pack_Read(head[2], Dir, Count * sizeof(PackEntry)))
    return false;
  LOG_INFO.printf("%s: %d files", path, Count);
  return true;
}

bool pack_Active() { return Dir != nullptr; }
const PackEntry *pack_Entry(int index) { return Dir + index; }
int pack_Index(const PackEntry *e) { return e - Dir; }

const PackEntry *pack_Find(const char *name) {
  if (!Dir)
    return nullptr;
  uint32_t h = 0x811c9dc5;
  for (; *name; name++)
    h = (h ^ (uint8_t)(*name >= 'A' && *name <= 'Z' ? *name + 32 : *name)) * 0x01000193;
  const PackEntry *e = std::lower_bound(Dir, Dir + Count, h, [](const PackEntry &e, uint32_t h) { return e.hash < h; });
  return e != Dir + Count && e->hash == h ? e : nullptr;
}

bool pack_Read(uint32_t offset, void *to, uint32_t bytes) {
  uint8_t *p = (uint8_t *)to;
  if (offset > FileSize || bytes > FileSize - offset)
    return false;
  while (bytes) {
    if (pack_Meanwhile)
      pack_Meanwhile();
    const uint32_t in = offset % kBlock;
    if (offset % kSector == 0 && bytes >= kBlock && ((uintptr_t)p & 31) == 0) {
      const uint32_t n = std::min<uint32_t>(bytes & ~(kSector - 1), 65536);
      if (!Direct(offset, p, n))
        return false;
      p += n, offset += n, bytes -= n;
      continue;
    }
    const uint8_t *b = Cached(offset - in);
    if (!b)
      return false;
    const uint32_t n = std::min(kBlock - in, bytes);
    memcpy(p, b + in, n);
    p += n, offset += n, bytes -= n;
  }
  return true;
}

static uint32_t Spread(uint32_t v) {
  v = (v | v << 8) & 0x00ff00ff;
  v = (v | v << 4) & 0x0f0f0f0f;
  v = (v | v << 2) & 0x33333333;
  return (v | v << 1) & 0x55555555;
}

bool pack_DecodeTexture(const PackEntry *e, uint16_t *to) {
  uint8_t *data = (uint8_t *)malloc(e->size);
  if (!data || !pack_Read(e->offset, data, e->size)) {
    free(data);
    return false;
  }
  const uint32_t n = e->width();
  auto pixel = [&](uint32_t v) -> uint16_t {
    if (e->format() == PACK_565)
      return 0x8000 | (v >> 1 & 0x7fe0) | (v & 31);
    return e->format() == PACK_1555 && !(v & 0x8000) ? 0 : v;
  };
  if (e->b & PACK_VQ) {
    const int missing = e->missingCodes();
    const uint16_t *book = (const uint16_t *)data;
    const uint8_t *codes = data + (256 - missing) * 8 + (e->b & PACK_MIPMAPS ? (n / 2) * (n / 2) / 3 + 1 : 0);
    for (uint32_t y = 0; y < n; y += 2)
      for (uint32_t x = 0; x < n; x += 2) {
        const uint16_t *c = book + (codes[Spread(y / 2) | Spread(x / 2) << 1] - missing) * 4;
        to[y * n + x] = pixel(c[0]);
        to[(y + 1) * n + x] = pixel(c[1]);
        to[y * n + x + 1] = pixel(c[2]);
        to[(y + 1) * n + x + 1] = pixel(c[3]);
      }
  } else {
    const uint16_t *p = (const uint16_t *)(data + e->size - n * n * 2);
    for (uint32_t y = 0; y < n; y++)
      for (uint32_t x = 0; x < n; x++)
        to[y * n + x] = pixel(p[Spread(y) | Spread(x) << 1]);
  }
  free(data);
  return true;
}
