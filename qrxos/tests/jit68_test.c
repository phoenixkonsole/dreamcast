/* Compares runtimes/jit68.h with the 68k core: random programs run by both.
 * An SH-4 Linux compiler and qemu-sh4 do for it; RT is the folder adapt.py made:
 *   sh4-linux-gnu-gcc -static -O2 -w -fno-strict-aliasing -IRT/os3 -o t tests/jit68_test.c -lm -latomic && qemu-sh4 ./t [count] [seed] */
#include <stdint.h>
#include <stddef.h>
uint8_t *qrx_dc_chip(uint32_t a, uint32_t n) { (void)a; (void)n; return NULL; }
static int ahead = 8;
#define J68_AHEAD ahead
#include "qrx68100ec64.c"
#define RAM 0x10000
#define CODE 0x8000u
#define DATA 0x1000u
static uint8_t m1[RAM] __attribute__((aligned(8))), m2[RAM] __attribute__((aligned(8))), back[RAM], text[0x1000];
static uint64_t rs = 88172645463325252ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static void make(void)
{
    unsigned n = 0, i;
    while (n < sizeof text - 16) {
        uint8_t w[12];
        uint32_t op = rnd() & 0xFFFF;
        j68_op o;
        for (i = 0; i < 12; i++) w[i] = (uint8_t)rnd();
        switch (rnd() % 12) {
        case 0: op = 0x6000 | (op & 0xF00) | (uint8_t)((rnd() % 100 - 50) & ~1); break;
        case 1: op = 0x4E75; if (rnd() % 8) continue; break;
        case 2: { static const uint16_t t[] = { 0x48E7, 0x4CDF, 0x4E50, 0x4E58, 0x4EA8, 0x4EB9, 0x51C8, 0x50C0, 0x4840, 0x4880, 0x48C0, 0x49C0, 0xC140, 0xD180, 0x4C40, 0x4C00 }; op = t[rnd() % 16] | (rnd() % 3 ? 0 : rnd() & 7); if (op >> 3 == 0x4E75 >> 3) continue; break; }
        case 3: op = (rnd() & 1 ? 0x2000 : 0x3000) | (op & 0xFFF); break;
        case 4: op = 0xE000 | (op & 0xFFF); break;
        case 5: op = (rnd() & 1 ? 0xB000 : 0x5000) | (op & 0xFFF); break;
        }
        if (rnd() & 1) w[2] &= 0xF6;
        if (rnd() % 4) { w[2] = rnd() & 1 ? 0 : w[2] & 0xF8; if (!w[2]) w[3] &= rnd() & 1 ? 0xFE : 0xFC; }
        if ((op >> 12) == 6 && !(op & 0xFF)) { w[2] = rnd() & 1 ? 0 : 0xFF; w[3] &= 0xFE; }
        if ((op & 0xF0F8) == 0x50C8) { w[2] = 0xFF; w[3] = (uint8_t)(rnd() | 0x80) & 0xFE; }
        if (rnd() & 1) { uint32_t a = DATA + (rnd() % 0x4000 & ~(rnd() & 1 ? 3u : 1u)); w[8] = w[4] = w[2]; if ((op & 0x3F) == 0x39 || (op & 0x3F) == 0x38) { if ((op & 0x3F) == 0x39) { w[2] = w[3] = 0; w[4] = a >> 8; w[5] = a; } else { w[2] = a >> 8; w[3] = a; } } }
        w[0] = (uint8_t)(op >> 8); w[1] = (uint8_t)op;
        j68_decode(w, CODE + n, &o);
        if (o.k == K_BAD && rnd() % 100) continue;
        if (o.k == K_EXEC && rnd() % 2) continue;
        if (o.k >= K_JCC && o.k < K_BAD && o.k != K_JCC && o.k != K_DBCC && rnd() % 4) continue;
        if ((o.k == K_JCC || o.k == K_JMP || o.k == K_BSR || o.k == K_DBCC) && (o.to - CODE >= sizeof text - 32 || (o.to & 1))) continue;
        if (o.d.r == 15 && (o.k == K_MOVEA || o.k == K_ALUA || o.k == K_LEA || o.k == K_EXG) && rnd() % 30) continue;
        for (i = 0; i < 2; i++) { j68_ea *a = i ? &o.d : &o.s; if ((a->k == E_ABS || (a->k == E_IDX && a->r == 16)) && a->v - DATA > 0xB000) break; if (a->k == E_IDX && rnd() % 3) break; }
        if (i < 2 && rnd() % 40) continue;
        memcpy(text + n, w, o.len); n += o.len;
    }
}
static void print(const char *n, qec64_cpu *c)
{
    int i;
    printf("%s pc %05x ccr %02x", n, (uint32_t)c->pc, c->ccr);
    for (i = 0; i < 16; i++) printf(" %x", (uint32_t)(i < 8 ? c->d[i] : c->a[i - 8]));
    puts("");
}
int main(int argc, char **argv)
{
    unsigned long count = argc > 1 ? strtoul(argv[1], NULL, 0) : 1000ul, i, bad = 0, steps = 0, native = 0, odd = 0;
    static qec64_cpu a, b, st, snap;
    static F68 look;
    static uint32_t trace[600];
    if (argc > 2) rs ^= strtoull(argv[2], NULL, 0) * 0x9E3779B97F4A7C15ull;
    for (i = 0; i < RAM; i++) back[i] = (uint8_t)rnd();
    for (i = 0; i + 4 < 0x6000; i += 4) if (rnd() & 1) { uint32_t v = DATA + (rnd() & 0x3FFE); back[i] = back[i + 1] = 0; back[i + 2] = v >> 8; back[i + 3] = v; }
    memcpy(m1, back, RAM); memcpy(m2, back, RAM);
    qec64_init(&a, m1, RAM, 0);
    look.m = m1; look.top = RAM - 4;
    for (i = 0; i < count && bad < 5; i++) {
        unsigned k, did, killed, max = 20 + rnd() % 160;
        volatile unsigned where = 0, n = 0, ok = 0, at = 0, end = 0;
        ctx x;
        if (i % 16 == 0) { make(); for (k = 0; k < j68.nall * 0 + 1; k++) memset(j68.churn, 0, sizeof j68.churn); }
        memcpy(back + CODE, text, sizeof text);
        for (k = 0; k < RAM; k += 256) if (memcmp(m1 + k, back + k, 256)) { qrx_code_written(k, 256); memcpy(m1 + k, back + k, 256); }
        memcpy(m2, back, RAM);
        a.m64 = false; a.supervisor = true; a.status = QEC64_RUNNING;
        for (k = 0; k < 8; k++) {
            uint32_t t = rnd() % 4;
            a.d[k] = t == 0 ? rnd() : t == 1 ? rnd() % 70 : t == 2 ? rnd() & 0xFFFF : 0u - rnd() % 5;
            a.a[k] = DATA + (rnd() & (rnd() % 3 ? 0x3FFC : 0x3FFE)) + (rnd() % 40 == 0);
        }
        a.a[7] = 0x6000 + (rnd() & 0x7FC);
        a.ccr = rnd() & 31; a.pc = CODE + (rnd() % 0xE00 & ~1u);
        b = a; b.ram = m2; b.code_map = NULL; st = b;
        memset(j68.warm, 255, sizeof j68.warm);
        killed = j68.killed;
        did = jit68(&a, max);
        memset(&x, 0, sizeof x);
        x.c = &b;
        if (setjmp(x.out)) { odd++; end = 1; }
        for (;;) {
            for (k = 0; k < 8 && (uint32_t)a.d[k] == (uint32_t)b.d[k] && (uint32_t)a.a[k] == (uint32_t)b.a[k]; k++) ;
            if (k == 8 && (uint32_t)a.pc == (uint32_t)b.pc && (n == did || ((j68.killed != killed || jit68_gave) && n <= did && did - n <= J68_MAX)) && !memcmp(m1, m2, RAM)) {
                uint32_t w = (ahead = 40, j68_flags_at(&look, (uint32_t)a.pc, 6)), m = (w & JN ? NF : 0) | (w & JZ ? ZF : 0) | (w & JV ? VF : 0) | (w & JC ? CF : 0) | (w & JX ? XF : 0);
                ahead = 8;
                if (jit68_gave) { j68_op o; j68_decode(m1 + a.pc, a.pc, &o); if (o.k != K_BAD) m &= ~((o.fw & JN ? NF : 0) | (o.fw & JZ ? ZF : 0) | (o.fw & JV ? VF : 0) | (o.fw & JC ? CF : 0) | (o.fw & JX ? XF : 0)); }
                if (!((a.ccr ^ b.ccr) & m)) { ok = 1; break; }
            }
            if (n <= did && (uint32_t)a.pc == (uint32_t)b.pc) { snap = b; at = n + 1; for (k = 0; k < RAM && m1[k] == m2[k]; k++) ; where = k; }
            if (n > max + 40 || end) break;
            trace[n++] = (uint32_t)b.pc;
            execute(&x);
        }
        steps += n; native += did;
        if (!ok) {
            bad++;
            printf("test %lu: differs; run of %u, %u steps, the translator says %u, gave up %d\n", i, max, n, did, jit68_gave);
            print("start", &st); print("jit  ", &a); if (at) { print("there", &snap); printf(" after %u; memory differs first at %x\n", at - 1, where); } print("core ", &b); if (end) { printf(" exception in the core at %05x (status %d):", (uint32_t)x.start_pc, b.status); for (k = 0; k < 12 && x.start_pc < RAM - 16; k++) printf(" %02x", m2[x.start_pc + k]); puts(""); }
            for (k = 0; k < n && k < 45; k++) { j68_op o; int q; if (trace[k] - CODE >= sizeof text) continue; j68_decode(back + trace[k], trace[k], &o); printf(" %05x k%d:", trace[k], o.k); for (q = 0; q < o.len; q += 2) printf(" %02x%02x", back[trace[k] + q], back[trace[k] + q + 1]); if (trace[k] == a.pc) printf("   <-- jit"); puts(""); }
            for (k = 0, n = 0; k < RAM && n < 6; k++) if (m1[k] != m2[k]) { printf(" mem %05x: %02x %02x\n", k, m1[k], m2[k]); n++; }
        }
    }
    printf("%lu programs, %lu steps, %lu by the translator, %lu exceptions, %u blocks, %u killed, %u dropped: %lu differ\n", i, steps, native, odd, j68.blocks, j68.killed, j68.flushes, bad);
    return bad != 0;
}
