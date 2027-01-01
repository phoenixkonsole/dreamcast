/* Random ARM programs, once with Opera's interpreter and once recompiled: registers, flags and memory must be the same.
 * jit_test [programs] [first seed]. A program that differs is shortened first and then shown. */
#include "machine.h"
#include "opera_arm.h"
#include "opera_arm_core.h"
#include "opera_clio.h"
#include "opera_madam.h"
#include "opera_mem.h"
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
arm_core_t *opera_arm_core(void); int opera_arm_io(uint32_t, uint32_t *, bool, bool), opera_arm_overlay(void);
#define CODE 0x20000
#define DATA 0x100000
#define DATAN 0x2000
#define LEN 40
int32_t cpu_left; uint32_t machine_line, machine_fields; void (*machine_line_hook)(uint32_t);
void machine_sync(void) {}
void machine_break(void) {}
void opera_3do_dipir_reset(void) {}
void opera_3do_soft_reset(void) {}
static uint32_t rs = 1;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static uint32_t pick(uint32_t n) { return (rnd() >> 7) % n; }
static const uint8_t work[] = {0,1,2,3,4,5,6,7,12,14}, base[] = {8,9,10,13,11};
typedef struct { uint32_t r[16], cpsr, prog[LEN], data[DATAN / 4]; } Case;
typedef struct { uint32_t r[16], cpsr, data[DATAN / 4], nv[64]; } Result;
static uint32_t W(void) { return work[pick(sizeof work)]; }
static uint32_t any(void) { return pick(12) ? W() : pick(2) ? 15 : base[pick(5)]; }
static uint32_t value(void) {
    static const uint32_t v[] = {0, 1, 0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, 2, 31, 32, 33, 0xFF, 0x100};
    return pick(3) ? rnd() : v[pick(11)];
}
static void make(Case *c) {
    int i, k; for(i = 0; i < 15; i++) c->r[i] = value();
    for(i = 0; i < 4; i++) c->r[base[i]] = DATA + 0x800 + pick(0x400) * 4;
    c->r[11] = 0x03140040; c->r[15] = CODE; c->cpsr = (pick(4) ? 0xD3 : 0xD1) | rnd() << 28;
    for(i = 0; i < DATAN / 4; i++) c->data[i] = rnd();
    for(i = 0; i < LEN - 1; i++) {
        uint32_t cond = pick(3) ? 14 : pick(14), op, s = pick(2) << 20, o;
        switch(pick(13)) {
        default:
            o = pick(16); if(o >= 8 && o <= 11) s = 1 << 20;
            op = o << 21 | s | any() << 16 | W() << 12;
            if(pick(2)) op |= 1 << 25 | pick(256) | (pick(2) ? pick(16) << 8 : 0);
            else if(pick(4) == 0) op |= 0x10 | W() << 8 | pick(4) << 5 | any();
            else op |= (pick(2) ? pick(128) << 5 : 0) | any();
            break;
        case 7: op = 0x90 | pick(2) << 21 | s | W() << 16 | W() << 12 | W() << 8 | W(); break;
        case 8: case 9: {
            int b = base[pick(5)], load = pick(2), pre = pick(2), wb = b != 11 ? pick(2) : 0, byte = pick(3) == 0;
            if(b == 11) pre = 1;
            op = 0x04000000 | pre << 24 | pick(2) << 23 | byte << 22 | wb << 21 | load << 20 | b << 16 | (pick(8) ? W() : load ? W() : 15) << 12;
            if(pick(4)) { op |= pick(8) ? pick(16) * 4 : pick(300); if(b == 11 && !(op >> 23 & 1)) op &= ~0xFFF, op |= pick(8) * 4; }
            else { int x = W(); c->prog[i++] = 0xE2000000 | x << 16 | x << 12 | (pick(4) ? 0x3C : 0xFF); if(i >= LEN - 1) return; op |= 1 << 25 | x; if(b != 11) op |= pick(3) << 7 | (pick(6) ? 0 : 3 << 5 | 31 << 7); if(b == 11) op |= 1 << 23; }
            break; }
        case 10: {
            uint32_t list = 0; int b = base[pick(5)]; for(k = 0; k < 10; k++) if(!pick(3)) list |= 1u << work[k];
            if(!list) list = 2; op = 0x08000000 | pick(4) << 23 | (b == 11 ? 0 : pick(2)) << 21 | pick(2) << 20 | b << 16 | list; break; }
        case 11: op = 0x0A000000 | pick(5); if(pick(2)) op |= 1 << 24; if(!pick(4)) op = 0x0128F000 | W(); break;
        case 12: {                                               /* a new pc, mostly on a condition: returns, tables */
            const int to = i + 3 + pick(5), x = W(), kind = pick(4); if(pick(2)) cond = pick(14); op = 0x01A00000; if(to >= LEN) break;
            if(kind == 0) { op = 0x028FF000 | (to - i - 2) * 4; break; }
            c->prog[i++] = 0xE3A00601 | x << 12; c->prog[i] = 0xE3800E00 | x << 16 | x << 12 | (i - 1);            /* x = DATA + 16 * (i - 1) */
            k = (i - 1) * 4; for(int j = 0; j < 4; j++) c->data[k + j] = CODE + to * 4; i++;
            if(i >= LEN - 1) return;
            if(kind == 1) op = 0x0590F000 | x << 16; else op = 0x08908000 | x << 16 | (pick(3) ? 1u << W() : 0) | (pick(2) ? 1u << W() : 0);
            break; }
        }
        if((op & 0x0F000000) == 0x0A000000 && i + 2 + (op & 15) >= LEN) op = 0x01A00000;
        c->prog[i] = cond << 28 | op;
    }
}
static void setup(const Case *c) {
    arm_core_t *a = opera_arm_core(); int i;
    memcpy(a->USER, c->r, 64); a->CPSR = c->cpsr; a->MAS_Access_Exept = 0;
    for(i = 0; i < DATAN / 4; i++) opera_mem_write32(DATA + i * 4, c->data[i]);
    for(i = 0; i < 64; i++) { uint32_t v = 0; opera_arm_io(0x03140000 + i * 4, &v, true, false); }
    for(i = 0; i < LEN; i++) opera_mem_write32(CODE + i * 4, i == LEN - 1 ? 0xEAFFFFFE : c->prog[i]);
    machine_code_written(CODE, LEN * 4);
}
static void take(Result *r) {
    arm_core_t *a = opera_arm_core(); int i; memcpy(r->r, a->USER, 64); r->cpsr = a->CPSR;
    for(i = 0; i < DATAN / 4; i++) r->data[i] = opera_mem_read32(DATA + i * 4);
    for(i = 0; i < 64; i++) opera_arm_io(0x03140000 + i * 4, &r->nv[i], false, false);
}
static sigjmp_buf back; void arm_jit_reset(void);
static void hangs(int s) { siglongjmp(back, s); }
static void watch(int ms) { struct itimerval v = {{0, 0}, {ms / 1000, ms % 1000 * 1000}}; setitimer(ITIMER_REAL, &v, NULL); }
static int differs(const Case *c, bool show) {
    static Result a, b; int n = 0, i;
    setup(c); while(opera_arm_core()->USER[15] != CODE + LEN * 4 - 4 && n++ < 1000) opera_arm_execute(); take(&a);
    if(n >= 1000 || opera_arm_overlay()) return 0;
    setup(c); cpu_left = 2000 << 12;
    if((n = sigsetjmp(back, 1))) { if(show) printf("  does not end (signal %d)\n", n); arm_jit_reset(); return 1; }
    watch(300); cpu_run(); watch(0); take(&b);
    if(show) {
        for(i = 0; i < 16; i++) if(a.r[i] != b.r[i]) printf("  r%d: %08x, recompiled %08x (before: %08x)\n", i, a.r[i], b.r[i], c->r[i]);
        if(a.cpsr != b.cpsr) printf("  cpsr: %08x, recompiled %08x (before: %08x)\n", a.cpsr, b.cpsr, c->cpsr);
        for(i = 0; i < DATAN / 4; i++) if(a.data[i] != b.data[i]) printf("  [%06x]: %08x, recompiled %08x\n", DATA + i * 4, a.data[i], b.data[i]);
        for(i = 0; i < 64; i++) if(a.nv[i] != b.nv[i]) printf("  nvram %x: %08x, recompiled %08x\n", i, a.nv[i], b.nv[i]);
    }
    for(i = 0; i < 15; i++) if((a.r[i] & 0xFFFFFF) == 0xDACCE5) return 0;       /* a byte from where no memory is: Opera gives the whole word */
    return memcmp(&a, &b, sizeof a) != 0;
}
void machine_poll(uint64_t until) { }
int picture_late; int picture_left_out(uint32_t base, int x0, int y0, int x1, int y1) { return 0; }
void picture_page(uint32_t page, int from, int whole) { }
int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 2000, first = argc > 2 ? atoi(argv[2]) : 1, i, k, bad = 0; static Case c;
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGALRM, hangs); signal(SIGSEGV, hangs); signal(SIGILL, hangs); signal(SIGBUS, hangs);
    opera_mem_init(DRAM_VRAM_STOCK); opera_arm_init(); opera_madam_init(); opera_clio_init(1);
    { uint32_t v = 0; opera_arm_io(0x100, &v, true, false); }
    if(opera_arm_overlay()) { printf("overlay\n"); return 2; }
    for(i = first; i < first + n && bad < 6; i++) {
        rs = i * 2654435761u | 1; for(k = 0; k < 5; k++) rnd();
        if(getenv("VERBOSE")) printf("%d\n", i);
        make(&c); if(!differs(&c, false)) continue;
        /* from 3 to 4 MB there is memory in the port and nothing in a 3DO: make it look like nothing and try again */
        for(k = 0x300000; k < 0x400000; k += 4) *(uint32_t *)(DRAM + k) = 0xBADACCE5;
        if(!differs(&c, false)) continue;
        for(k = 0; k < LEN - 1; k++) { uint32_t was = c.prog[k]; c.prog[k] = 0xE1A00000; if(!differs(&c, false)) c.prog[k] = was; }
        printf("seed %d\n", i); for(k = 0; k < LEN - 1; k++) if(c.prog[k] != 0xE1A00000) printf("  %06x: %08x\n", CODE + k * 4, c.prog[k]);
        for(k = 0; k < 15; k++) printf(" r%d=%x", k, c.r[k]); printf("\n");
        differs(&c, true); bad++;
    }
    printf("%d programs, %d differ\n", i - first, bad);
    return bad != 0;
}
