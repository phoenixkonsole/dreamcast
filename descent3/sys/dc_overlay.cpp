// Code that is loaded when it is needed. descent3/tools/overlay.py makes the
// files: a module linked against the finished program, with a list of the words
// to which the address it is loaded at has to be added.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include <arch/cache.h>

#include "port.h"

struct Header {
  char magic[4]; // "D3OV"
  uint32_t program, image, bss, relocs, ctors, ctorCount, functions;
};
extern "C" char _etext, end;

// The functions come first in the image; what is returned is also the block.
void (**overlay_Load(const char *name, int functions))() {
  char path[64];
  snprintf(path, sizeof(path), "%s/%s", port_GameDir(), name);
  FILE *f = fopen(path, "rb");
  if (!f)
    return nullptr;
  Header h;
  char *at = nullptr;
  uint32_t *relocs = nullptr;
  bool ok = fread(&h, sizeof(h), 1, f) == 1 && !memcmp(h.magic, "D3OV", 4) && h.functions == (uint32_t)functions &&
            h.program == (uint32_t)&_etext + (uint32_t)&end; // made with this program?
  if (ok) {
    at = (char *)memalign(32, h.image + h.bss + 32);
    relocs = (uint32_t *)malloc(h.relocs * 4);
    ok = at && relocs && fread(relocs, 4, h.relocs, f) == h.relocs && fread(at, 1, h.image, f) == h.image;
  }
  fclose(f);
  if (ok) {
    for (uint32_t i = 0; i < h.relocs; i++)
      *(uint32_t *)(at + relocs[i]) += (uint32_t)at;
    memset(at + h.image, 0, h.bss);
    dcache_flush_range((uintptr_t)at, h.image + h.bss);
    icache_flush_range((uintptr_t)at, h.image);
    void (**ctor)() = (void (**)())(at + h.ctors);
    for (uint32_t i = h.ctorCount; i-- > 0;)
      ctor[i]();
  } else {
    free(at);
    at = nullptr;
  }
  free(relocs);
  printf("[D3] %s: %s, %u KB\n", name, ok ? "loaded" : "not usable", (unsigned)((h.image + h.bss) >> 10));
  return (void (**)())at;
}

void overlay_Free(void (**fn)()) { free(fn); }
