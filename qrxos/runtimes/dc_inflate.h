/* zlib's uncompress() for PNG pictures: a plain inflate, input and output whole in memory */
#ifndef ZLIB_H
#define ZLIB_H
#include <stdint.h>
#include <string.h>
#define Z_OK 0
#define Z_DATA_ERROR (-3)
typedef unsigned long uLong, uLongf;
struct inf { const uint8_t *in, *end; uint8_t *out; unsigned long pos, cap; uint32_t bits; int n, bad; };
struct huff { uint16_t count[16], sym[288]; };
static unsigned inf_get(struct inf *z, int n)
{
    unsigned v;
    while (z->n < n) { if (z->in >= z->end) { z->bad = 1; return 0; } z->bits |= (uint32_t)*z->in++ << z->n; z->n += 8; }
    v = z->bits & ((1u << n) - 1u); z->bits >>= n; z->n -= n;
    return v;
}
static void inf_make(struct huff *h, const uint8_t *len, int n)
{
    uint16_t at[16]; int i;
    memset(h->count, 0, sizeof h->count);
    for (i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0; at[1] = 0;
    for (i = 1; i < 15; i++) at[i + 1] = at[i] + h->count[i];
    for (i = 0; i < n; i++) if (len[i]) h->sym[at[len[i]]++] = (uint16_t)i;
}
static int inf_sym(struct inf *z, const struct huff *h)
{
    int code = 0, first = 0, index = 0, l;
    for (l = 1; l < 16; l++) {
        code |= (int)inf_get(z, 1);
        if (z->bad) return -1;
        if (code - h->count[l] < first) return h->sym[index + code - first];
        index += h->count[l]; first = (first + h->count[l]) << 1; code <<= 1;
    }
    z->bad = 1; return -1;
}
static int uncompress(uint8_t *out, uLongf *outlen, const uint8_t *in, uLong n)
{
    static const uint16_t lb[] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t le[] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t db[] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t ord[] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    struct inf z = { in + 2, in + n, out, 0, *outlen, 0, 0, 0 };
    static struct huff hl, hd;
    int last;
    if (n < 6) return Z_DATA_ERROR;
    do {
        unsigned type;
        uint8_t len[320];
        last = (int)inf_get(&z, 1); type = inf_get(&z, 2);
        if (type == 0) {
            unsigned k;
            z.bits = 0; z.n = 0;
            if (z.end - z.in < 4) return Z_DATA_ERROR;
            k = z.in[0] | (unsigned)z.in[1] << 8; z.in += 4;
            if ((unsigned long)(z.end - z.in) < k || z.cap - z.pos < k) return Z_DATA_ERROR;
            memcpy(out + z.pos, z.in, k); z.in += k; z.pos += k;
            continue;
        }
        if (type == 3) return Z_DATA_ERROR;
        if (type == 1) {
            memset(len, 8, 144); memset(len + 144, 9, 112); memset(len + 256, 7, 24); memset(len + 280, 8, 8);
            inf_make(&hl, len, 288); memset(len, 5, 30); inf_make(&hd, len, 30);
        } else {
            int nl = (int)inf_get(&z, 5) + 257, nd = (int)inf_get(&z, 5) + 1, nc = (int)inf_get(&z, 4) + 4, i;
            if (nl > 286 || nd > 30) return Z_DATA_ERROR;
            memset(len, 0, 19);
            for (i = 0; i < nc; i++) len[ord[i]] = (uint8_t)inf_get(&z, 3);
            inf_make(&hl, len, 19);
            for (i = 0; i < nl + nd && !z.bad;) {
                int s = inf_sym(&z, &hl), r, v = 0;
                if (s < 0) return Z_DATA_ERROR;
                if (s < 16) { len[i++] = (uint8_t)s; continue; }
                if (s == 16) { if (!i) return Z_DATA_ERROR; v = len[i - 1]; r = 3 + (int)inf_get(&z, 2); }
                else r = s == 17 ? 3 + (int)inf_get(&z, 3) : 11 + (int)inf_get(&z, 7);
                if (i + r > nl + nd) return Z_DATA_ERROR;
                while (r--) len[i++] = (uint8_t)v;
            }
            { uint8_t dl[32]; memcpy(dl, len + nl, (size_t)nd); inf_make(&hl, len, nl); inf_make(&hd, dl, nd); }
        }
        for (;;) {
            int s = inf_sym(&z, &hl), d;
            unsigned k, dist;
            if (s < 0) return Z_DATA_ERROR;
            if (s < 256) { if (z.pos >= z.cap) return Z_DATA_ERROR; out[z.pos++] = (uint8_t)s; continue; }
            if (s == 256) break;
            if ((s -= 257) > 28) return Z_DATA_ERROR;
            k = lb[s] + inf_get(&z, le[s]);
            d = inf_sym(&z, &hd);
            if (d < 0 || d > 29) return Z_DATA_ERROR;
            dist = db[d] + inf_get(&z, d < 4 ? 0 : d / 2 - 1);
            if (z.bad || dist > z.pos || z.cap - z.pos < k) return Z_DATA_ERROR;
            while (k--) { out[z.pos] = out[z.pos - dist]; z.pos++; }
        }
    } while (!last && !z.bad);
    if (z.bad) return Z_DATA_ERROR;
    *outlen = z.pos;
    return Z_OK;
}
#endif
