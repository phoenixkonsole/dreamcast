/* Compares ../sys/jit.h with Musashi: random programs run by both. In the Makefile: make jit-test; needs an SH-4 Linux compiler and qemu-sh4.
 * Every instruction counts one cycle here, so what the recompiler has used says how many Musashi has to do. */
#define SLOW 0
#define J68_DEBUG
#define J68_AHEAD ahead
static int ahead = 8;
int poll_shape(unsigned a, unsigned b) { (void)a; (void)b; return 0; }
int poll_spin(unsigned a) { (void)a; return 0; }
void poll_irq(void) {} int fb_skip;
#define J68_WARM 2
#define J68_OFTEN 3
#include "../sys/cpu.c"
uint32_t frames;
#undef top
#include <stdio.h>
#include <stdbool.h>
#include "m68kcpu.h"
cpu_state cs;
#define CODE 0x8000u
#define LEN 0x1000u
#define DATA 0x1000u
#define TOP 0x20000u
static uint8_t memory[RAM_SIZE + 64] __attribute__((aligned(64))), r0[ROM_SIZE], r1[ROM_SIZE];
uint8_t *ram = memory, *rom = r0, *ext = r1;
static uint8_t start[TOP], after[TOP];
static uint32_t log_sum, log_n;
static uint64_t rs = 88172645463325252ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
/* the "chip registers": what is read depends on the address, what is written is summed up */
uint32_t bus_r(uint32_t a, int z)
{
    a &= 0xFFFFFF;
    if (a < RAM_SIZE) { uint32_t v = 0; int i; for (i = 0; i < 1 << z; i++) v = v << 8 | ram[a + i]; return v; }
    if (a >= 0xF80000) { uint32_t v = 0; int i; for (i = 0; i < 1 << z; i++) v = v << 8 | rom[(a + i) & (ROM_SIZE - 1)]; return v; }
    if (a - 0xE00000 < ROM_SIZE) { uint32_t v = 0; int i; for (i = 0; i < 1 << z; i++) v = v << 8 | ext[(a + i) & (ROM_SIZE - 1)]; return v; }
    a = a * 2654435761u; return z == 2 ? a : z ? a >> 16 : a >> 24;
}
void bus_w(unsigned a, unsigned v, int z);
unsigned bus_r(unsigned a, int z); unsigned custom_busy(void) { return bus_r(0xDFF002, 0); }
void custom_w(unsigned r, unsigned v) { cs.left += 8; bus_w(0xDFF000 | r, v, 1); }
void bus_w(uint32_t a, uint32_t v, int z)
{
    a &= 0xFFFFFF; v &= z == 2 ? 0xFFFFFFFF : z ? 0xFFFF : 255;
    if (a < RAM_SIZE) { int i; mem_dirty(a, 1u << z); for (i = 0; i < 1 << z; i++) ram[a + i] = (uint8_t)(v >> ((1 << z) - 1 - i) * 8); return; }
    if (j68_debug) printf("io %06x %x %d pc %x\n", a, v, z, cs.pc);
    log_sum = (log_sum ^ a ^ v) * 16777619u + (uint32_t)z; log_n++;
}
static void make(void)
{
    static uint8_t text[LEN];
    unsigned n = 0, i;
    while (n < LEN - 16) {
        uint8_t w[12];
        uint32_t op = rnd() & 0xFFFF;
        j68_op o;
        for (i = 0; i < 12; i++) w[i] = (uint8_t)rnd();
        switch (rnd() % 14) {
        case 13: { static const uint16_t t[] = { 0x4E40, 0x4E73, 0x40C0, 0x46C0, 0x007C, 0x027C, 0x0A7C, 0x4E60, 0x4E68, 0x4E77, 0x4E74, 0x46FC, 0x40E7, 0x46DF }; unsigned k = rnd() % 14; op = t[k] | (k == 0 ? rnd() & 15 : k == 2 || k == 3 || k == 7 || k == 8 ? rnd() & 7 : 0); if (rnd() % 4) w[2] |= 0x20; w[2] &= 0x27; break; }
        case 0: op = 0x6000 | (op & 0xF00) | (uint8_t)((rnd() % 100 - 50) & ~1); break;
        case 1: op = 0x4E75; if (rnd() % 8) continue; break;
        case 2: { static const uint16_t t[] = { 0x48E7, 0x4CDF, 0x4E50, 0x4E58, 0x4EA8, 0x4EB9, 0x51C8, 0x50C0, 0x4840, 0x4880, 0x48C0, 0x49C0, 0xC140, 0xD180, 0x4C40, 0x4C00 }; op = t[rnd() % 16] | (rnd() % 3 ? 0 : rnd() & 7); if (op >> 3 == 0x4E75 >> 3) continue; break; }
        case 3: op = (rnd() & 1 ? 0x2000 : 0x3000) | (op & 0xFFF); break;
        case 4: op = 0xE000 | (op & 0xFFF); break;
        case 5: op = (rnd() & 1 ? 0xB000 : 0x5000) | (op & 0xFFF); break;
        case 6: op = (rnd() & 1 ? 0x48C0 : 0x4CC0) | (rnd() & 0x3F); if (rnd() & 1) w[2] &= w[3], w[3] &= rnd(); break;
        }
        if (rnd() & 1) w[2] &= 0xF6;
        if (rnd() % 4) { w[2] = rnd() & 1 ? 0 : w[2] & 0xF8; if (!w[2]) w[3] &= rnd() & 1 ? 0xFE : 0xFC; }
        if ((op >> 12) == 6 && !(op & 0xFF)) { w[2] = rnd() & 1 ? 0 : 0xFF; w[3] &= 0xFE; }
        if ((op & 0xF0F8) == 0x50C8) { w[2] = 0xFF; w[3] = (uint8_t)(rnd() | 0x80) & 0xFE; }
        if (rnd() & 1) { uint32_t a = DATA + (rnd() % 0x4000 & ~(rnd() & 1 ? 3u : 1u)); w[8] = w[4] = w[2]; if ((op & 0x3F) == 0x39) { w[2] = w[3] = 0; w[4] = (uint8_t)(a >> 8); w[5] = (uint8_t)a; if (!(rnd() % 4)) { w[3] = rnd() & 1 ? 0xDF : 0xF9; w[4] = 0xF0; } } else if ((op & 0x3F) == 0x38) { w[2] = (uint8_t)(a >> 8); w[3] = (uint8_t)a; } }
        w[0] = (uint8_t)(op >> 8); w[1] = (uint8_t)op;
        j68_decode(w, CODE + n, &o);
        if (o.k == K_BAD) continue;
        if (o.k == K_EXEC && rnd() % 2) continue;
        if (o.k >= K_JCC && o.k != K_JCC && o.k != K_DBCC && o.k != K_SYS && rnd() % 4) continue;
        if ((o.k == K_JCC || o.k == K_JMP || o.k == K_BSR || o.k == K_DBCC) && (o.to - CODE >= LEN - 32 || (o.to & 1))) continue;
        if (o.d.r == 15 && (o.k == K_MOVEA || o.k == K_ALUA || o.k == K_LEA || o.k == K_EXG) && rnd() % 30) continue;
        for (i = 0; i < 2; i++) { j68_ea *a = i ? &o.d : &o.s; if (a->k == E_ABS && a->v - DATA > 0xB000 && a->v < 0xD00000) break; if (a->k == E_IDX && rnd() % 3) break; }
        if (i < 2 && rnd() % 40) continue;
        memcpy(text + n, w, o.len); n += o.len;
    }
    memcpy(ram + CODE, text, LEN);
}
static void reset_sr(void) { m68ki_set_sr_noint(0x2700); memset(REG_SP_BASE, 0, 7 * sizeof *REG_SP_BASE); REG_VBR = 0; REG_SFC = REG_DFC = 0; REG_CACR = REG_CAAR = 0; CPU_STOPPED = 0; }
static void print(const char *n, const cpu_state *c, uint32_t sr)
{
    int i;
    printf("%s pc %05x sr %04x", n, c->pc, sr);
    for (i = 0; i < 16; i++) printf(" %x", c->r[i]);
    puts("");
}
/* the flags somebody still looks at; the recompiler leaves the others as they are */
static uint32_t flags(void)
{
    uint32_t w = (ahead = 40, j68_flags_at(&cs, cs.pc, 6)), m = (w & JN ? 8 : 0) | (w & JZ ? 4 : 0) | (w & JV ? 2 : 0) | (w & JC ? 1 : 0) | (w & JX ? 16 : 0);
    ahead = 8;
    return m68ki_get_sr() & (0xFF00 | m);
}
extern unsigned char m68ki_cycles[][0x10000];
int main(int argc, char **argv)
{
    unsigned long count = argc > 1 ? strtoul(argv[1], NULL, 0) : 1000ul, i, bad = 0, steps = 0, lost = 0, selfs = 0, selfbad = 0; int astray;
    static uint8_t ones[256];
    if (argc > 2) rs ^= strtoull(argv[2], NULL, 0) * 0x9E3779B97F4A7C15ull;
    rom[4] = 0; rom[5] = 0xF8;
    cpu_reset(); cs.top = RAM_SIZE - 4;
    memset(m68k_cycles, 1, 0x10000); CYC_INSTRUCTION = m68k_cycles; memset(ones, 1, sizeof ones); m68k_cd32_table();
    CYC_EXCEPTION = ones; CYC_BCC_NOTAKE_B = CYC_BCC_NOTAKE_W = CYC_DBCC_F_NOEXP = CYC_DBCC_F_EXP = CYC_SCC_R_TRUE = CYC_MOVEM_W = CYC_MOVEM_L = CYC_SHIFT = 0;
    for (i = 0; i < ROM_SIZE; i++) { rom[i] = (uint8_t)rnd(); ext[i] = (uint8_t)rnd(); }
    for (i = 0; i < count && bad < 5; i++) {
        cpu_state a, b; uint32_t sra, srb, n, suma, k, max;
        if (!(i & 7)) { for (k = 0; k < TOP; k += 4) wr32(ram + k, rnd()); for (k = 0; k < 256; k++) wr32(ram + k * 4, CODE + (rnd() & 0xFFE)); make(); code_written(0, TOP); }
        else { uint32_t at = DATA + (rnd() & 0x3FFE), q = rnd() % 64; for (k = 0; k < q; k++) ram[at + k] = (uint8_t)rnd(); }
        reset_sr();
        for (k = 0; k < 16; k++) cs.r[k] = k < 8 ? (rnd() & 1 ? rnd() : rnd() % 300 - 100) : DATA + (rnd() % 0x4000 & ~(rnd() % 8 ? 3u : 1u));
        if (!(rnd() % 4)) cs.r[13] = 0xDFF000; if (!(rnd() % 8)) cs.r[10] = CODE + (rnd() & 0xFFE);
        cs.r[15] = 0x18000;
        cs.pc = CODE;
        cs.n = rnd() & 1 ? -1 : 0; cs.z = rnd() & 1; cs.v = rnd() & 1; cs.c = rnd() & 1; cs.x = rnd() & 1;
        m68k_from_state(); m68ki_set_sr_noint(0x2700 | m68ki_get_ccr());
        memcpy(start, ram, TOP); b = cs;
        max = 1 + rnd() % 400; if (getenv("SHOW")) { fprintf(stderr, "%lu max %u\n", i, max); j68_debug = atoi(getenv("SHOW")) == (int)i; setbuf(stdout, NULL); } cs.left = (int32_t)max; log_sum = log_n = 0;
        j68_run(); m68k_from_state();
        a = cs; sra = flags(); if (getenv("SHOW")) printf("musashi\n"); n = max - (uint32_t)cs.left; suma = log_sum; memcpy(after, ram, TOP);
        if (getenv("SHOW")) fprintf(stderr, "musashi %u\n", n);
        k = j68.off; memcpy(ram, start, TOP); { int32_t *f = &b.n; (void)f; }
        { cpu_state keep = cs; (void)keep; reset_sr(); cs = b; }
        m68k_from_state(); m68ki_set_sr_noint(0x2700 | m68ki_get_ccr()); log_sum = log_n = 0;
        { uint8_t *map = code_map; code_map = NULL; astray = 0; for (k = 0; k < n; k++) { if ((cs.pc & 1) || cs.pc >= TOP) astray = 1; else { uint32_t op = rd16(ram + cs.pc); if (op == 0x4E72 || op == 0x4E70 || ((op & 0xF9C0) == 0x08C0 && op & 0x600)) astray = 1; } m68k_cd32_step(); } code_map = map; }
        srb = flags(); steps += n;
        bool same = !(memcmp(a.r, cs.r, 64) || a.pc != cs.pc || sra != srb || suma != log_sum || memcmp(ram, after, TOP));
        if (memcmp(after + CODE, start + CODE, LEN)) selfs++;
        if (astray) lost++;             /* jumped to nowhere: what is fetched there is no program; or STOP, RESET and CAS, which do not count one cycle even here */
        else if (!same && memcmp(after + CODE, start + CODE, LEN)) selfbad++;     /* it changed the block it was in, whose flags were left out because the old code did not need them */
        else if (memcmp(a.r, cs.r, 64) || a.pc != cs.pc || sra != srb || suma != log_sum || memcmp(ram, after, TOP)) {
            printf("program %lu, %u instructions: differ%s%s\n", i, n, memcmp(ram, after, TOP) ? ", memory" : "", suma != log_sum ? ", registers of the machine" : "");
            print("jit    ", &a, sra); print("musashi", &cs, srb); bad++;
            if (argc > 3) {                                     /* find the first block that goes wrong */
                uint32_t m;
                for (m = 1; m <= max; m++) {
                    uint32_t used;
                    memcpy(ram, start, TOP); cpu_drop(); reset_sr(); cs = b; m68k_from_state(); m68ki_set_sr_noint(0x2700 | m68ki_get_ccr()); cs.left = (int32_t)m; j68_run(); m68k_from_state(); a = cs; sra = flags(); used = m - (uint32_t)cs.left; memcpy(after, ram, TOP);
                    memcpy(ram, start, TOP); reset_sr(); cs = b; m68k_from_state(); m68ki_set_sr_noint(0x2700 | m68ki_get_ccr());
                    { uint8_t *map = code_map; uint32_t pcs[64], srs[64], q; code_map = NULL; for (k = 0; k < used; k++) { pcs[k & 63] = cs.pc; srs[k & 63] = m68ki_get_sr(); m68k_cd32_step(); } code_map = map; srb = flags();
                      if (memcmp(a.r, cs.r, 64) || a.pc != cs.pc || sra != srb || memcmp(ram, after, TOP)) {
                        printf("after %u:\n", used); { cpu_state o = cs; memcpy(ram, start, TOP); cpu_drop(); reset_sr(); cs = b; cs.left = (int32_t)m; printf("max %u\n", m); j68_debug = 1; j68_run(); j68_debug = 0; cs = o; } print("jit    ", &a, sra); print("musashi", &cs, srb);
                        for (q = used > 30 ? used - 30 : 0; q < used; q++) { uint32_t p = pcs[q & 63]; if (p >= TOP) p &= TOP - 1; printf(" %05x: sr %04x, %04x %04x %04x %04x\n", p, srs[q & 63], rd16(ram + p), rd16(ram + p + 2), rd16(ram + p + 4), rd16(ram + p + 6)); }
                        break; } }
                }
                for (cs = b, memcpy(ram, start, TOP), m68k_from_state(), m68ki_set_sr_noint(0x2700 | m68ki_get_ccr()), k = 0; k < n; k++) {
                    uint32_t p = cs.pc & (TOP - 1);
                    printf(" %05x: %04x %04x %04x %04x", p, rd16(ram + p), rd16(ram + p + 2), rd16(ram + p + 4), rd16(ram + p + 6)); m68k_cd32_step();
                    printf(" ->"); { int q; for (q = 0; q < 16; q++) printf(" %x", cs.r[q]); } printf(" ccr %02x\n", m68ki_get_ccr());
                }
                return 1;
            }
        }
        if ((i & 7) == 7 || memcmp(after + CODE, start + CODE, LEN) || memcmp(ram + CODE, start + CODE, LEN)) code_written(0, TOP);       /* else the next program finds the blocks of this one */
        memcpy(ram, start, TOP);
        if (i & 1) memcpy(ram, after, CODE);
    }
    printf("%lu programs, %lu instructions, %lu went astray (not compared), %lu changed themselves (%lu of them differ), %lu differ; %u blocks translated, %u times the oldest went\n", i, steps, lost, selfs, selfbad, bad, j68.blocks, j68.gone);
    return bad != 0;
}
