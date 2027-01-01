/* The ARM60 as a recompiler for the SH-4.
 *
 * Registers of the SH-4 while translated code runs:
 *   r0-r3    free                     r11  start of the 3DO's RAM
 *   r4-r7    ARM r0-r3                r12  0xFFC00003: a word address with one of these bits set is not plain RAM
 *   r8       ARM r4                   r13  cycles left (whole)
 *   r9, r10  ARM r12, r13             r14  the ARM's state (arm_core_t), the other registers are read from there
 *   gbr      struct jit below
 *
 * A block starts anywhere, goes on behind branches that may not be taken and ends at a jump, or at the end of a page of
 * 1 KB. Pages with translated code are marked in the codemap; whoever writes there throws the page's blocks away.
 *
 * Flags: what a compare had as operands is remembered at translation time and turned into one SH-4 compare where a
 * condition asks. Only flags somebody may still ask for at the end of a block are computed and stored. */
#include "machine.h"
#include "opera_arm.h"
#include "opera_arm_core.h"
#include "opera_mem.h"
#include "sh4emit.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gpu.h"

arm_core_t *opera_arm_core(void);
int opera_arm_overlay(void), opera_arm_io(uint32_t addr, uint32_t *val, bool store, bool byte);
void opera_arm_fiq_check(void);

enum { J_NZ = 0, J_C = 4, J_V = 8, J_SLOT = 12, J_IO = 32, J_FALLBACK = 36, J_IND = 40, J_LINK = 44, J_GBR = 48, J_PR = 52, J_LEAVE = 56, J_HASH = 60, J_CYC = 64, J_EXIT = 68, J_N = 72, J_FIQ = 76 };
struct jit {
    uint32_t nz;             /* zero: Z */
    uint32_t c;              /* 0 or 1 */
    uint32_t v;              /* bit 31 */
    uint32_t slot[5];
    void *io, *fallback, *ind, *link;
    uint32_t gbr, pr, leave;
    void *hash;
    int32_t cyc;
    void *exit;
    uint32_t n;              /* bit 31: N. Usually the same as nz, but a program may set N and Z together */
    uint32_t fiq;            /* the mode of the fast interrupt, which has its own r8 to r12 */
} jit __attribute__((aligned(32)));
#define CODE_BYTES (1536 * 1024)
#define CODE_SPARE (16 * 1024)      /* more than the largest block */
#define HASH 4096
#define ROM_PAGES (ROM1_SIZE >> 10)
#define PAGES (3072 + ROM_PAGES)
static struct { uint32_t pc; void *code; } g_hash[HASH] __attribute__((aligned(32)));
typedef struct Link { struct Link *next; uint32_t *slot, stub; } Link;
typedef struct Page { void *code[256]; uint32_t bits[8], soft[8]; Link *links; } Page;     /* soft: words that were written since. They are read, not taken for constants */
#define MAX_PAGES 700
#define MAX_LINKS 24000
static Page *g_page[PAGES], *g_pages; static Link *g_links; static int g_npages, g_nlinks;
static uint16_t *g_code, *g_code_end;
static arm_core_t *g_cpu;
static int32_t g_frac;
uint32_t arm_jit_blocks, arm_jit_flushes, arm_jit_drops;

/* ---- the frame around translated code ---- */
#define STR2(x) #x
#define STR(x) STR2(x)
#define SYM(n) STR(__USER_LABEL_PREFIX__) #n
void arm_jit_enter(void *code, void *dram, arm_core_t *cpu);
void arm_jit_io(void); void arm_jit_fallback(void); void arm_jit_ind(void); void arm_jit_unresolved(void); void arm_jit_exit(void);
asm(".text\n.align 5\n.globl " SYM(arm_jit_enter) "\n" SYM(arm_jit_enter) ":\n"
"  mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n sts.l pr,@-r15\n sts.l macl,@-r15\n"
"  mov.l 9f,r1\n mov.l 8f,r12\n stc gbr,r0\n mov.l r0,@(48,r1)\n ldc r1,gbr\n mov r5,r11\n mov r6,r14\n\n"
"  mov.l @(64,gbr),r0\n mov r4,r1\n mov r0,r13\n"
"  mov.l @(16,r14),r8\n mov.l @(48,r14),r9\n mov.l @(52,r14),r10\n mov.l @r14,r4\n mov.l @(4,r14),r5\n mov.l @(8,r14),r6\n jmp @r1\n mov.l @(12,r14),r7\n"
".align 2\n9: .long " SYM(jit) "\n8: .long 0xFFC00003\n"

/* r0: where the program goes on, r2: which jump this was, to be connected later */
".align 5\n.globl " SYM(arm_jit_unresolved) "\n" SYM(arm_jit_unresolved) ":\n"
"  mov r0,r1\n mov r2,r0\n mov.l r0,@(44,gbr)\n mov r1,r0\n"
/* r0: where the program goes on */
".globl " SYM(arm_jit_exit) "\n" SYM(arm_jit_exit) ":\n"
"  mov.l r0,@(60,r14)\n mov.l r4,@r14\n mov.l r5,@(4,r14)\n mov.l r6,@(8,r14)\n mov.l r7,@(12,r14)\n mov.l r8,@(16,r14)\n mov.l r9,@(48,r14)\n mov.l r10,@(52,r14)\n"
"  mov r13,r0\n mov.l r0,@(64,gbr)\n"
"7: mov.l @(48,gbr),r0\n ldc r0,gbr\n"
"  lds.l @r15+,macl\n lds.l @r15+,pr\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"

/* r0: where the program goes on, perhaps translated already */
".align 5\n.globl " SYM(arm_jit_ind) "\n" SYM(arm_jit_ind) ":\n"
"  cmp/pl r13\n bf 1f\n mov r0,r1\n mov.w 6f,r2\n shll r1\n and r2,r1\n mov r0,r3\n mov.l @(60,gbr),r0\n add r0,r1\n mov.l @r1,r2\n cmp/eq r3,r2\n bf 2f\n mov.l @(4,r1),r1\n jmp @r1\n nop\n"
"2: mov r3,r0\n1: bra " SYM(arm_jit_exit) "\n nop\n6: .word 0x7FF8\n"

/* r1: address, r3: value to store; behind the call: address of the instruction, bit 0: store, bit 1: byte. r0: value */
".align 5\n.globl " SYM(arm_jit_io) "\n" SYM(arm_jit_io) ":\n"
"  sts pr,r2\n mov.l @r2+,r0\n mov.l r4,@r14\n mov.l r5,@(4,r14)\n mov.l r6,@(8,r14)\n mov.l r7,@(12,r14)\n mov.l r8,@(16,r14)\n mov.l r9,@(48,r14)\n mov.l r10,@(52,r14)\n"
"  mov r0,r6\n mov r2,r0\n mov.l r0,@(52,gbr)\n mov r13,r0\n mov.l r0,@(64,gbr)\n mov.l @(48,gbr),r0\n ldc r0,gbr\n mov.l 5f,r0\n mov r1,r4\n jsr @r0\n mov r3,r5\n"
"  mov.l 9f,r1\n ldc r1,gbr\n mov.l @(56,r1),r2\n tst r2,r2\n bf 7b\n mov.l @(52,r1),r2\n lds r2,pr\n mov.l @(56,r1),r2\n mov.l @(60,r1),r3\n"
"  mov.l @r14,r4\n mov.l @(4,r14),r5\n mov.l @(8,r14),r6\n mov.l @(12,r14),r7\n add #64,r1\n rts\n mov.l @r1,r13\n"
".align 2\n5: .long " SYM(arm_jit_c_io) "\n9: .long " SYM(jit) "\n"

/* one instruction for the interpreter; behind the call: its address */
".align 5\n.globl " SYM(arm_jit_fallback) "\n" SYM(arm_jit_fallback) ":\n"
"  sts pr,r2\n mov.l @r2+,r0\n mov.l r4,@r14\n mov.l r5,@(4,r14)\n mov.l r6,@(8,r14)\n mov.l r7,@(12,r14)\n mov.l r8,@(16,r14)\n mov.l r9,@(48,r14)\n mov.l r10,@(52,r14)\n"
"  mov.l r0,@(60,r14)\n mov r2,r0\n mov.l r0,@(52,gbr)\n mov r13,r0\n mov.l r0,@(64,gbr)\n mov.l @(48,gbr),r0\n ldc r0,gbr\n mov.l 5f,r0\n jsr @r0\n nop\n"
"  mov.l 9f,r1\n ldc r1,gbr\n mov.l @(56,r1),r2\n tst r2,r2\n bf 7b\n mov.l @(52,r1),r2\n lds r2,pr\n"
"  mov.l @r14,r4\n mov.l @(4,r14),r5\n mov.l @(8,r14),r6\n mov.l @(12,r14),r7\n mov.l @(16,r14),r8\n mov.l @(48,r14),r9\n mov.l @(52,r14),r10\n add #64,r1\n rts\n mov.l @r1,r13\n"
".align 2\n5: .long " SYM(arm_jit_c_fallback) "\n9: .long " SYM(jit) "\n");

