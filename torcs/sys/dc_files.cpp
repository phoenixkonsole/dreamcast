/* Files from the disc; the texts of TORCS all lie packed in TEXTS.BIN. (c) 2026 Pascal Papara, GPL v2 or later */
#include "dc_kos.h"
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data.h"
#include "dc_files.h"
#include "tc_race.h"

void (*files_idle)(void);
static uint8_t *texts;
static const TextRec *recs;
static uint32_t ntext;

void *file_load(const char *name, size_t *size) {
    char path[48];
    snprintf(path, sizeof path, "/cd/%s", name);
    file_t f = fs_open(path, O_RDONLY);
    if (f < 0) { printf("TC missing %s\n", path); return NULL; }
    size_t n = fs_total(f), got = 0;
    uint8_t *b = (uint8_t *)memalign(32, (n + 63) & ~31);
    if (!b) printf("TC no memory for %s, %u bytes\n", path, (unsigned)n);
    while (b && got < n) {
        size_t k = n - got < 65536 ? n - got : 65536;
        ssize_t r = fs_read(f, b + got, k);
        if (r <= 0) break;
        got += r;
        if (files_idle) files_idle();
    }
    fs_close(f);
    if (!b || got != n) { free(b); return NULL; }
    if (size) *size = n;
    return b;
}

/* ------------------------------------------------------------ inflate */
struct Bits { const uint8_t *in, *end; uint32_t bits; int n, bad; };
struct Codes { uint16_t count[16], sym[288]; };
static unsigned take(Bits *z, int n) {
    while (z->n < n) {
        if (z->in >= z->end) { z->bad = 1; return 0; }
        z->bits |= (uint32_t)*z->in++ << z->n;
        z->n += 8;
    }
    unsigned v = z->bits & ((1u << n) - 1);
    z->bits >>= n;
    z->n -= n;
    return v;
}
static void make(Codes *h, const uint8_t *len, int n) {
    uint16_t at[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    at[1] = 0;
    for (int i = 1; i < 15; i++) at[i + 1] = at[i] + h->count[i];
    for (int i = 0; i < n; i++) if (len[i]) h->sym[at[len[i]]++] = i;
}
static int symbol(Bits *z, const Codes *h) {
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)take(z, 1);
        if (z->bad) return -1;
        if (code - h->count[l] < first) return h->sym[index + code - first];
        index += h->count[l];
        first = (first + h->count[l]) << 1;
        code <<= 1;
    }
    z->bad = 1;
    return -1;
}
static int inflate(uint8_t *out, uint32_t cap, const uint8_t *in, uint32_t n) {
    static const uint16_t lb[] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t le[] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t db[] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t ord[] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    static Codes hl, hd;
    Bits z = { in, in + n, 0, 0, 0 };
    uint32_t at = 0;
    int last;
    do {
        uint8_t len[320];
        last = take(&z, 1);
        unsigned type = take(&z, 2);
        if (z.bad || type == 3) return -1;
        if (type == 0) {
            z.bits = 0; z.n = 0;
            if (z.end - z.in < 4) return -1;
            uint32_t k = z.in[0] | z.in[1] << 8;
            z.in += 4;
            if (k > (uint32_t)(z.end - z.in) || k > cap - at) return -1;
            memcpy(out + at, z.in, k);
            z.in += k; at += k;
            continue;
        }
        if (type == 1) {
            int i = 0;
            while (i < 144) len[i++] = 8;
            while (i < 256) len[i++] = 9;
            while (i < 280) len[i++] = 7;
            while (i < 288) len[i++] = 8;
            make(&hl, len, 288);
            memset(len, 5, 30);
            make(&hd, len, 30);
        } else {
            int nl = take(&z, 5) + 257, nd = take(&z, 5) + 1, nc = take(&z, 4) + 4, i;
            memset(len, 0, 19);
            for (i = 0; i < nc; i++) len[ord[i]] = take(&z, 3);
            make(&hl, len, 19);
            for (i = 0; i < nl + nd; ) {
                int s = symbol(&z, &hl), k, v = 0;
                if (s < 0) return -1;
                if (s < 16) { len[i++] = s; continue; }
                if (s == 16) { if (!i) return -1; v = len[i - 1]; k = 3 + take(&z, 2); }
                else k = s == 17 ? 3 + take(&z, 3) : 11 + take(&z, 7);
                if (i + k > nl + nd) return -1;
                while (k--) len[i++] = v;
            }
            make(&hl, len, nl);
            make(&hd, len + nl, nd);
        }
        for (;;) {
            int s = symbol(&z, &hl);
            if (s < 0) return -1;
            if (s < 256) { if (at >= cap) return -1; out[at++] = s; continue; }
            if (s == 256) break;
            s -= 257;
            if (s > 28) return -1;
            uint32_t k = lb[s] + take(&z, le[s]);
            int d = symbol(&z, &hd);
            if (d < 0 || d > 29) return -1;
            uint32_t back = db[d] + take(&z, d < 4 ? 0 : (d >> 1) - 1);
            if (z.bad || back > at || k > cap - at) return -1;
            while (k--) { out[at] = out[at - back]; at++; }
        }
    } while (!last);
    return at == cap ? 0 : -1;
}

/* -------------------------------------------------------------- texts */
int files_init(void) {
    size_t n;
    texts = (uint8_t *)file_load("TEXTS.BIN", &n);
    if (!texts || n < 12 || memcmp(texts, "DCX1", 4)) return -1;
    memcpy(&ntext, texts + 4, 4);
    recs = (const TextRec *)(texts + 12);
    return 0;
}
FILE *tc_open_file(const char *path) {
    int lo = 0, hi = (int)ntext - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2, c = strcmp(path, (const char *)texts + recs[m].name);
        if (c < 0) hi = m - 1;
        else if (c > 0) lo = m + 1;
        else {
            const TextRec *r = &recs[m];
            uint8_t *b = (uint8_t *)malloc(r->bytes + 1);
            if (!b || inflate(b, r->bytes, texts + r->at, r->packed)) { printf("TC text %s is damaged\n", path); free(b); return NULL; }
            FILE *f = fmemopen(NULL, r->bytes + 1, "w+");      /* its own memory goes with fclose */
            if (f) { fwrite(b, 1, r->bytes, f); rewind(f); }
            free(b);
            return f;
        }
    }
    return NULL;
}
