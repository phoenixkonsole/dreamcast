// d3.pak: all files of the game, converted for the console by
// tools/gdicreator/creator/descent3.py (the format is described there).
#pragma once
#include <cstddef>
#include <cstdint>

struct PackEntry {
  uint32_t hash, offset, size, a, b;
  int kind() const { return b & 15; }
  int width() const { return a & 0xffff; }
  int height() const { return a >> 16; }
  int format() const { return b >> 8 & 15; }
  int missingCodes() const { return (b >> 16) * 4; } // short VQ code books
};
enum { PACK_FILE, PACK_TEXTURE, PACK_SOUND, PACK_PICTURE };
enum { PACK_VQ = 0x10, PACK_MIPMAPS = 0x20, PACK_HOLES = 0x40 };
enum { PACK_1555, PACK_565, PACK_4444 };

bool pack_Open(const char *path);
bool pack_Active();
const PackEntry *pack_Find(const char *name);
const PackEntry *pack_Entry(int index);
int pack_Index(const PackEntry *e);
// Reads anywhere in the file. Aligned big reads go straight to the target.
bool pack_Read(uint32_t offset, void *to, uint32_t bytes);
// The biggest level as the engine's 1555 or 4444 pixels.
bool pack_DecodeTexture(const PackEntry *e, uint16_t *to);
extern unsigned pack_BytesRead;
extern void (*pack_Meanwhile)();