static void flags_out(void) {
    g_cpu->CPSR = (g_cpu->CPSR & 0x0FFFFFFF) | (jit.n & 0x80000000) | (jit.nz ? 0 : 0x40000000) | (jit.c & 1) << 29 | (jit.v & 0x80000000) >> 3;
}
static void flags_in(void) {
    uint32_t p = g_cpu->CPSR;
    jit.nz = ~p & 0x40000000; jit.n = p; jit.c = p >> 29 & 1; jit.v = p << 3; jit.fiq = (p & 0x1F) == 0x11;
}
static void page_drop(int p);
void machine_code_written(uint32_t at, uint32_t bytes) {
    for(uint32_t p = at >> 10; p <= (at + bytes - 1) >> 10 && p < 3072; p++) if(g_page[p]) page_drop(p);
#ifdef _arch_dreamcast
    gpu_reads(at, bytes);
#endif
}
#ifdef _arch_dreamcast
/* Stores there are told to gpu.c: bit 1 of the codemap, beside bit 0 for translated code. */
static uint8_t g_watch[3072];
void machine_watch(uint32_t at, uint32_t bytes, int on) {
    for(uint32_t p = at >> 10; p <= (at + bytes - 1) >> 10 && p < 3072; p++) { g_watch[p] = on ? 2 : 0; if(g_cpu) g_cpu->codemap[p] = (g_cpu->codemap[p] & 1) | g_watch[p]; }
}
#endif
/* A word in a page with translated code was written. */
static void written(uint32_t addr) {
    uint32_t p = addr >> 10, w = addr >> 2 & 255; Page *g = p < 3072 ? g_page[p] : NULL;
#ifdef _arch_dreamcast
    if(p < 3072 && g_watch[p]) gpu_written(addr);
#endif
    if(g && g->bits[w >> 5] >> (w & 31) & 1) { page_drop(p); g->soft[w >> 5] |= 1u << (w & 31); }
}
uint32_t arm_jit_c_io(uint32_t addr, uint32_t val, uint32_t info) __attribute__((used));
uint32_t arm_jit_c_io(uint32_t addr, uint32_t val, uint32_t info) {
    if(info >> 31) { for(; val--; addr += 4) written(addr); return 0; } /* several words, stored already */
    if(addr < RAM_SIZE) {
        if(!(info & 1)) { val = info & 2 ? opera_mem_read8(addr) : opera_mem_read32(addr & ~3); if(!(info & 2) && addr & 3) val = val >> (addr & 3) * 8 | val << (32 - (addr & 3) * 8); return val; }
        if(info & 2) opera_mem_write8(addr, val); else opera_mem_write32(addr & ~3, val);
        written(addr); return val;
    }
    cpu_left = jit.cyc << 12 | g_frac;
    g_cpu->USER[15] = (info & ~3) + 4;
    flags_out();
    if(opera_arm_io(addr, &val, info & 1, info >> 1 & 1)) { flags_in(); jit.leave = 1; }
    jit.cyc = cpu_left >> 12; g_frac = cpu_left & 4095;
    return val;
}
int opera_clio_fiq_needed(void);
int opera_arm_status_move(uint32_t op);
void arm_jit_c_fallback(void) __attribute__((used));
void arm_jit_c_fallback(void) {
    uint32_t pc = g_cpu->USER[15], op;
    flags_out();
    if(pc < RAM_SIZE && !opera_clio_fiq_needed() && opera_arm_status_move(opera_mem_read32(pc))) { flags_in(); jit.cyc--; return; }
    cpu_left = jit.cyc << 12 | g_frac;
    cpu_left -= opera_arm_execute();
    if(pc < RAM_SIZE) { /* a store among them? */
        op = opera_mem_read32(pc);
        if((op & 0x0E100000) == 0x08000000 || (op & 0x0C100000) == 0x04000000 || (op & 0x0FB00FF0) == 0x01000090) {
            uint32_t a = g_cpu->USER[op >> 16 & 15];
            for(uint32_t p = (a - 64) >> 10; p <= (a + 64) >> 10 && p < 3072; p++) if(g_page[p]) page_drop(p);
        }
    }
    flags_in();
    jit.cyc = cpu_left >> 12; g_frac = cpu_left & 4095;
    if(g_cpu->USER[15] != pc + 4) jit.leave = 1;
}

/* ---- translation ---- */
enum { D_NONE, D_REG, D_IMM, D_SLOT };
typedef struct { uint8_t type, n; uint32_t v; } Desc;
enum { SLOT_A, SLOT_B, SLOT_R, SLOT_T1, SLOT_T2 };
enum { F_N = 1, F_Z = 2, F_C = 4, F_V = 8 };
enum { K_MEM, K_CMP, K_RES, K_TST };
static struct { uint8_t nz, c, v, same; Desc a, b, r, t1, t2; } fl;
typedef struct { uint32_t op; uint8_t uses, defs, live, kind; } Ins;
enum { I_ALU, I_LDR, I_STR, I_LDM, I_STM, I_B, I_MUL, I_FALL, I_FLAGS, I_IDLE };
static const signed char host[16] = {4, 5, 6, 7, 8, -1, -1, -1, -1, -1, -1, -1, 9, 10, -1, -1};
static const uint8_t cond_uses[16] = {F_Z, F_Z, F_C, F_C, F_N, F_N, F_V, F_V, F_C|F_Z, F_C|F_Z, F_N|F_V, F_N|F_V, F_N|F_V|F_Z, F_N|F_V|F_Z, 0, 0};

/* Things that have to be written near by: constants, and the way for addresses that are not RAM. */
enum { P_SLOW, P_EXIT, P_HEAD };
static struct { uint16_t *at, *to; uint32_t v; bool slot; } lit[256]; static int nlit;
static struct Pend { uint8_t kind, reg; uint16_t *br, *br2, *back; uint32_t info; void *state; } pend[64]; static int npend;
static struct { uint8_t b[sizeof fl]; } states[64];
static uint16_t *first_near, *first_lit;
static uint32_t cur_pc, cyc_done; static uint8_t cur_survive;

static void near(void) { if(!first_near) first_near = sh_at; }
static void literal(uint32_t v, int n) {
    if(!first_lit) first_lit = sh_at;
    lit[nlit].at = sh_at; lit[nlit].slot = false; lit[nlit++].v = v; sh_op(0xD000 | n << 8);
}
static void constant(uint32_t v, int n) {
    int32_t s = v;
    if(s >= -128 && s < 128) { sh_movi(s, n); return; }
    { int z = __builtin_ctz(v), k = s >> z; if(k >= -128 && k < 128 && (z == 1 || z == 2 || z == 8 || z == 16)) { sh_movi(k, n); sh_shift(n, z, n); return; } }
    if(v < 256) { sh_movi(v, n); sh_extub(n, n); return; }
    literal(v, n);
}
static int src(int n, int tmp, uint32_t pcval) {
    if(n == 15) { constant(pcval, tmp); return tmp; }
    if(host[n] >= 0) return host[n];
    sh_ldld(n * 4, 14, tmp); return tmp;
}
static int dst(int n, int tmp) { return n < 15 && host[n] >= 0 ? host[n] : tmp; }
static void done(int n, int reg) { if(n < 15 && host[n] < 0) sh_stld(reg, n * 4, 14); }
static int desc_load(Desc d, int tmp) {
    switch(d.type) {
    case D_REG: return src(d.n, tmp, 0);
    case D_IMM: constant(d.v, tmp); return tmp;
    case D_SLOT: { if(tmp) sh_op(0x6003 | 3 << 8 | 0 << 4); /* mov r0,r3: keep r0 */ sh_ldlg(J_SLOT + d.n * 4); if(tmp) { sh_mov(0, tmp); if(tmp != 3) sh_mov(3, 0); } return tmp; }
    }
    return tmp;
}
static Desc D_reg(int n) { Desc d = {D_REG, n, 0}; return d; }
static Desc D_imm(uint32_t v) { Desc d = {D_IMM, 0, v}; return d; }
static Desc D_slot(int s, int reg) { Desc d = {D_SLOT, s, 0}; if(reg) sh_mov(reg, 0); sh_stlg(J_SLOT + s * 4); return d; }

