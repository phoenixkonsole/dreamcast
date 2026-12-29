/* Checks runtimes/zip_dc.h: memory that is packed again and again must always read as it was written, for the
 * core, for translated code and for the host. Build and run like jit86_test.c: ./t [rounds] [seed] */
#include <stdint.h>
uint32_t qrx_ms(void) { static uint32_t t; return t += 400; }
#include "qrx86core.c"
#define N 512u                          /* pages */
#define BASE 0x400000u
#define CODE 0x10000u
static uint8_t copy[N * 4096];
static uint32_t rs = 1;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; return rs ^= rs << 5; }
static void hook(x86cpu *c) { (void)c; if (!(rnd() & 3)) zip_some(1 + (rnd() & 63), rnd() & 1); }
/* for (n) { esi = esi * 1103515245 + 12345; a = esi >> 11 & mask; add [ebx+a], esi; eax += [ebx+a]; } hlt-like jump to 0 */
static const uint8_t text[] = {
    0x69, 0xF6, 0x6D, 0x4E, 0xC6, 0x41,             /* imul esi, esi, 1103515245 */
    0x81, 0xC6, 0x39, 0x30, 0, 0,                   /* add esi, 12345 */
    0x89, 0xF2, 0xC1, 0xEA, 0x09,                   /* mov edx, esi; shr edx, 9 */
    0x81, 0xE2, 0xFC, 0xFF, 0x1F, 0,                /* and edx, 1FFFFC (2 MB) */
    0x01, 0x34, 0x13, 0x03, 0x04, 0x13,             /* add [ebx+edx], esi; add eax, [ebx+edx] */
    0x49, 0x75, 0xE0, 0xC3 };                       /* dec ecx; jnz; ret */
int main(int argc, char **argv)
{
    static x86cpu a;
    unsigned rounds = argc > 1 ? (unsigned)atoi(argv[1]) : 200, i, k, bad = 0;
    static uint8_t t1[5000], t2[4096];
    if (argc > 2) rs = (uint32_t)atoi(argv[2]) * 2654435761u | 1;
    for (i = 0; i < rounds * 20; i++) {              /* the packing alone */
        unsigned kind = rnd() % 7, n;
        if (kind == 6) for (k = 0; k < 4096; ) { unsigned q = 1 + rnd() % (i % 40 + 2); uint8_t v = (uint8_t)(rnd() & 3); while (q-- && k < 4096) t2[k++] = v; }      /* runs of a few bytes */
        else
        for (k = 0; k < 4096; k++) t2[k] = (uint8_t)(kind == 0 ? rnd() : kind == 1 ? 0 : kind == 2 ? k >> 3 : kind == 3 ? rnd() & 3 : kind == 4 ? (k % (2 + i % 900)) * 7 : (rnd() & 15) ? 5 : rnd());
        memset(t1, 0xEE, sizeof t1);
        n = zip_pack(t2, t1, 4096 * 3 / 4);
        for (k = 3072; k < sizeof t1; k++) if (t1[k] != 0xEE) { printf("packing wrote too far\n"); bad++; break; }
        if (n) { uint8_t *o = malloc(4096); zip_unpack(t1, o); if (memcmp(o, t2, 4096)) { printf("kind %u unpacks wrong\n", kind); bad++; } free(o); }
        else if (kind != 0 && kind != 3 && kind != 5 && kind != 6) { printf("kind %u does not pack\n", kind); bad++; }
    }
    x86_init(&a);
    x86_map(&a, BASE, N * 4096, 1); x86_map(&a, CODE, 0x2000, 1); x86_map(&a, 0x20000, 0x2000, 1);
    x86_write_mem(&a, CODE, text, sizeof text);
    a.yield_hook = hook;
    x86_pack(&a);
    for (i = 0; i < rounds && !bad; i++) {
        uint32_t at = rnd() % (N * 4096 - 9000), n = 1 + rnd() % 9000, eax = 0, esi = rnd(), v, cnt = 1 + rnd() % 60000;
        static uint8_t buf[9000];
        for (k = 0; k < n; k++) buf[k] = (uint8_t)(i & 1 ? rnd() : k >> 5);
        x86_write_mem(&a, BASE + at, buf, n); memcpy(copy + at, buf, n);
        a.r[X86_ESI] = esi; a.r[X86_EBX] = BASE; a.r[X86_ECX] = cnt; a.r[X86_EAX] = 0; a.r[X86_ESP] = 0x21000;
        x86_wr32(&a, 0x21000, 0xFFFF1000u); a.eip = CODE;
        x86_run(&a, 0xFFFF1000u);
        for (k = 0; k < cnt; k++) { esi = esi * 1103515245u + 12345u; v = esi >> 9 & 0x1FFFFC; *(uint32_t *)(void *)(copy + v) += esi; eax += *(uint32_t *)(void *)(copy + v); }
        if (a.fault || a.r[X86_EAX] != eax) { printf("round %u: fault %d at %x (%s), eax %x, not %x\n", i, a.fault, a.eip, a.fault_msg, a.r[X86_EAX], eax); bad++; }
        zip_some(rnd() & 511, 1);
        if (!(i & 7)) for (k = 0; k < N; k++) { uint8_t *p = x86_host_ptr(&a, BASE + k * 4096); if (!p || memcmp(p, copy + k * 4096, 4096)) { printf("round %u: page %u differs\n", i, k); bad++; break; } }
        if (!(rnd() & 15)) { k = rnd() % N; x86_unmap(&a, BASE + k * 4096, 4096); x86_map(&a, BASE + k * 4096, 4096, 1); memset(copy + k * 4096, 0, 4096); }
    }
    printf("%u rounds, %u wrong; %u pages packed, %u unpacked, %u blocks translated\n", i, bad, zip_out, zip_in, a.j_state ? a.j_state->blocks : 0);
    x86_free(&a);
    return bad != 0;
}
