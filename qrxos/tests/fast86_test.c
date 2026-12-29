/* Compares runtimes/fast86.h with the x86 core it speeds up, one random instruction at a time.
 * Host: cc -O2 -w -I<build>/rt/core -o t tests/fast86_test.c <build>/rt/qmath/... -lm && ./t [count] [seed] */
#include <stdint.h>
uint32_t qrx_ms(void) { return 0; }
#include "qrx86core.c"
#define BASE 0x10000u
#define SIZE 0x8000u
static uint64_t rs = 88172645463325252ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static int differ(x86cpu *a, x86cpu *b, uint32_t *at)
{
    uint32_t i;
    for (i = BASE; i < BASE + SIZE; i += 4096) {
        uint8_t *x = x86_host_ptr(a, i), *y = x86_host_ptr(b, i);
        if (memcmp(x, y, 4096)) { int k = 0; while (x[k] == y[k]) k++; *at = i + k; return 1; }
    }
    return 0;
}
int main(int argc, char **argv)
{
    unsigned long count = argc > 1 ? strtoul(argv[1], NULL, 0) : 1000000ul, i, fast = 0, bad = 0;
    static unsigned long all[512], per[512];
    static x86cpu a, b;
    uint32_t at;
    if (argc > 2) rs ^= strtoull(argv[2], NULL, 0) * 0x9E3779B97F4A7C15ull;
    x86_init(&a); x86_init(&b);
    x86_map(&a, BASE, SIZE, 1); x86_map(&b, BASE, SIZE, 1);
    for (i = 0; i < SIZE; i += 4) { uint32_t v = rnd(); x86_wr32(&a, BASE + i, v); x86_wr32(&b, BASE + i, v); }
    x86_protect(&a, BASE + 0x6000, 0x1000, 0); x86_protect(&b, BASE + 0x6000, 0x1000, 0);
    for (i = 0; i < count && bad < 20; i++) {
        uint8_t w[16];
        unsigned k, n, id;
        uint32_t eip = BASE + 0x2000 + (rnd() % 8 ? rnd() & 0x7FF : 0xFF0 - 8 + rnd() % 24), old[8], fl;
        jmp_buf jb;
        for (k = 0; k < 16; k++) w[k] = rnd();
        if (rnd() % 3 == 0) { w[1] = w[0]; w[0] = 0x0F; } else if (rnd() % 12 == 0) { w[1] = 0x88 | (w[1] & 3); w[0] = 0x66; }
        if (rnd() % 2) {                                /* a displacement that leads into the memory */
            uint32_t v = rnd() % 2 ? BASE + rnd() % 0x7F00 : rnd() % 256;
            memcpy(w + (w[0] >= 0xA0 && w[0] <= 0xA3 ? 1 : (w[0] == 0x0F || w[0] == 0x66 ? 3 : 2) + rnd() % 2), &v, 4);
        }
        for (k = 0; k < 8; k++) {
            uint32_t t = rnd() % 4;
            a.r[k] = t == 0 ? rnd() : t == 1 ? rnd() % 70 : BASE + (rnd() % 0x7F00 & ~(rnd() % 3 ? 3u : 0u));
        }
        if (rnd() % 4 == 0) a.r[X86_EDX] = rnd() & 1 ? 0 : (uint32_t)((int32_t)a.r[0] >> 31);
        for (k = 0; k < 64; k++) { uint32_t pg0 = BASE + (k - 16) % 8 * 4096; if (rnd() % 8 == 0) { a.tlb_rtag[k] = 0; } }
        for (k = 0; k < 8; k++) { uint32_t pa = BASE + k * 4096; if (rnd() % 8) { rptr_slow(&a, pa); if (k != 6) wptr_slow(&a, pa); } }
        x86_write_mem(&a, eip, w, 16); x86_write_mem(&b, eip, w, 16);
        a.eip = eip; a.fault = 0; a.stop = 0; a.f_lim = 0;
        switch (rnd() % 4) {
        case 0: x86_set_flags(&a, rnd()); a.eflags &= ~X86_TF; break;
        default: a.lf_op = 1 + rnd() % 11; a.lf_sz = 32; a.lf_a = rnd() % 3 ? rnd() : 5; a.lf_b = rnd() % 3 ? rnd() : a.lf_a; a.lf_cf = rnd() & 1;
            if (a.lf_op == LF_INC || a.lf_op == LF_DEC) a.lf_cf = rnd() & 1 ? X86_CF : 0;
            if (a.lf_op >= LF_SHL) a.lf_b = 1 + rnd() % 31;
            a.lf_res = a.lf_op == LF_ADD ? a.lf_a + a.lf_b : a.lf_op == LF_SUB ? a.lf_a - a.lf_b : rnd() % 4 ? rnd() : 0;
        }
        memcpy(b.r, a.r, 32); b.eip = eip; b.eflags = a.eflags; b.lf_op = a.lf_op; b.lf_sz = a.lf_sz; b.lf_a = a.lf_a; b.lf_b = a.lf_b; b.lf_cf = a.lf_cf; b.lf_res = a.lf_res;
        b.fault = 0; b.stop = 0; b.f_lim = 0;
        id = w[0] == 0x0F ? 256 + w[1] : w[0];
        all[id]++;
        n = fast86(&a, 0xFFFFFFF0u, 1);
        if (!n) {
            if (memcmp(a.r, b.r, 32) || a.eip != b.eip || x86_get_flags(&a) != x86_get_flags(&b) || differ(&a, &b, &at)) { bad++; printf("given up, but changed: %02x %02x %02x eip %x/%x\n", w[0], w[1], w[2], a.eip, b.eip); }
            continue;
        }
        fast++; per[id]++;
        b.jb = &jb;
        if (setjmp(jb)) { bad++; printf("only the core faults: %02x %02x %02x (%s)\n", w[0], w[1], w[2], b.fault_msg); continue; }
        memcpy(old, b.r, 32); fl = x86_get_flags(&b);
        exec_one(&b);
        if (memcmp(a.r, b.r, 32) || a.eip != b.eip || x86_get_flags(&a) != x86_get_flags(&b) || differ(&a, &b, &at)) {
            bad++;
            printf("%02x %02x %02x %02x %02x: eip %x/%x flags %x/%x (from %x)", w[0], w[1], w[2], w[3], w[4], a.eip, b.eip, x86_get_flags(&a), x86_get_flags(&b), fl);
            for (k = 0; k < 8; k++) if (a.r[k] != b.r[k]) printf(" r%u %x/%x (from %x)", k, a.r[k], b.r[k], old[k]);
            if (differ(&a, &b, &at)) printf(" memory %x", at);
            printf("\n");
            for (k = 0; k < SIZE; k += 4096) memcpy(x86_host_ptr(&a, BASE + k), x86_host_ptr(&b, BASE + k), 4096);
        }
    }
    printf("%lu instructions, %lu on the fast way, %lu differences\nnever fast:", i, fast, bad);
    for (i = 0; i < 512; i++) if (all[i] > 50 && !per[i]) printf(" %s%02lx", i > 255 ? "0f" : "", i & 255);
    printf("\n");
    return bad != 0;
}