/* Stores the flags in `need` as jit.nz, c, v. Uses r0-r3. */
static void flags_store(int need, bool commit) {
    if(need & (F_N | F_Z) && fl.nz != K_MEM) {
        if(fl.nz == K_RES) { int r = desc_load(fl.r, 0); if(r) sh_mov(r, 0); }
        else {
            Desc x = fl.nz == K_CMP ? fl.a : fl.t1, y = fl.nz == K_CMP ? fl.b : fl.t2;
            int r = desc_load(x, 1); if(r != 1) sh_mov(r, 1);
            if(fl.nz == K_CMP && y.type == D_IMM && (int32_t)-y.v >= -128 && (int32_t)-y.v < 128) { if(y.v) sh_addi(-y.v, 1); }
            else { r = desc_load(y, 2); if(fl.nz == K_CMP) sh_sub(r, 1); else sh_and(r, 1); }
            sh_mov(1, 0);
        }
        if(need & F_Z) sh_stlg(J_NZ);
        if(need & F_N) sh_stlg(J_N);
        if(commit) fl.nz = K_MEM;
    }
    if(need & F_C && fl.c != K_MEM) {
        int b = desc_load(fl.b, 2), a = desc_load(fl.a, 1); sh_cmphs(b, a); sh_movt(0); sh_stlg(J_C); if(commit) fl.c = K_MEM;
    }
    if(need & F_V && fl.v != K_MEM) {
        int b = desc_load(fl.b, 2), a = desc_load(fl.a, 1);
        sh_mov(a, 0); sh_sub(b, 0); sh_xor(a, 0); if(b != 2) sh_mov(b, 2); sh_xor(a, 2); sh_and(2, 0); sh_stlg(J_V); if(commit) fl.v = K_MEM;
    }
}
/* ARM register n gets a new value: whatever remembers it takes a copy. */
static void before_write(int n) {
    int s = cur_survive;
    if(n == 15) return;
#define KEEP(cond, d, slot) if((cond) && fl.d.type == D_REG && fl.d.n == n) { int r = src(n, 0, 0); fl.d = D_slot(slot, r); }
    { bool cmp = (s & (F_N | F_Z) && (fl.nz == K_CMP || (fl.nz == K_RES && fl.same))) || (s & F_C && fl.c == K_CMP) || (s & F_V && fl.v == K_CMP);
      if(cmp && fl.nz == K_RES && fl.same && !(s & (F_C | F_V))) cmp = false;
      KEEP(cmp, a, SLOT_A) KEEP(cmp, b, SLOT_B) }
    KEEP(s & (F_N | F_Z) && fl.nz == K_RES, r, SLOT_R)
    KEEP(s & (F_N | F_Z) && fl.nz == K_TST, t1, SLOT_T1) KEEP(s & (F_N | F_Z) && fl.nz == K_TST, t2, SLOT_T2)
}
/* Emits the test. Returns 1 if the condition holds with T set, 0 if with T clear. */
static int condition(int c) {
    bool imm0 = fl.b.type == D_IMM && !fl.b.v, same = fl.nz == K_CMP || (fl.nz == K_RES && fl.same); int a, b, inv = c & 1;
    switch(c >> 1) {
    case 0:
        if(fl.nz == K_CMP) {
            a = desc_load(fl.a, 1);
            if(imm0) sh_tst(a, a);
            else if(fl.b.type == D_IMM && (int32_t)fl.b.v >= -128 && (int32_t)fl.b.v < 128) { sh_mov(a, 0); sh_cmpeqi(fl.b.v); }
            else { b = desc_load(fl.b, 2); sh_cmpeq(b, a); }
        } else if(fl.nz == K_TST) {
            a = desc_load(fl.t1, 1);
            if(fl.t2.type == D_IMM && fl.t2.v < 256) { sh_mov(a, 0); sh_tsti(fl.t2.v); } else { b = desc_load(fl.t2, 2); sh_tst(b, a); }
        } else if(fl.nz == K_RES) { a = desc_load(fl.r, 0); sh_tst(a, a); }
        else { sh_ldlg(J_NZ); sh_tst(0, 0); }
        return !inv;
    case 1:
        if(fl.c == K_CMP) { if(imm0) { sh_sett(); return !inv; } a = desc_load(fl.a, 1); b = desc_load(fl.b, 2); sh_cmphs(b, a); return !inv; }
        sh_ldlg(J_C); sh_tst(0, 0); return inv;
    case 2:
        if(fl.nz == K_RES) { a = desc_load(fl.r, 0); sh_cmppz(a); return inv; }
        if(fl.nz == K_CMP && imm0) { a = desc_load(fl.a, 1); sh_cmppz(a); return inv; }
        flags_store(F_N | F_Z, true); sh_ldlg(J_N); sh_cmppz(0); return inv;
    case 3: flags_store(F_V, true); sh_ldlg(J_V); sh_cmppz(0); return inv;
    case 4:
        if(fl.c == K_CMP && same) { a = desc_load(fl.a, 1); b = desc_load(fl.b, 2); sh_cmphi(b, a); return !inv; }
        flags_store(F_N | F_Z | F_C, true); sh_ldlg(J_NZ); sh_mov(0, 1); sh_ldlg(J_C); sh_neg(0, 0); sh_tst(1, 0); return inv;
    case 5:
        if(fl.v == K_CMP && same) { a = desc_load(fl.a, 1); if(imm0) sh_cmppz(a); else { b = desc_load(fl.b, 2); sh_cmpge(b, a); } return !inv; }
        flags_store(F_N | F_Z | F_V, true); sh_ldlg(J_V); sh_mov(0, 1); sh_ldlg(J_N); sh_xor(1, 0); sh_cmppz(0); return !inv;
    case 6:
        if(fl.v == K_CMP && same) { a = desc_load(fl.a, 1); if(imm0) sh_cmppl(a); else { b = desc_load(fl.b, 2); sh_cmpgt(b, a); } return !inv; }
        flags_store(F_N | F_Z | F_V, true); sh_ldlg(J_V); sh_mov(0, 1); sh_ldlg(J_N); sh_xor(0, 1); sh_ldlg(J_NZ); sh_tst(0, 0); sh_movt(0); sh_shll(1); sh_movt(1); sh_or(1, 0); sh_tst(0, 0); return !inv;
    }
    return 1;
}

static void leave_to(uint32_t pc, int cycles) { /* static jump */
    if(!first_lit) first_lit = sh_at;
    lit[nlit].at = sh_at; lit[nlit].slot = true; lit[nlit++].v = pc; sh_op(0xD000 | 1 << 8);
    while(cycles > 127) { sh_addi(-127, 13); cycles -= 127; }
    sh_jmp(1); sh_addi(-cycles, 13);
}
/* Writes constants and slow ways here. `over`: the code goes on behind them. */
static void dump(bool over) {
    uint16_t *skip = NULL; int i, k;
    if(!npend && !nlit) return;
    if(over) { skip = sh_bra(); sh_nop(); }
    for(i = 0; i < npend; i++) {
        struct Pend *p = &pend[i];
        sh_mend(p->br, sh_at);
        if(p->kind == P_SLOW) {
            if(p->info & 1) { if(p->reg != 3) sh_mov(p->reg, 3); }
            sh_mov(0, 1);
            if(p->br2) sh_mend(p->br2, sh_at); /* a store into a page with code, address in r1, stored already: once more does no harm */
            if(p->br2 && p->info & 1 && p->reg != 3) sh_mov(p->reg, 3);
            sh_ldlg(J_IO);
            if((uintptr_t)sh_at & 2) sh_nop();
            sh_jsr(0); sh_nop();
            *(uint32_t *)sh_at = p->info; sh_at += 2;
            uint16_t *b = sh_bra(); sh_mend(b, p->back);
            if(p->info & 1 || p->reg == 0) sh_nop(); else sh_mov(0, p->reg);
        } else if(p->kind == P_HEAD) { constant(p->info, 0); literal((uintptr_t)arm_jit_exit, 1); sh_jmp(1); sh_nop(); }
        else {
            typeof(fl) keep; memcpy(&keep, &fl, sizeof fl); memcpy(&fl, p->state, sizeof fl);
            flags_store(p->info >> 24 & 15, false);
            memcpy(&fl, &keep, sizeof fl);
            leave_to((uintptr_t)p->back, p->info & 0xFFFFFF);
        }
    }
    npend = 0;
    if((uintptr_t)sh_at & 2) sh_nop();
    for(k = 0; k < 2; k++) for(i = 0; i < nlit; i++) if(lit[i].slot == k) {
        uint32_t v = lit[i].v; uint16_t *at = lit[i].at; int d, m;
        lit[i].to = sh_at;
        if(!k) {
            for(m = 0; m < i; m++) if(!lit[m].slot && lit[m].v == v) break;
            if(m < i && (uintptr_t)lit[m].to >= ((uintptr_t)at & ~3) + 4) lit[i].to = lit[m].to;
            else { *(uint32_t *)sh_at = v; sh_at += 2; }
        } else {
            /* where the jump goes: at first to the lines behind it, which ask for the block: r0 = pc, r2 = this place */
            uint32_t *slot = (uint32_t *)sh_at; sh_at += 2; *slot = (uintptr_t)sh_at;
            sh_op(0xD000 | 2); sh_op(0xD200 | 3); sh_op(0xD100 | 3); sh_jmp(1); sh_nop(); sh_nop();
            *(uint32_t *)sh_at = v; sh_at += 2; *(uint32_t *)sh_at = (uintptr_t)slot; sh_at += 2; *(uint32_t *)sh_at = (uintptr_t)arm_jit_unresolved; sh_at += 2;
        }
        d = (int)((uintptr_t)lit[i].to - (((uintptr_t)at & ~3) + 4)) >> 2;
        if(d < 0 || d > 255) { printf("arm_jit: constant too far (%d)\n", d); abort(); }
        *at |= d;
    }
    nlit = 0; first_near = first_lit = NULL;
    if(skip) sh_mend(skip, sh_at);
}

