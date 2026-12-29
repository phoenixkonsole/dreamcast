/* Compares runtimes/fast68.h with the 68k core it speeds up, one random instruction at a time.
 * Host: cc -O2 -w -I<build>/rt/os3 -D__thread= -o t tests/fast68_test.c -lm && ./t [count] [seed] */
#include <stdint.h>
#include <stddef.h>
uint8_t *qrx_dc_chip(uint32_t a, uint32_t n) { (void)a; (void)n; return NULL; }
#include "qrx68100ec64.c"
#define RAM 0x10000
static uint8_t m1[RAM] __attribute__((aligned(8))), m2[RAM] __attribute__((aligned(8)));
static uint64_t rs = 88172645463325252ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
int main(int argc, char **argv)
{
    unsigned long count = argc > 1 ? strtoul(argv[1], NULL, 0) : 20000000ul, i, fast = 0, bad = 0, per[16] = { 0 }, all[16] = { 0 };
    static qec64_cpu a, b;
    if (argc > 2) rs ^= strtoull(argv[2], NULL, 0) * 0x9E3779B97F4A7C15ull;
    for (i = 0; i < RAM; i++) m1[i] = (uint8_t)rnd();
    memcpy(m2, m1, RAM);
    qec64_init(&a, m1, RAM, 0);
    for (i = 0; i < count && bad < 20; i++) {
        unsigned k, n;
        uint32_t pc = 0x8000, op = rnd() & 0xFFFF;
        uint8_t w[12];
        ctx x;
        a.m64 = false; a.supervisor = true; a.status = QEC64_RUNNING;
        for (k = 0; k < 8; k++) {
            static const uint32_t odd[] = { 0, 1, 0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, 0x8000, 0x7FFF, 0xFF, 0x80, 0x7F };
            uint32_t t = rnd();
            a.d[k] = t % 3 == 0 ? odd[rnd() % 10] : t % 3 == 1 ? rnd() % 70 : rnd();
            a.a[k] = rnd() % 16 ? 0x1000 + (rnd() & 0x3FFE) + (rnd() % 16 == 0) : rnd() % 4 ? RAM - 24 + (rnd() & 30) : rnd();
        }
        a.ccr = rnd() & 31;
        w[0] = op >> 8; w[1] = op;
        for (k = 2; k < 12; k++) w[k] = rnd();
        if (rnd() & 1) w[2] &= 0xF6;                    /* a brief index word more often */
        memcpy(m1 + pc, w, 12); memcpy(m2 + pc, w, 12);
        a.pc = pc;
        b = a; b.ram = m2;
        all[op >> 12]++;
        n = fast68(&a, 1);
        if (!n) {                                       /* given up: nothing may have changed */
            if (memcmp(a.d, b.d, 64) || memcmp(a.a, b.a, 64) || a.pc != b.pc || a.ccr != b.ccr) { bad++; printf("give-up changed the state: %04x\n", op); }
            a = b; a.ram = m1;
            if (i % 64 == 0 && memcmp(m1, m2, RAM)) { bad++; printf("memory changed before %04x was given up\n", op); memcpy(m1, m2, RAM); }
            continue;
        }
        fast++; per[op >> 12]++;
        memset(&x, 0, sizeof x);
        x.c = &b;
        if (setjmp(x.out)) { bad++; printf("%04x %02x%02x %02x%02x: only the core stops (%d)\n", op, w[2], w[3], w[4], w[5], b.status); memcpy(m1, m2, RAM); continue; }
        execute(&x);
        for (k = 0; k < 8; k++) if ((uint32_t)a.d[k] != (uint32_t)b.d[k] || (uint32_t)a.a[k] != (uint32_t)b.a[k]) break;
        if (k < 8 || (uint32_t)a.pc != (uint32_t)b.pc || a.ccr != b.ccr || (i % 16 == 0 || (op >> 12) == 4 ? memcmp(m1, m2, RAM) : 0)) {
            bad++;
            printf("%04x %02x%02x %02x%02x: pc %x/%x ccr %02x/%02x", op, w[2], w[3], w[4], w[5], (uint32_t)a.pc, (uint32_t)b.pc, a.ccr, b.ccr);
            if (k < 8) printf(" reg %u: d %08x/%08x a %08x/%08x", k, (uint32_t)a.d[k], (uint32_t)b.d[k], (uint32_t)a.a[k], (uint32_t)b.a[k]);
            else for (k = 0; k < RAM; k++) if (m1[k] != m2[k]) { printf(" memory %x: %02x/%02x", k, m1[k], m2[k]); break; }
            printf("\n");
            memcpy(m1, m2, RAM);
        }
    }
    printf("%lu instructions, %lu on the fast way, %lu differences\nfast per line:", i, fast, bad);
    for (i = 0; i < 16; i++) printf(" %lx:%lu%%", i, all[i] ? per[i] * 100 / all[i] : 0);
    printf("\n");
    return bad != 0;
}
