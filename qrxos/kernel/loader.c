/* Loads a program: a relocatable SH-4 ELF file (sh-elf-ld -r). Its undefined symbols are bound by
 * name to the kernel's exports, so that a program built against the SDK runs on later kernels. */
#include "kernel.h"
#include <arch/cache.h>
#include <malloc.h>
#include <string.h>

typedef struct { uint8_t id[16]; uint16_t type, machine; uint32_t version, entry, phoff, shoff, flags; uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } Ehdr;
typedef struct { uint32_t name, type, flags, addr, offset, size, link, info, align, entsize; } Shdr;
typedef struct { uint32_t name, value, size; uint8_t info, other; uint16_t shndx; } Sym;
typedef struct { uint32_t offset, info; int32_t addend; } Rela;

static uint32_t find_export(const char *n)
{
    int lo = 0, hi = qrx_nexports - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2, c = strcmp(n, qrx_exports[m].name);
        if (!c) return (uint32_t)qrx_exports[m].addr;
        if (c < 0) hi = m - 1; else lo = m + 1;
    }
    return 0;
}
typedef struct { uint8_t *p; uint32_t n; } Mem;
static int rd(const Mem *f, uint32_t off, void *p, uint32_t n) { if (off > f->n || n > f->n - off) return 0; memcpy(p, f->p + off, n); return 1; }
static inline uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static inline void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

int loader_load(QProc *p, const char *path, char *err, int errn)
{
    FILE *fp = fopen(path, "rb");
    Mem mem = { 0 }, *f = &mem;
    long size;
    Ehdr h;
    Shdr *s = NULL, *symsec = NULL;
    Sym *sym = NULL;
    char *str = NULL, *shstr = NULL;
    uint32_t total = 0, i, nsym = 0;
    uint8_t *img = NULL;
    int missing = 0, ok = 0;
    Rela *r = NULL;
    void (**ctors)(void) = NULL, (**inits)(void) = NULL;
    int nctors = 0, ninits = 0;
    if (!fp) { snprintf(err, errn, "%s: file not found", path); return 0; }
    fseek(fp, 0, SEEK_END); size = ftell(fp); fseek(fp, 0, SEEK_SET);
    mem.p = memalign(32, (size + 31) & ~31);
    mem.n = mem.p ? qrx_fread(mem.p, 1, size, fp) : 0;
    fclose(fp);
    if (mem.n != (uint32_t)size) { snprintf(err, errn, mem.p ? "%s: read error" : "not enough memory", path); free(mem.p); return 0; }
    if (!rd(f, 0, &h, sizeof h) || memcmp(h.id, "\177ELF\1\1", 6) || h.machine != 42) { snprintf(err, errn, "not an SH-4 program"); goto out; }
    if (h.type != 1) { snprintf(err, errn, "not relocatable: link the program with the SDK (sh-elf-ld -r)"); goto out; }
    s = malloc(h.shnum * sizeof *s);
    if (!s || !rd(f, h.shoff, s, h.shnum * sizeof *s)) { snprintf(err, errn, "cannot read the program"); goto out; }
    for (i = 0; i < h.shnum; i++) {
        if (s[i].type == 2) symsec = &s[i];
        if (!(s[i].flags & 2)) continue;                /* SHF_ALLOC */
        if (s[i].flags & 0x400) { snprintf(err, errn, "thread-local variables are not supported"); goto out; }
        if (s[i].align < 1) s[i].align = 1;
        total = (total + s[i].align - 1) & -s[i].align;
        s[i].addr = total;
        total += s[i].size;
    }
    if (!symsec) { snprintf(err, errn, "the program has no symbols"); goto out; }
    img = memalign(32, (total + 63) & ~31);
    if (!img) { snprintf(err, errn, "not enough memory: the program needs %lu KB", (unsigned long)total / 1024); goto out; }
    shstr = malloc(s[h.shstrndx].size);
    if (!shstr || !rd(f, s[h.shstrndx].offset, shstr, s[h.shstrndx].size)) goto broken;
    for (i = 0; i < h.shnum; i++) {
        if (!(s[i].flags & 2)) continue;
        s[i].addr += (uint32_t)img;
        if (s[i].type == 8) memset((void *)s[i].addr, 0, s[i].size);
        else if (!rd(f, s[i].offset, (void *)s[i].addr, s[i].size)) goto broken;
        if (!strncmp(shstr + s[i].name, ".ctors", 6)) { ctors = (void *)s[i].addr; nctors = s[i].size / 4; }
        if (!strncmp(shstr + s[i].name, ".init_array", 11)) { inits = (void *)s[i].addr; ninits = s[i].size / 4; }
    }
    nsym = symsec->size / sizeof(Sym);
    sym = malloc(symsec->size);
    str = malloc(s[symsec->link].size);
    if (!sym || !str || !rd(f, symsec->offset, sym, symsec->size) || !rd(f, s[symsec->link].offset, str, s[symsec->link].size)) goto broken;
    p->entry = NULL;
    for (i = 1; i < nsym; i++) {
        const char *n = str + sym[i].name;
        if (sym[i].shndx == 0) {
            sym[i].value = find_export(n);
            if (!sym[i].value && (sym[i].info >> 4) != 2) {
                if (missing++ < 12) qrx_log("%s: missing symbol %s", p->name, n);
                if (missing == 1) snprintf(err, errn, "the system has no \"%s\"", n);
            }
        } else if (sym[i].shndx < h.shnum) sym[i].value += s[sym[i].shndx].addr;
        if ((sym[i].info >> 4) == 1 && sym[i].shndx && !strcmp(n, "_main")) p->entry = (int (*)(int, char **))sym[i].value;
    }
    if (missing) goto out;
    if (!p->entry) { snprintf(err, errn, "the program has no main()"); goto out; }
    r = malloc(256 * sizeof *r);
    if (!r) goto broken;
    for (i = 0; i < h.shnum; i++) {
        uint32_t left = s[i].size / sizeof(Rela), off = s[i].offset;
        uint8_t *base;
        if (s[i].type != 4 || !(s[s[i].info].flags & 2)) continue;
        base = (uint8_t *)s[s[i].info].addr;
        while (left) {
            uint32_t n = left > 256 ? 256 : left, j;
            if (!rd(f, off, r, n * sizeof *r)) goto broken;
            for (j = 0; j < n; j++) {
                uint8_t *at = base + r[j].offset;
                uint32_t v = sym[r[j].info >> 8].value + r[j].addend;
                switch (r[j].info & 255) {
                case 0: break;
                case 1: put32(at, get32(at) + v); break;                               /* R_SH_DIR32 */
                case 2: put32(at, get32(at) + v - (uint32_t)at); break;                /* R_SH_REL32 */
                default:
                    snprintf(err, errn, "unknown relocation %lu", (unsigned long)(r[j].info & 255));
                    goto out;
                }
            }
            left -= n; off += n * sizeof *r;
        }
    }
    dcache_wback_range((uintptr_t)img, (total + 63) & ~31);
    icache_sync_range((uintptr_t)img, (total + 63) & ~31);
    p->image = img; p->image_size = total;
    p->ctors = ctors; p->nctors = nctors; p->inits = inits; p->ninits = ninits;
    img = NULL;
    ok = 1;
    goto out;
broken:
    snprintf(err, errn, "the program file is damaged or memory is short");
out:
    free(mem.p);
    free(r); free(s); free(sym); free(str); free(shstr); free(img);
    return ok;
}