/* The second operand. Returns the register (tmp or the ARM register itself), or -1 with *imm. */
static int operand2(uint32_t op, int tmp, uint32_t *imm, bool carry, uint32_t pc8) {
    if(op >> 25 & 1) {
        int rot = op >> 7 & 30; uint32_t v = op & 255;
        *imm = rot ? v >> rot | v << (32 - rot) : v;
        if(carry && rot) { sh_movi(*imm >> 31, 0); sh_stlg(J_C); fl.c = K_MEM; }
        return -1;
    }
    int type = op >> 5 & 3, n = op >> 7 & 31, rm = op & 15, r;
    if(op >> 4 & 1) { /* by register; carry never wanted here */
        int rs = src(op >> 8 & 15, 0, pc8 + 4), x;
        sh_extub(rs, 3); /* amount */
        x = src(rm, tmp, pc8 + 4); if(x != tmp) sh_mov(x, tmp);
        sh_movi(31, 0);
        if(type == 0 || type == 1) {
            sh_cmphi(0, 3); if(type == 1) sh_neg(3, 3);
            sh_shld(3, tmp); uint16_t *b = sh_bf(); sh_movi(0, tmp); sh_mend(b, sh_at);
        } else if(type == 2) { sh_cmphi(0, 3); uint16_t *b = sh_bf(); sh_mov(0, 3); sh_mend(b, sh_at); sh_neg(3, 3); sh_shad(3, tmp); }
        else { sh_and(0, 3); sh_mov(tmp, 0); sh_neg(3, 3); sh_shld(3, 0); /* n = 0: stays */ sh_addi(32, 3); { uint16_t *b; sh_movi(32, 2 == tmp ? 1 : 2); sh_cmpeq(2 == tmp ? 1 : 2, 3); b = sh_bt(); sh_shld(3, tmp); sh_or(0, tmp); sh_mend(b, sh_at); } }
        return tmp;
    }
    if(!n && type == 0) return src(rm, tmp, pc8);
    if(!n && type == 3) flags_store(F_C, true);
    r = src(rm, tmp, pc8);
    if(!n && type == 3) { /* one place to the right through carry */
        if(r != tmp) sh_mov(r, tmp);
        sh_ldlg(J_C); if(carry) sh_mov(tmp, 3);
        sh_shlr(0); sh_rotcr(tmp);
        if(carry) { sh_mov(3, 0); sh_andi(1); sh_stlg(J_C); }
        return tmp;
    }
    if(!n) n = 32;
    if(carry) { sh_mov(r, 0); sh_shift(0, -(type == 0 ? 32 - n : n - 1), 3); sh_andi(1); sh_stlg(J_C); fl.c = K_MEM; }
    if(r != tmp) sh_mov(r, tmp);
    switch(type) {
    case 0: sh_shift(tmp, n, 3); break;
    case 1: sh_shift(tmp, -n, 3); break;
    case 2: sh_shiftar(tmp, n, 3); break;
    case 3:
        if(n == 16) sh_swapw(tmp, tmp);
        else if(n <= 4) while(n--) sh_rotr(tmp);
        else if(n >= 28) while(n++ < 32) sh_rotl(tmp);
        else { sh_mov(tmp, 0); sh_shift(tmp, -n, 3); sh_shift(0, 32 - n, 3); sh_or(0, tmp); }
        break;
    }
    return tmp;
}
static void jump_indirect(int reg, int cycles) { /* uses the constant pool of gbr */
    if(reg != 1) sh_mov(reg, 1);
    sh_ldlg(J_IND); sh_mov(0, 2); sh_addi(-cycles, 13); sh_jmp(2); sh_mov(1, 0);
}
static void fallback(uint32_t pc) {
    sh_ldlg(J_FALLBACK);
    if((uintptr_t)sh_at & 2) sh_nop();
    sh_jsr(0); sh_nop(); *(uint32_t *)sh_at = pc; sh_at += 2;
}

static uint32_t fetch(uint32_t pc) { return pc < RAM_SIZE ? opera_mem_read32(pc) : *(uint32_t *)&ROM[pc & ROM1_SIZE_MASK]; }
static void classify(Ins *i) {
    uint32_t op = i->op; int c = op >> 28;
    i->uses = cond_uses[c]; i->defs = 0; i->kind = I_FALL;
    switch(op >> 25 & 7) {
    case 0: case 1:
        if((op & 0x0FC000F0) == 0x90) { i->kind = I_MUL; if(op >> 20 & 1) i->defs = F_N | F_Z; if((op >> 16 & 15) == 15) i->kind = I_FALL; break; }
        if((op & 0x02000090) == 0x90) break; /* swap, undefined */
        {
            int o = op >> 21 & 15, s = op >> 20 & 1, rd = op >> 12 & 15; bool logic = o < 2 || o == 8 || o == 9 || o >= 12, byreg = !(op >> 25 & 1) && op >> 4 & 1;
            if(o >= 8 && o <= 11 && !s) break; /* status register */
            if(s && rd == 15) break;           /* return from an exception, or the old way to set the flags */
            i->kind = I_ALU;
            if(o == 5 || o == 6 || o == 7) i->uses |= F_C;
            if(!(op >> 25 & 1) && (op & 0xFF0) == 0x060) i->uses |= F_C;
            if(s) {
                i->defs = F_N | F_Z | (logic ? 0 : F_C | F_V);
                if(logic) { if(op >> 25 & 1 ? op >> 8 & 15 : op & 0xFF0) i->defs |= F_C; if(byreg) { i->defs &= ~F_C; i->uses |= F_C; } }
            }
        }
        break;
    case 2: case 3:
        if(op >> 25 & 1 && op >> 4 & 1) break;            /* undefined */
        if(op >> 21 & 1 && !(op >> 24 & 1) && (op >> 12 & 15) > 12) break;        /* with the registers of user mode; r0 to r12 are the same in all but the fast interrupt, see I_STR */
        if((op >> 16 & 15) == 15 && (op >> 21 & 1 || !(op >> 24 & 1))) break;
        i->kind = op >> 20 & 1 ? I_LDR : I_STR;
        if(op >> 25 & 1 && (op & 0xFF0) == 0x060) i->uses |= F_C;
        break;
    case 4:
        if(op >> 22 & 1 || !(op & 0xFFFF) || (op >> 16 & 15) == 15) break;
        if(op >> 20 & 1) i->kind = I_LDM;
        else if(!(op >> 21 & 1 && op >> (op >> 16 & 15) & 1)) i->kind = I_STM;
        break;
    case 5: i->kind = I_B; break;
    }
    if((op & 0x0FFFFFF0) == 0x0128F000 && (op & 15) != 15) { i->kind = I_FLAGS; i->defs = 15; } /* sets the flags and nothing else */
    if(op == 0xE5101810) i->kind = I_FALL; /* Opera skips this one in a certain state */
    if(c == 15) { i->kind = I_ALU; i->uses = i->defs = 0; } /* never */
    if(i->kind == I_FALL) { i->uses = 15; i->defs = 0; }
    if(c != 14) i->uses |= 0;
}
static bool ends(const Ins *i) {
    uint32_t op = i->op;
    if(op >> 28 != 14) return false;
    if(i->kind == I_B) return true;
    if(i->kind == I_ALU) return (op >> 12 & 15) == 15 && (op >> 23 & 3) != 2;
    if(i->kind == I_LDR) return (op >> 12 & 15) == 15;
    if(i->kind == I_LDM) return op >> 15 & 1;
    if(i->kind == I_FLAGS) return false;
    if(i->kind == I_FALL) return (op >> 24 & 15) == 15 || (op & 0x0DB0F000) == 0x0120F000 || (op >> 12 & 15) == 15 || ((op >> 25 & 7) == 4 && op >> 15 & 1);
    return false;
}
#ifdef ARM_BISECT /* finds the instruction that is translated wrongly: addresses from LO up to HI are left to the interpreter */
static bool valid(uint32_t pc) {
    static uint32_t lo, hi; if(!hi) { hi = strtoul(getenv("HI"), NULL, 16); lo = strtoul(getenv("LO"), NULL, 16); }
    return (pc < RAM_SIZE || (pc & ~ROM1_SIZE_MASK) == 0x03000000) && (pc < lo || pc >= hi);
}
#else
static bool valid(uint32_t pc) { return pc < RAM_SIZE || (pc & ~ROM1_SIZE_MASK) == 0x03000000; }
#endif
/* A new pc on a condition only: where it leads nobody knows, so all flags must be right there. */
static bool may_leave(const Ins *i) {
    const uint32_t op = i->op;
    if(op >> 28 >= 14) return false;
    if(i->kind == I_LDM) return op >> 15 & 1;
    return (i->kind == I_LDR || (i->kind == I_ALU && (op >> 23 & 3) != 2)) && (op >> 12 & 15) == 15;
}
/* Which flags may somebody look at from here on? */
static int live_at(uint32_t pc, int depth) {
    int need = 0, open = 15, n;
    for(n = 0; n < 12; n++, pc += 4) {
        Ins i;
        if(!valid(pc)) return need | open;
        i.op = fetch(pc); classify(&i);
        need |= (may_leave(&i) ? 15 : i.uses) & open;
        if(i.op >> 28 == 14) open &= ~i.defs;
        if(!open) return need;
        if(i.kind == I_B) {
            uint32_t to = pc + 8 + ((int32_t)(i.op << 8) >> 6);
            if(!depth) return need | open;
            if(i.op >> 28 == 14) return need | (live_at(to, depth - 1) & open);
            need |= live_at(to, depth - 1) & open;
        } else if(ends(&i)) return need | open;
    }
    return need | open;
}

