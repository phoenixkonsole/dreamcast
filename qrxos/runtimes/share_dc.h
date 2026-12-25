/* Linux processes share the read-only pages of a program with the file in memory: BusyBox's 2 MB
 * would otherwise be there once more for every process of a pipe. Included by qrx86linux.c. */
static struct { char path[256]; uint8_t *b; size_t n; int use; } dc_prog[3];
static uint8_t *prog_get(const char *path, size_t *n)
{
    int i, k = -1;
    uint8_t *b;
    for (i = 0; i < 3; i++) if (dc_prog[i].b && !strcmp(dc_prog[i].path, path)) { dc_prog[i].use++; *n = dc_prog[i].n; return dc_prog[i].b; }
    b = slurp(path, n);
    if (!b || strlen(path) > 255 || *n < 65536 || strncmp(path, "/cd/", 4)) return b;      /* files on the disc do not change */
    for (i = 0; i < 3; i++) if (!dc_prog[i].b) k = i;
    if (k < 0) return b;
    strcpy(dc_prog[k].path, path); dc_prog[k].b = b; dc_prog[k].n = *n; dc_prog[k].use = 1;
    return b;
}
static int prog_cached(const uint8_t *b) { int i; for (i = 0; i < 3; i++) if (b && dc_prog[i].b == b) return 1; return 0; }
static void prog_put(uint8_t *b) { if (!prog_cached(b)) free(b); }
/* the pages [a, e) that only this read-only segment uses */
static int seg_pages(const uint8_t *b, uint32_t phoff, int phnum, int i, uint32_t *a, uint32_t *e)
{
    const uint8_t *ph = b + phoff + i * 32;
    uint32_t off = le32(ph + 4), va = le32(ph + 8), fsz = le32(ph + 16);
    int k;
    if (le32(ph) != 1 || (le32(ph + 24) & 2) || ((off ^ va) & X86_PAGE_MASK) || !prog_cached(b)) return 0;
    *a = (va + X86_PAGE_MASK) & ~X86_PAGE_MASK; *e = (va + fsz) & ~X86_PAGE_MASK;
    for (k = 0; k < phnum; k++) {
        const uint8_t *q = b + phoff + k * 32;
        uint32_t qa = le32(q + 8) & ~X86_PAGE_MASK, qe = (le32(q + 8) + le32(q + 20) + X86_PAGE_MASK) & ~X86_PAGE_MASK;
        if (k == i || le32(q) != 1) continue;
        if (qa <= *a && qe > *a) *a = qe; else if (qa < *e && qa > *a) *e = qa;
    }
    return *a < *e;
}
/* before pages become writable: a copy of the process's own */
static void own_pages(x86cpu *c, uint32_t addr, uint32_t size)
{
    uint32_t a;
    for (a = addr & ~X86_PAGE_MASK; a - addr < size || a < addr; a += X86_PAGE_SIZE) {
        x86page *t = c->dir[a >> 22];
        uint8_t *m;
        if (!t || !t[(a >> 12) & 1023].mem || !(t[(a >> 12) & 1023].flags & X86_PG_EXT)) continue;
        m = malloc(X86_PAGE_SIZE);
        if (!m) return;
        memcpy(m, t[(a >> 12) & 1023].mem, X86_PAGE_SIZE);
        x86_page_moves(c, a);
        t[(a >> 12) & 1023].mem = m; t[(a >> 12) & 1023].flags = 0;
    }
}