#define MAXINS 64
static void *compile(uint32_t pc0) {
    static Ins ins[MAXINS]; int n = 0, k; uint32_t pc = pc0; bool rom = pc0 >= RAM_SIZE; int scyc = rom ? 17 : 1; uint16_t *entry;
    int page = rom ? 3072 + ((pc0 & ROM1_SIZE_MASK) >> 10) : pc0 >> 10; Page *pg = g_page[page];
    if(!pg) {
        pg = g_page[page] = &g_pages[g_npages++]; memset(pg, 0, sizeof *pg);
        if(!rom) g_cpu->codemap[page] |= 1;
    }
    for(;;) {
        Ins *i = &ins[n]; i->op = fetch(pc); classify(i);
        pg->bits[pc >> 7 & 7] |= 1u << (pc >> 2 & 31);
        /* a variable among the code: str rd,[pc,#n]. What this block reads there is no constant */
        if((i->op & 0x0F7F0000) == 0x050F0000) { uint32_t at = pc + 8 + (i->op >> 23 & 1 ? i->op & 0xFFF : -(i->op & 0xFFF)); if(at >> 10 == pc >> 10) pg->soft[at >> 7 & 7] |= 1u << (at >> 2 & 31); }
        n++; pc += 4;
        if(ends(i) || n == MAXINS || !(pc & 1023) || !valid(pc)) break;
    }
    /* the operating system's idle task: 1: ldr r0,[sp]; mov r0,r0,lsl #1; str r0,[sp]; b 1b */
    if(n == 4 && ins[0].op == 0xE59D0000 && ins[1].op == 0xE1A00080 && ins[2].op == 0xE58D0000 && ins[3].op == 0xEAFFFFFB) ins[0].kind = I_IDLE;
    { int live = ends(&ins[n - 1]) ? 15 : live_at(pc, 2);
      for(k = n - 1; k >= 0; k--) {
          Ins *i = &ins[k];
          if(i->kind == I_B) { uint32_t to = pc0 + k * 4 + 8 + ((int32_t)(i->op << 8) >> 6); int t = valid(to) ? live_at(to, 2) : 15; if(i->op >> 28 == 14) live = t; else live |= t; i->defs = t; /* kept for the exit */ i->live = live; live |= i->uses; continue; }
          i->live = live;
          if(i->op >> 28 == 14) live &= ~i->defs;
          live |= may_leave(i) ? 15 : i->uses;
      } }
    /* head */
    while((uintptr_t)sh_at & 31) sh_nop();
    entry = sh_at; memset(&fl, 0, sizeof fl); npend = nlit = 0; first_near = first_lit = NULL;
    sh_cmppl(13); near(); pend[0].kind = P_HEAD; pend[0].br = sh_bf(); pend[0].br2 = NULL; pend[0].info = pc0; npend = 1;
    if(ins[0].kind == I_IDLE) { sh_movi(0, 13); constant(pc0, 0); literal((uintptr_t)arm_jit_exit, 1); sh_jmp(1); sh_nop(); dump(false); goto out; }
    int cyc = 0; pc = pc0;
    for(k = 0; k < n; k++, pc += 4) {
        Ins *i = &ins[k]; uint32_t op = i->op; int c = op >> 28, extra = 0; uint16_t *skip = NULL; bool ended = false;
        int rn = op >> 16 & 15, rd = op >> 12 & 15; uint32_t imm = 0;
        cur_pc = pc;
        if(first_near && (npend > 5 || sh_at - first_near > (i->kind == I_LDM ? may_leave(i) ? 0 : 12 : i->kind == I_STM || i->kind == I_FALL || may_leave(i) ? 12 : 40))) dump(true);
        else if(first_lit && (sh_at - first_lit) * 2 + npend * 60 + nlit * 4 > 560) dump(true);
        if(c == 15) { cyc += scyc; continue; }
        if(i->kind == I_ALU && op >> 20 & 1 && i->live & F_C && (op & 0x02000010) == 0x10 && (0xF303 >> (op >> 21 & 15) & 1)) { i->kind = I_FALL; i->defs = 0; } /* carry out of a shift by register */
        cur_survive = c == 14 ? i->live & ~i->defs : may_leave(i) ? 15 : i->live;
        if(i->kind == I_FALL) {
            flags_store(15, true); if(cyc) { sh_addi(-cyc, 13); cyc = 0; } fallback(pc);
            if(ends(i)) { constant(pc + 4, 0); literal((uintptr_t)arm_jit_exit, 1); sh_jmp(1); sh_nop(); ended = true; }
            goto next;
        }
        if(i->kind == I_B) {
            uint32_t to = pc + 8 + ((int32_t)(op << 8) >> 6);
            if(op >> 24 & 1) { cur_survive = i->live | i->defs; before_write(14); }
            if(c != 14 && !(op >> 24 & 1) && valid(to)) {
                int s = condition(c);
                memcpy(states[npend].b, &fl, sizeof fl); 
                near(); struct Pend *p = &pend[npend]; p->kind = P_EXIT; p->br = s ? sh_bt() : sh_bf(); p->br2 = NULL; p->back = (void *)(uintptr_t)to; p->state = states[npend].b; p->info = (i->defs & 15) << 24 | (cyc + scyc + 4); npend++;
                cyc += scyc; goto next;
            }
            if(c != 14) { flags_store(i->live | i->defs | i->uses, true); int s = condition(c); near(); skip = s ? sh_bf() : sh_bt(); }
            if(op >> 24 & 1) { constant(pc + 4, 0); sh_stld(0, 56, 14); }
            flags_store(i->defs, false);
            if(valid(to)) leave_to(to, cyc + scyc + 4); else { sh_addi(-(cyc + scyc + 4), 13); constant(to, 0); literal((uintptr_t)arm_jit_exit, 1); sh_jmp(1); sh_nop(); }
            cyc += scyc; ended = c == 14; goto next;
        }
        bool logic = false, s = false; int o = op >> 21 & 15;
        if(i->kind == I_ALU) { logic = o < 2 || o == 8 || o == 9 || o >= 12; s = op >> 20 & 1; }
        if(i->kind == I_MUL) s = op >> 20 & 1;
        if(i->kind == I_FLAGS) s = true;
        /* what must be saved before anything is overwritten, on both ways of a condition */
        if(c != 14 && s) flags_store(i->live | i->uses, true);
        if(i->kind == I_ALU && (o < 8 || o > 11)) before_write(rd);
        else if(i->kind == I_MUL) before_write(rn);
        else if(i->kind == I_LDR) { before_write(rd); if(!(op >> 24 & 1) || op >> 21 & 1) before_write(rn); }
        else if(i->kind == I_STR) { if(!(op >> 24 & 1) || op >> 21 & 1) before_write(rn); }
        else if(i->kind == I_LDM || i->kind == I_STM) { if(op >> 21 & 1) before_write(rn); if(i->kind == I_LDM) for(int r = 0; r < 15; r++) if(op >> r & 1) before_write(r); }
        if(i->uses & F_C && (i->kind == I_LDR || i->kind == I_STR || c != 14)) flags_store(F_C, true); /* rotation through carry inside a condition */
        if(c != 14) { int t = condition(c); near(); skip = t ? sh_bf() : sh_bt(); if(may_leave(i)) flags_store(15, false); }
        else if(ends(i)) flags_store(i->live, true);

        switch(i->kind) {
        case I_ALU: {
            int a = -1, b, d; bool carry = s && logic && i->live & F_C && i->defs & F_C; uint32_t pc8 = pc + 8; bool byreg = !(op >> 25 & 1) && op >> 4 & 1;
            if(byreg) extra++;
            if(s && !logic && i->live & (F_C | F_V)) ; /* computed below */
            if(o == 5 || o == 6 || o == 7) flags_store(F_C, true);
            bool plain = o >= 8 && o <= 10 && !(op >> 25 & 1) && !(op & 0xFF0) && (op & 15) != 15;
            b = plain ? 0 : operand2(op, 1, &imm, carry, pc8);
            if(o != 13 && o != 15 && !(o >= 8 && o <= 10)) a = src(rn, 2, byreg ? pc8 + 4 : pc8);
            if(o >= 8 && o <= 11) {
                Desc da = rn == 15 ? D_imm(byreg ? pc8 + 4 : pc8) : D_reg(rn), db = b < 0 ? D_imm(imm) : plain || (o == 11 && !(op & 0xFF0) && (op & 15) != 15) ? D_reg(op & 15) : D_slot(o < 10 ? SLOT_T2 : SLOT_B, b);
                switch(o) {
                case 8: fl.nz = K_TST; fl.t1 = da; fl.t2 = db; break;
                case 9:
                    if(db.type == D_IMM && !db.v) { fl.nz = K_RES; fl.r = da; fl.same = 0; }
                    else if(!(i->live & F_N) && !(fl.c == K_CMP && i->live & F_C) && !(fl.v == K_CMP && i->live & F_V)) { fl.nz = K_CMP; fl.a = da; fl.b = db; fl.c = fl.v = K_MEM; }
                    else { int r = desc_load(db, 1); if(r != 1) sh_mov(r, 1); r = desc_load(da, 2); sh_xor(r, 1); fl.r = D_slot(SLOT_R, 1); fl.nz = K_RES; fl.same = 0; }
                    break;
                case 10: fl.nz = fl.c = fl.v = K_CMP; fl.a = da; fl.b = db; break;
                case 11: {
                    if(b < 0) { constant(imm, 1); b = 1; }
                    sh_mov(b, 3); sh_add(a, 3); /* result in r3 */
                    if(i->live & F_C) { sh_cmphi(3, b); sh_movt(0); sh_stlg(J_C); }
                    if(i->live & F_V) { sh_mov(3, 0); sh_xor(a, 0); if(b != 1) sh_mov(b, 1); sh_xor(3, 1); sh_and(1, 0); sh_stlg(J_V); }
                    fl.r = D_slot(SLOT_R, 3); fl.nz = K_RES; fl.same = 0; fl.c = fl.v = K_MEM; break; }
                }
                break;
            }
            d = dst(rd, 3);
            int cv = s && !logic ? i->live & (F_C | F_V) : 0;
            bool cmp = false; Desc da, db;
            if(cv && (o == 2 || o == 3)) { /* remember the operands instead */
                cmp = true;
                da = rn == rd || rn == 15 ? D_slot(o == 2 ? SLOT_A : SLOT_B, a) : D_reg(rn);
                db = b < 0 ? D_imm(imm) : (op & 0xFF0) == 0 && (op & 15) != 15 && (op & 15) != rd ? D_reg(op & 15) : D_slot(o == 2 ? SLOT_B : SLOT_A, b);
                if(o == 3) { Desc x = da; da = db; db = x; }
                cv = 0;
            }
            if(cv || o == 5 || o == 6 || o == 7) { /* with carry in, or flags out of an addition */
                if(b < 0) { constant(imm, 1); b = 1; }
                /* r3 = a op b with a in r3, b in x */
                int x = b, y = a; if(o == 7) { x = a; y = b; }
                if(o == 5 || o == 6 || o == 7) { sh_ldlg(J_C); if(o != 5) sh_xori(1); sh_shlr(0); } else sh_clrt();
                sh_mov(y, 0);
                if(o == 4 || o == 5) sh_addc(x, 0); else sh_subc(x, 0);
                if(cv & F_V) { /* r0 result */
                    sh_mov(0, 3); if(cv & F_C) { sh_movt(0); if(o != 5 && o != 4) sh_xori(1); sh_stlg(J_C); }
                    sh_mov(3, 0); sh_xor(y, 0);                                      /* y ^ result */
                    if(y == 1) sh_xor(x, 1); else { if(x != 1) sh_mov(x, 1); sh_xor(o == 4 || o == 5 ? 3 : y, 1); } /* x ^ result, or x ^ y */
                    sh_and(1, 0); sh_stlg(J_V);
                    if(d != 3) sh_mov(3, d);
                } else {
                    if(cv & F_C) { sh_mov(0, 3); sh_movt(0); if(o != 5 && o != 4) sh_xori(1); sh_stlg(J_C); if(d != 3) sh_mov(3, d); }
                    else sh_mov(0, d);
                }
                if(s) { fl.nz = K_RES; fl.same = 0; fl.c = fl.v = K_MEM; }
            } else {
                switch(o) {
                case 13: if(b < 0) constant(imm, d); else if(b != d) sh_mov(b, d); break;
                case 15: if(b < 0) constant(~imm, d); else sh_not(b, d); break;
                case 2: case 4:
                    if(b < 0) {
                        int32_t v = o == 2 ? -imm : imm;
                        if(v >= -256 && v < 255) { if(a != d) sh_mov(a, d); while(v) { int q = v > 127 ? 127 : v < -128 ? -128 : v; sh_addi(q, d); v -= q; } }
                        else if(a != d) { constant(v, d); sh_add(a, d); } else { constant(v, 1); sh_add(1, d); }
                    } else if(o == 4) { if(b == d) sh_add(a, d); else { if(a != d) sh_mov(a, d); sh_add(b, d); } }
                    else if(b == d && a != d) { sh_neg(d, d); sh_add(a, d); }
                    else { if(a != d) sh_mov(a, d); sh_sub(b, d); }
                    break;
                case 3:
                    if(b < 0) { if((int32_t)imm >= -128 && (int32_t)imm < 128) { sh_neg(a, d); if(imm) sh_addi(imm, d); } else { constant(imm, 0); sh_sub(a, 0); sh_mov(0, d); } }
                    else if(a == d && b != d) { sh_neg(d, d); sh_add(b, d); }
                    else { if(b != d) sh_mov(b, d); sh_sub(a, d); }
                    break;
                default: { /* and eor orr bic */
                    if(b < 0) {
                        uint32_t v = o == 14 ? ~imm : imm; int q = o == 14 ? 0 : o;
                        if(q == 0 && (v == 0xFF || v == 0xFFFF)) { if(v == 0xFF) sh_extub(a, d); else sh_extuw(a, d); break; }
                        if(v < 256) { sh_mov(a, 0); if(q == 0) sh_andi(v); else if(q == 1) sh_xori(v); else sh_ori(v); sh_mov(0, d); break; }
                        if(a != d) { constant(v, d); b = a; } else { constant(v, 1); b = 1; }
                        if(q == 0) sh_and(b, d); else if(q == 1) sh_xor(b, d); else sh_or(b, d);
                        break;
                    }
                    if(o == 14) { if(b != 1) { sh_not(b, 1); b = 1; } else sh_not(1, 1); }
                    if(b == d) b = a; else if(a != d) sh_mov(a, d);
                    if(o == 0 || o == 14) sh_and(b, d); else if(o == 1) sh_xor(b, d); else sh_or(b, d);
                } }
                if(s) { fl.nz = K_RES; fl.same = cmp; if(cmp) { fl.a = da; fl.b = db; fl.c = fl.v = K_CMP; } else if(!logic) fl.c = fl.v = K_MEM; }
            }
            if(rd == 15) { jump_indirect(d, cyc + scyc + extra + 4); ended = c == 14; }
            else { done(rd, d); if(s) fl.r = D_reg(rd); }
            break; }
        case I_FLAGS: {
            int rm = src(op & 15, 1, 0);
            if(i->live & F_N) { sh_mov(rm, 0); sh_stlg(J_N); }
            if(i->live & F_Z) { sh_mov(rm, 0); sh_shll(0); sh_shll(0); sh_movt(0); sh_xori(1); sh_stlg(J_NZ); }
            if(i->live & F_V) { sh_mov(rm, 0); sh_shll2(0); sh_shll(0); sh_stlg(J_V); }
            if(i->live & F_C) { sh_mov(rm, 0); sh_shll2(0); sh_shll(0); sh_movt(0); sh_stlg(J_C); }
            memset(&fl, 0, sizeof fl);
            break; }
        case I_MUL: {
            int rs = src(op >> 8 & 15, 1, 0), rm = src(op & 15, 2, 0), d = dst(rn, 3);
            if(rn == (op & 15)) { /* the ARM60 forgets the factor */
                if(op >> 21 & 1) { int a = src(rd, 1, pc + 12); if(a != d) sh_mov(a, d); } else sh_movi(0, d);
            } else {
                sh_mull(rs, rm);
                if(op >> 21 & 1) { int a = src(rd, 1, pc + 12); sh_stsmacl(0); sh_add(a, 0); sh_mov(0, d); } else sh_stsmacl(d);
            }
            done(rn, d); if(s) { fl.nz = K_RES; fl.same = 0; fl.r = D_reg(rn); }
            extra = 6; break; }
        case I_LDR: case I_STR: {
            bool load = i->kind == I_LDR, byte = op >> 22 & 1, pre = op >> 24 & 1, up = op >> 23 & 1, wb = !pre || op >> 21 & 1; int b = -1, a, d, back_imm = 0; uint16_t *br, *br2 = NULL, *own = NULL;
            if(!pre && op >> 21 & 1 && rd > 7) {
                uint16_t *ok; sh_ldlg(J_FIQ); sh_tst(0, 0); ok = sh_bt(); if(cyc) sh_addi(-cyc, 13);
                flags_store(i->live | i->uses, false); fallback(pc); sh_addi(cyc + scyc + (load ? 4 : 5), 13);      /* the interpreter has counted for itself */
                own = sh_bra(); sh_nop(); sh_mend(ok, sh_at);
            }
            if(op >> 25 & 1) b = operand2(op & ~0x02000000, 1, &imm, false, pc + 8); else imm = up ? op & 0xFFF : -(op & 0xFFF);
            if(load && rn == 15 && b < 0 && !byte && pc + 8 + imm < RAM_SIZE && (pc + 8 + imm) >> 10 == pc >> 10 && !((pc + imm) & 3) && rd != 15 && !(pg->soft[(pc + 8 + imm) >> 7 & 7] >> ((pc + 8 + imm) >> 2 & 31) & 1)) { /* a constant of the program */
                uint32_t at = pc + 8 + imm; d = dst(rd, 3); constant(fetch(at), d); done(rd, d); pg->bits[at >> 7 & 7] |= 1u << (at >> 2 & 31); extra = 4; break;
            }
            a = src(rn, 0, pc + 8);
            if(b >= 0) {
                /* the shifted register: base first, the address stays in r0 */
                if(pre) { if(a) sh_mov(a, 0); if(up) sh_add(b, 0); else sh_sub(b, 0); if(wb) { int w = dst(rn, 2); sh_mov(0, w); done(rn, w); } }
                else { int w; if(!load && rd == rn) { sh_mov(a, 3); } if(b != 1) sh_mov(b, 1); if(a) sh_mov(a, 0); w = dst(rn, 2); if(w == 2) sh_mov(0, 2); if(up) sh_add(1, w); else sh_sub(1, w); done(rn, w); }
            } else {
                int32_t v = imm;
                if(!pre) { if(a) sh_mov(a, 0); back_imm = v; }
                else if(v >= -256 && v < 255) { if(a) sh_mov(a, 0); while(v) { int q = v > 127 ? 127 : v < -128 ? -128 : v; sh_addi(q, 0); v -= q; } }
                else { constant(v, a ? 0 : 1); sh_add(a ? a : 1, 0); }
                if(pre && wb) back_imm = imm;
            }
            int val = 3;
            if(!load) { if(b >= 0 && !pre && rd == rn) val = 3; else val = src(rd, 3, pc + 8); }
            if(byte) { sh_movi(0x40, 2); sh_shll16(2); sh_cmphs(2, 0); near(); br = sh_bt(); if(!load) sh_mov(0, 1); sh_xori(3); }
            else { sh_tst(12, 0); near(); br = sh_bf(); }
            struct Pend *p = &pend[npend++]; p->kind = P_SLOW; p->br = br; p->br2 = NULL; p->info = pc | byte << 1 | !load;
            if(load) {
                d = dst(rd, 2); if(byte) { sh_ldbx(11, d); sh_extub(d, d); } else sh_ldlx(11, d);
                p->reg = d; p->back = sh_at;
                extra = 4;
            } else {
                if(byte) sh_stbx(val, 11); else sh_stlx(val, 11);
                if(!byte) sh_mov(0, 1); /* the address, for the slow way */
                sh_shlr8(0); sh_shlr2(0); sh_addi(64, 0); sh_ldbx(14, 0); sh_tst(0, 0);
                p->br2 = sh_bf(); p->reg = val; p->back = sh_at; extra = 5;
            }
            if(b < 0 && wb && !(load && rd == rn)) { /* the base afterwards */
                int32_t v = back_imm; int w = src(rn, 0, 0);
                if(v >= -256 && v < 255) { while(v) { int q = v > 127 ? 127 : v < -128 ? -128 : v; sh_addi(q, w); v -= q; } } else { constant(v, 1); sh_add(1, w); }
                done(rn, w);
            }
            if(load) { if(rd == 15) { jump_indirect(d, cyc + scyc + extra + 4); ended = c == 14; } else done(rd, d); }
            if(own) sh_mend(own, sh_at);
            break; }
        case I_LDM: case I_STM: {
            bool load = i->kind == I_LDM, pre = op >> 24 & 1, up = op >> 23 & 1, wb = op >> 21 & 1; int cnt = __builtin_popcount(op & 0xFFFF), a = src(rn, 0, 0), start = up ? (pre ? 4 : 0) : (pre ? -4 * cnt : -4 * cnt + 4), r;
            /* address in r0; anything but RAM: the interpreter does the whole instruction */
            if(a) sh_mov(a, 0);
            if(start) sh_addi(start, 0);
            sh_tst(12, 0);
            { uint16_t *ok = sh_bt(), *b2; if(cyc) sh_addi(-cyc, 13); 
              /* flags as they would be stored now */
              if(!may_leave(i)) flags_store(i->live | i->uses, false);
              fallback(pc);
              if(cyc + scyc) sh_addi(cyc, 13);
              b2 = sh_bra(); sh_nop(); sh_mend(ok, sh_at);
              if(wb) { int w = src(rn, 1, 0); sh_addi(up ? 4 * cnt : -4 * cnt, w); done(rn, w); }
              extra = load ? cnt + 3 : cnt + 4;
              sh_add(11, 0);
              if(load) {
                  for(r = 0; r < 15; r++) if(op >> r & 1) { int d = dst(r, 1); sh_ldlp(0, d); done(r, d); }
                  if(op >> 15 & 1) { sh_ldl(0, 3); jump_indirect(3, cyc + scyc + extra + 4); }
              } else {
                  if(cnt * 4 < 128) sh_addi(cnt * 4, 0);
                  for(r = 15; r >= 0; r--) if(op >> r & 1) { int v = src(r, 1, pc + 12); sh_stlm(v, 0); }
                  /* a page with code? */
                  sh_sub(11, 0); sh_mov(0, 1); sh_shlr8(0); sh_shlr2(0); sh_addi(64, 0); sh_ldbx(14, 0); sh_tst(0, 0);
                  { uint16_t *fine = sh_bt(); sh_movi(cnt, 3); sh_ldlg(J_IO); /* bit 31: so many words were written */
                    if((uintptr_t)sh_at & 2) sh_nop();
                    sh_jsr(0); sh_nop(); *(uint32_t *)sh_at = pc | 0x80000001; sh_at += 2;
                    sh_mend(fine, sh_at); }
              }
              if(load && op >> 15 & 1) { /* the interpreter has jumped by itself; never comes back here */ sh_mend(b2, sh_at); sh_nop(); ended = c == 14; if(ended) { constant(pc, 0); literal((uintptr_t)arm_jit_exit, 1); sh_jmp(1); sh_nop(); } }
              else {
                  /* the interpreter has counted its own cycles: give them back, they are counted below */
                  uint16_t *b3 = sh_bra(); sh_nop(); sh_mend(b2, sh_at); sh_addi(scyc + extra, 13); sh_mend(b3, sh_at);
              } }
            break; }
        }
        cyc += scyc;
        if(c == 14) cyc += extra; else if(extra && !ended) sh_addi(-extra, 13);
        if(c != 14 && s) flags_store(i->live & i->defs, true);
    next:
        if(skip) sh_mend(skip, sh_at);
        if(ended) { dump(false); goto out; }
        if(cyc > 100) { sh_addi(-cyc, 13); cyc = 0; }
    }
    flags_store(live_at(pc, 2), false);
    if(valid(pc)) leave_to(pc, cyc); else { sh_addi(-cyc, 13); constant(pc, 0); literal((uintptr_t)arm_jit_exit, 1); sh_jmp(1); sh_nop(); }
    dump(false);
out:
    dump(false);
    sh_flush(entry, sh_at);
    pg->code[pc0 >> 2 & 255] = entry; arm_jit_blocks++;
    return entry;
}

/* ---- administration ---- */
static int page_of(uint32_t pc) { return pc < RAM_SIZE ? pc >> 10 : 3072 + ((pc & ROM1_SIZE_MASK) >> 10); }
static void drop_all(void) {
    memset(g_page, 0, sizeof g_page); memset(g_hash, 0xFF, sizeof g_hash); memset(g_cpu->codemap, 0, sizeof g_cpu->codemap);
#ifdef _arch_dreamcast
    memcpy(g_cpu->codemap, g_watch, sizeof g_watch);
#endif
   
    g_npages = g_nlinks = 0; sh_at = g_code; arm_jit_flushes++; jit.link = NULL;
}
static void page_drop(int p) {
    Page *g = g_page[p]; Link *l; int i;
    for(l = g->links; l; l = l->next) *l->slot = l->stub;
    for(i = 0; i < 256; i++) if(g->code[i]) { uint32_t pc = p << 10 | i << 2; if(g_hash[pc >> 2 & (HASH - 1)].pc == pc) g_hash[pc >> 2 & (HASH - 1)].pc = ~0u; }
    g->links = NULL; memset(g->code, 0, sizeof g->code); memset(g->bits, 0, sizeof g->bits);
    arm_jit_drops++;
    /* the page stays marked: what was here once comes back */
}
static void init(void) {
    g_cpu = opera_arm_core();
    if(!g_code) {
        g_code = aligned_alloc(32, CODE_BYTES); g_pages = malloc(sizeof(Page) * MAX_PAGES); g_links = malloc(sizeof(Link) * MAX_LINKS);
        if(!g_code || !g_pages || !g_links) { printf("arm_jit: no memory\n"); abort(); }
        g_code_end = g_code + (CODE_BYTES - CODE_SPARE) / 2;
#ifndef _arch_dreamcast
        extern int mprotect(void *, size_t, int); uintptr_t a = (uintptr_t)g_code & ~4095; mprotect((void *)a, CODE_BYTES + 4096, 7);
#endif
    }
    jit.io = arm_jit_io; jit.fallback = arm_jit_fallback; jit.ind = arm_jit_ind; jit.hash = g_hash; jit.exit = arm_jit_exit;
    drop_all();
}
#ifdef ARM_CHECK
/* Every block is run through the interpreter first, all it did is taken back, and then the two results are compared. */
int arm_check_dry, arm_check_io; uint32_t arm_check_blocks;
#define STEPS 400
static struct { uint32_t r[16], cpsr; int stores; int32_t cyc; } g_step[STEPS]; static int g_steps;
static struct { uint32_t at, old, now; } g_store[STEPS * 16]; static int g_stores; static int32_t g_real;
void arm_check_store(uint32_t a) { if(g_stores < STEPS * 16) { g_store[g_stores].at = a & ~3; g_store[g_stores++].old = opera_mem_read32(a & ~3); } }
static void check_before(void) {
    static arm_core_t was; int i, k = 0; int32_t c = 0;
    if(g_cpu->USER[15] == 0x284e8) { g_steps = 0; return; }
    flags_out(); memcpy(&was, g_cpu, sizeof was); arm_check_dry = 1; arm_check_io = 0; g_stores = 0;
    for(g_steps = 0; g_steps < STEPS && !arm_check_io; g_steps++) {
        c += opera_arm_execute();
        for(; k < g_stores; k++) g_store[k].now = opera_mem_read32(g_store[k].at);
        memcpy(g_step[g_steps].r, g_cpu->USER, 64); g_step[g_steps].cpsr = g_cpu->CPSR; g_step[g_steps].stores = g_stores; g_step[g_steps].cyc = c;
    }
    for(i = g_stores - 1; i >= 0; i--) opera_mem_write32(g_store[i].at, g_store[i].old);
    memcpy(g_cpu, &was, sizeof was); arm_check_dry = 0;
    if(arm_check_io) { g_steps = 0; return; } /* the machine itself needs the true time */
    g_real = jit.cyc; jit.cyc = 1;
}
static void check_after(uint32_t pc, void *code) {
    int i, k, near = -1; static int shown;
    if(!g_steps) return;
    { int32_t used = 1 - jit.cyc; jit.cyc = g_real - used; 
      if(jit.leave) return;
      arm_check_blocks++; flags_out();
      for(i = 0; i < g_steps; i++) {
          if(g_step[i].r[15] != g_cpu->USER[15]) continue;
          if(near < 0) near = i;
          if(memcmp(g_step[i].r, g_cpu->USER, 60)) continue;
          for(k = 0; k < g_step[i].stores; k++) if(opera_mem_read32(g_store[k].at) != g_store[k].now) { int m; for(m = k + 1; m < g_step[i].stores; m++) if(g_store[m].at == g_store[k].at) break; if(m == g_step[i].stores) break; }
          if(k == g_step[i].stores) return;
      } }
    if(near < 0 && g_steps < STEPS) return; /* it had to do with a register of the machine */
    printf("CHECK block %x, now at %x, steps %d", pc, g_cpu->USER[15], g_steps);
    if(near >= 0) { for(k = 0; k < 15; k++) if(g_step[near].r[k] != g_cpu->USER[k]) printf(" r%d=%x not %x", k, g_cpu->USER[k], g_step[near].r[k]);
        for(k = 0; k < g_step[near].stores; k++) if(opera_mem_read32(g_store[k].at) != g_store[k].now) printf(" [%x]=%x not %x", g_store[k].at, opera_mem_read32(g_store[k].at), g_store[k].now); }
    printf("\n  %x:", pc); for(k = 0; k < 40; k++) printf(" %08x", fetch(pc + k * 4)); printf("\n");
    if(++shown > 8) exit(1);
}
#define CHECK_BEFORE() check_before()
#define CHECK_AFTER() check_after(pc, code)
#else
#define CHECK_BEFORE()
#define CHECK_AFTER()
#endif
void arm_jit_reset(void) { g_cpu = NULL; }
void cpu_run(void) {
    if(!g_cpu) init();
    while(cpu_left >= 4096) { /* whole cycles; the rest stays for the next time */
        uint32_t pc; void *code; int h, p;
        if(opera_arm_overlay()) { cpu_left -= opera_arm_execute(); continue; }
        pc = g_cpu->USER[15]; opera_arm_fiq_check();
        if(g_cpu->USER[15] != pc) jit.link = NULL;
        pc = g_cpu->USER[15] & ~3;
        if(!valid(pc)) { cpu_left -= opera_arm_execute(); continue; }
        p = page_of(pc);
        code = g_page[p] ? g_page[p]->code[pc >> 2 & 255] : NULL;
        if(!code) {
            if(sh_at > g_code_end || g_npages > MAX_PAGES - 2) drop_all();
            code = compile(pc);
        }
        if(jit.link) { /* connect the jump we came by */
            uint32_t *slot = jit.link;
            if(g_nlinks < MAX_LINKS) { Link *l = &g_links[g_nlinks++]; l->slot = slot; l->stub = *slot; l->next = g_page[p]->links; g_page[p]->links = l; *slot = (uintptr_t)code; }
            jit.link = NULL;
        }
        h = pc >> 2 & (HASH - 1); g_hash[h].pc = pc; g_hash[h].code = code;
        flags_in(); jit.leave = 0;
        jit.cyc = cpu_left >> 12; g_frac = cpu_left & 4095;
        CHECK_BEFORE();
        arm_jit_enter(code, DRAM, g_cpu);
        CHECK_AFTER();
        cpu_left = jit.cyc << 12 | g_frac;
        flags_out();
    }
    jit.link = NULL;
}
