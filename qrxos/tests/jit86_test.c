/* Compares runtimes/jit86.h with the x86 core: random programs run by both.
 * An SH-4 Linux compiler and qemu-sh4 do for it (Debian: gcc-sh4-linux-gnu, qemu-user); -DJ86_KEEPDEAD -DJ86_NAN=0x7FF7FFFFFFFFFFFFull; the first keeps values that were popped; RT is the folder adapt.py made:
 *   sh4-linux-gnu-gcc -static -O2 -w -fno-strict-aliasing -DFE_DOWNWARD=0 -DFE_UPWARD=0 -IRT/core -o t tests/jit86_test.c RT/qmath/... -lm && qemu-sh4 ./t [count] [seed] [1: flat memory] [1: floating point] */
#include <sys/mman.h>
static int ahead = 16;
static unsigned softs;                  /* constants changed in translated code */
#define J86_CHANGED() softs++
#define J86_AHEAD ahead
#include <stdint.h>
uint32_t qrx_ms(void) { return 0; }
#include "qrx86core.c"
/* NaNs: the SH-4 makes one of its own, so the core does here, too (J86_NAN) */
#define CODE 0x10000u
#define DATA 0x12000u
#define SIZE 0x8000u                    /* two pages of code, data, one page read only, stack */
#define STEPS 160
static uint64_t rs = 88172645463325252ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static uint64_t tsc(x86cpu *c) { (void)c; return 0x123456789ull; }
static uint8_t text[0x2000];
static int fpu;                         /* mostly floating point instructions, with a register stack that is as deep every time */
static void make(void)
{
    static const uint8_t often[] = { 0x89, 0x8B, 0x8B, 0x01, 0x03, 0x29, 0x2B, 0x39, 0x3B, 0x85, 0x83, 0x83, 0x81, 0x31, 0x33, 0x21, 0x0B, 0x88, 0x8A, 0x3A, 0x38, 0x80, 0x84, 0x04, 0x3C,
        0xFF, 0xFF, 0xF7, 0xF7, 0xC1, 0xD1, 0xD3, 0xC0, 0xC7, 0xC6, 0x8D, 0x69, 0x6B, 0x13, 0x1B, 0x11, 0x19, 0xFE, 0xD9, 0xD8, 0xDD, 0xDE, 0xDB, 0xA1, 0xA3, 0x9E, 0xDF, 0x8F, 0xF7, 0x11, 0x19 };
    static unsigned field[4000], store[4000]; static uint8_t fone[4000], sone[4000];           /* places of constants, and of the addresses of stores */
    unsigned n = 0, nf = 0, ns = 0, q;
    while (n < sizeof text - 80) {
        uint8_t w[20];
        j86_op o;
        unsigned k, i = 0;
        uint32_t v;
        if (rnd() % 24 == 0 && n < sizeof text - 80) {          /* what loops that draw textures are made of */
            static const uint8_t part[][9] = {                  /* length first; EBX is an index, ECX, EDX, EBP whatever they are */
                { 3, 0xC1, 0xC5, 16 }, { 3, 0xC1, 0xCD, 16 }, { 3, 0xC1, 0xC0, 1 }, { 2, 0x01, 0xCD }, { 2, 0x01, 0xD5 }, { 2, 0x29, 0xCD }, { 3, 0x83, 0xDB, 0 }, { 3, 0x83, 0xD3, 0 }, { 2, 0x11, 0xC1 }, { 2, 0x19, 0xD1 },
                { 2, 0x00, 0xF5 }, { 2, 0x28, 0xD1 }, { 3, 0x83, 0xF8, 0x20 }, { 3, 0x83, 0xEE, 2 }, { 2, 0x73, 3 }, { 2, 0x74, 2 }, { 2, 0x7D, 2 }, { 3, 0xC1, 0xD5, 1 }, { 3, 0xC1, 0xDD, 1 }, { 2, 0xD3, 0xC5 }, { 2, 0xD3, 0xE8 }, { 1, 0x49 }, { 1, 0x4E }, { 2, 0x7F, 2 }, { 2, 0x7E, 3 }, { 2, 0x7C, 2 }, { 4, 0x0F, 0xBA, 0xE1, 3 }, { 4, 0x0F, 0xBA, 0xE6, 17 }, { 8, 0x0F, 0xBA, 0x25, 0x20, 0x20, 0x01, 0, 5 }, { 6, 0xFF, 0x0D, 0x24, 0x20, 0x01, 0 }, { 6, 0xFF, 0x05, 0x24, 0x20, 0x01, 0 }, { 2, 0x11, 0xE9 }, { 2, 0x11, 0xF2 }, { 2, 0x88, 0xCB }, { 2, 0x88, 0xD7 }, { 2, 0x89, 0xDF }, { 3, 0x83, 0xD1, 0 }, { 2, 0x72, 2 }, { 1, 0x43 }, { 6, 0x13, 0x0D, 0x10, 0x20, 0x01, 0 },
                { 3, 0x66, 0xD3, 0xE0 }, { 3, 0x0F, 0xA5, 0xC5 }, { 4, 0x66, 0xC1, 0xE0, 10 }, { 4, 0x66, 0xC1, 0xE8, 3 }, { 3, 0xC0, 0xE8, 3 }, { 4, 0x66, 0xC1, 0xC0, 8 } };
            for (k = 4 + rnd() % 12; k-- && n < sizeof text - 80; ) {
                if (rnd() % 4 == 0) {                           /* AND EBX,0xFF8; MOV AL,[EBX*2+DATA]; maybe one more; MOV AH,[EBX*2+DATA+1] */
                    static const uint8_t a1[] = { 0x81, 0xE3, 0xFF, 0x07, 0, 0, 0x8A, 0x04, 0x5D }, a2[] = { 0x8A, 0x24, 0x5D };
                    v = DATA + (rnd() % 0x100) * 2 + (rnd() % 8 == 0);
                    memcpy(text + n, a1, 9); n += 9; memcpy(text + n, &v, 4); n += 4; v++;
                    if (rnd() % 2) { text[n++] = rnd() % 4 ? 0x01 : 0x29; text[n++] = rnd() % 4 ? 0xD5 : 0xCA; }
                    memcpy(text + n, a2, 3); n += 3; memcpy(text + n, &v, 4); n += 4;
                } else { const uint8_t *q = part[rnd() % (sizeof part / sizeof *part)]; memcpy(text + n, q + 1, q[0]); n += q[0]; }
            }
            continue;
        }
        for (k = 0; k < sizeof w; k++) w[k] = rnd();
        k = rnd() % 16;
        if (k < 2) w[0] = 0x70 | (w[0] & 15);
        else if (k == 2) { w[1] = w[0]; w[0] = 0x0F; i = 1; if (rnd() & 1) { static const uint8_t x[] = { 0x94, 0x9C, 0x92, 0x4C, 0x44, 0xAF, 0xB6, 0xB7, 0xBE, 0xBF, 0x9F, 0x47, 0xC9, 0x84, 0x8F, 0xA4, 0xA4, 0xAC, 0xA5, 0xAD, 0xBA, 0xBA }; w[1] = x[rnd() % sizeof x]; if (w[1] == 0xBA && rnd() % 4) w[2] = (w[2] & 0xC7) | 0x20; } }
        else if (k < 12 && fpu && rnd() % 4) { w[0] = 0xD8 | (w[0] & 7); if (rnd() % 3 == 0) w[1] |= 0xC0; }
        else if (k < 12) w[0] = often[rnd() % sizeof often];
        else if (k == 12) { w[1] = often[rnd() % 40]; w[0] = 0x66; i = 1; }
        if (w[0] == 0x0F && (w[1] & 0xF6) == 0xA4 && rnd() % 4) w[2] |= 0xC0;
        if (rnd() % 2) { v = rnd() % 2 ? DATA + (rnd() % 0x5F00 & ~(rnd() % 4 ? 3u : 0u)) : rnd() % 128; memcpy(w + i + 2 + rnd() % 2, &v, 4); }
        if (rnd() % 8 && w[i] != 0x8D && (w[i + 1] >> 6) != 3 && ((w[0] & 0xF0) != 0x70)) {        /* a place that is there: absolute, or in the stack */
            if (rnd() % 3) { w[i + 1] = (w[i + 1] & 0x38) | 5; v = DATA + (rnd() % 0x5F00 & ~(rnd() % 6 ? 3u : 0u)); memcpy(w + i + 2, &v, 4); }
            else { w[i + 1] = (w[i + 1] & 0x38) | 0x44; w[i + 2] = 0x24; w[i + 3] = rnd() & 0x7C; }
        }
        if (w[0] == 0xBC || w[0] == 0x5C || w[0] == 0x94) continue;
        if ((w[0] >= 0xA0 && w[0] <= 0xA3)) { v = DATA + (rnd() % 0x5F00 & ~3u); memcpy(w + 1, &v, 4); }
        if ((w[0] & 0xF0) == 0x70) w[1] = (uint8_t)(rnd() % 90 - 45);
        if (w[0] == 0x8F && rnd() % 4) w[1] &= 0xC7;
        j86_decode(w, CODE + n, &o);
        if (o.k == J_BAD && rnd() % 60) continue;
        if (o.k == J_EXEC && rnd() % (fpu ? 12 : 3)) continue;
        if (fpu && o.k >= J_JCC && rnd() % 3) continue;
        if (((o.k == J_MOV && o.dir) || o.k == J_MOVX || o.k == J_ALU || o.k == J_CMOV || o.k == J_LEA || o.k == J_IMUL) && o.reg == X86_ESP && o.z) continue;
        if (o.k != J_CMOV && o.k != J_LEA && o.rm == X86_ESP && o.z && rnd() % 20) continue;
        if (o.k >= J_JCC && o.k != J_JCC && rnd() % 3) continue;
        if (o.k == J_CALL || o.k == J_JMP || o.k == J_JCC) if (o.val - CODE >= 0x1F00) continue;
        if (!o.len) o.len = 1;
        if (o.k == J_MOV && !o.dir && o.rm == J_NONE && o.base == J_NONE && o.idx == J_NONE && o.dpos) { sone[ns] = !o.z; store[ns++] = n + o.dpos; }
        else { if (o.ipos) { fone[nf] = o.ib; field[nf++] = n + o.ipos; } if (o.dpos && rnd() % 5 == 0) { fone[nf] = 0; field[nf++] = n + o.dpos; } }
        memcpy(text + n, w, o.len); n += o.len;
    }
    /* programs that change constants of their own instructions, near by */
    for (q = 0; q < ns; q++) if (rnd() % 2) {
        unsigned k;
        uint32_t v;
        for (k = 0; k < nf && field[k] < store[q]; k++) {}
        k += rnd() % 9; k = k < 4 ? 0 : k - 4;
        if (rnd() % 8) while (k < nf && fone[k] != sone[q]) k++;
        if (k < nf) { v = CODE + field[k] + (rnd() % 16 == 0); memcpy(text + store[q], &v, 4); }
    }
}
static void print(const char *n, x86cpu *c)
{
    int i;
    printf("%s eip %05x fl %04x(%d/%d %x %x %x %x) fault %d at %x top %d st0 %g", n, c->eip, 0, c->lf_op, c->lf_sz, c->lf_res, c->lf_a, c->lf_b, c->eflags, c->fault, c->fault_eip, c->top, c->st[c->top]);
    for (i = 0; i < 8; i++) printf(" %08x", c->r[i]);
    puts("");
}
static uint8_t *image(x86cpu *c, uint8_t *to) { x86_read_mem(c, CODE, to, SIZE); return to; }
/* the SH-4 has a NaN of its own */
static int same_fp(x86cpu *a, x86cpu *b) { int i; j86_rotate(a, (a->top + a->fp_rot) & 7); for (i = 0; i < 8; i++) if (a->st[i] != a->st[i] && b->st[i] != b->st[i]) a->st[i] = b->st[i]; return a->top == b->top && a->fsw == b->fsw && a->fcw == b->fcw && a->ftw == b->ftw && !memcmp(a->st, b->st, sizeof a->st); }
#include <signal.h>
static sigjmp_buf out;
static volatile int watch;
static void segv(int n) { if (watch) { watch = 0; siglongjmp(out, 1); } signal(n, SIG_DFL); }
int main(int argc, char **argv)
{
    unsigned long count = argc > 1 ? strtoul(argv[1], NULL, 0) : 1000ul, i, bad = 0, steps = 0, native = 0, faults = 0;
    static x86cpu a, b, s;
    static x86cpu snap;
    static uint8_t insn[16], ms[SIZE], ma[SIZE], mb[SIZE], back[0x6000];
    static uint32_t trace[STEPS * 2 + 4100];
    int flat = argc > 3 && atoi(argv[3]);
    fpu = argc > 4 && atoi(argv[4]);
    unsigned long wild = 0, ended = 0, late = 0;
    static volatile int goes;
    static volatile unsigned edge;
    static volatile unsigned pilot;
    if (argc > 2) rs ^= strtoull(argv[2], NULL, 0) * 0x9E3779B97F4A7C15ull;
    x86_init(&a); x86_init(&b);
    if (flat) { signal(SIGSEGV, segv);
#ifndef STRICT                                                 /* (strict.c has its own) */
        signal(SIGBUS, segv);
#endif
    }
    a.tsc_hook = b.tsc_hook = tsc;
    x86_map(&b, CODE, SIZE, 1);
    if (!flat) x86_map(&a, CODE, SIZE, 1);
    else {
        if (mmap((void *)CODE, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != (void *)CODE || !x86_map_ext(&a, CODE, SIZE, (uint8_t *)CODE, 1)) return puts("no memory at that place"), 2;
        x86_flat(&a, DATA);
    }
    for (i = 0; i < sizeof back; i++) back[i] = rnd();
    if (fpu) for (i = 0; i < sizeof back; i += 8) {
        double d = (double)(int32_t)rnd() / 65536.0;
        float f[2] = { (float)d, (float)(rnd() % 100) };
        if (rnd() % 3) memcpy(back + i, &d, 8); else if (rnd() % 2) memcpy(back + i, f, 8); else back[i + 2] = back[i + 3] = 0;
    }
    for (i = 0; i < count && bad < 5; i++) {
        unsigned loose = 0, old = 0, k, n = 0, ok = 0, did = 0, at = 0, killed, max = 20 + rnd() % (STEPS - 20);
        jmp_buf jb;
        if (i % 16 == 0) {
            make();
            if (flat && !a.flat) x86_flat(&a, DATA), ended++;
            if (flat) {}
            else if (i % 48 == 0) { x86_protect(&a, DATA + 0x3000, 0x1000, 0); x86_protect(&b, DATA + 0x3000, 0x1000, 0); }
            else if (i % 48 == 16) { x86_protect(&a, DATA + 0x3000, 0x1000, 1); x86_protect(&b, DATA + 0x3000, 0x1000, 1); }
        }
        x86_write_mem(&b, CODE, text, sizeof text); x86_write_mem(&b, DATA, back, sizeof back);
        x86_read_mem(&a, CODE, ma, sizeof text);
        if (memcmp(ma, text, sizeof text)) x86_write_mem(&a, CODE, text, sizeof text);
        x86_write_mem(&a, DATA, back, sizeof back);
        for (k = 0; k < 8; k++) { uint32_t t = rnd() % 5; a.r[k] = t == 0 ? (rnd() % 8 ? rnd() : 0x7FFFFFFE + rnd() % 5) : t == 1 ? rnd() % 70 - (rnd() % 4 == 0) * 60 : DATA + (rnd() % 0x5F00 & ~(rnd() % 6 ? 3u : 0u)); }
        a.r[X86_ESP] = DATA + 0x5800 + (rnd() % 0x400 & ~3u);
        for (k = 0; k < 8; k++) a.st[k] = rnd() % 5 ? (double)(int32_t)rnd() / 65536.0 : fpu ? (double)((int)(rnd() % 40) - 20) * 0.5 : (double)(rnd() % 9);
        a.fp_rot = b.fp_rot = 0; a.top = rnd() & 7; a.fsw = 0; a.fcw = 0x37F | (fpu && rnd() % 3 == 0 ? (rnd() & 3) << 10 : 0); a.ftw = 0; memset(a.st_exact, 0, 8); memset(a.st_int, 0, 64); memset(a.st_was, 0, 64);
        memset(a.xmm, 0, sizeof a.xmm); memset(a.mmx, 0, sizeof a.mmx); a.mxcsr = 0x1F80; a.simd_live = 0;
        x86_set_flags(&a, rnd() & (X86_ARITH | (rnd() % 8 ? 0 : X86_DF)));
        { static uint32_t eip; if (i % 16 == 0 || rnd() % 4 == 0) eip = rnd() % 0x1E00; a.eip = CODE + eip; }      /* often the same place, whose constants have changed meanwhile */
        if (a.j_state && i % 16 == 0) { j86_holds(&a, CODE, 0x1000, 1); j86_holds(&a, CODE + 0x1000, 0x1000, 1); memset(a.j_state->soft, 0, sizeof a.j_state->soft); a.j_state->nsoft = 0; }
        a.fault = 0; a.stop = 0; a.fault_eip = 0; memcpy(a.sreg, b.sreg, sizeof a.sreg);
        memcpy(b.r, a.r, 32); b.eip = a.eip; b.eflags = a.eflags; b.lf_op = 0; b.fault = 0; b.stop = 0; b.fault_eip = 0; b.f_lim = 0;
        memcpy(b.st, a.st, sizeof a.st); b.top = a.top; b.fsw = a.fsw; b.fcw = a.fcw; b.ftw = a.ftw; memset(b.st_exact, 0, 8); memset(b.st_int, 0, 64); memset(b.st_was, 0, 64);
        memset(b.xmm, 0, sizeof b.xmm); memset(b.mmx, 0, sizeof b.mmx); b.mxcsr = 0x1F80; b.simd_live = 0;
        s = b;
        if (flat) {                                             /* a program that leaves its memory stops before that */
            b.jb = &jb; b.left = 1u << 30;
            pilot = 0;
            if (!setjmp(jb)) for (; pilot < max + 200; pilot++) exec_one(&b);
            b = s; x86_write_mem(&b, CODE, text, sizeof text); x86_write_mem(&b, DATA, back, sizeof back); b.f_lim = 0;
            goes = pilot == max + 200; edge = pilot;                        /* the translator looks at the time only at jumps back: it may get there all the same */
            if (pilot < max + 8) max = pilot < 8 ? 0 : pilot - 8;
            if (max < 6) { wild++; continue; }
        }
        if (a.j_state) memset(a.j_state->warm, 255, sizeof a.j_state->warm);
        if (a.j_state && rnd() % 32 == 0) memset(a.j_state->churn, 0, 256);
        a.left = 1u << 30; b.left = 1u << 30;
        killed = a.j_state ? a.j_state->killed : 0;
        a.jb = &jb; watch = 1;
        if (getenv("JIT_AT0")) fprintf(stderr, "%lu at %x max %u esp %x\n", i, a.eip, max, a.r[4]);
        if (sigsetjmp(out, 1)) {
            if (!goes) { late++; a.j_link = 0; continue; }
            printf("test %lu: outside memory\n", i); return 1;
        }
        if (!setjmp(jb)) did = jit86(&a, 0xFFFFFFF0u, max);
        watch = 0;
        if (flat && !goes && did > edge) { late++; continue; }     /* past the access that leaves the memory: what it read there is anything */
        b.jb = &jb;
        image(&a, ma);
        if (setjmp(jb)) n++;
        else for (;;) {
            if (getenv("JIT_WHY") && a.eip == b.eip && strtoul(getenv("JIT_WHY"), 0, 0) == i) { x86cpu ta = a, tb = b; int q; image(&b, mb); fprintf(stderr, "why %lu: n %u did %u bail %d killed %d regs %d mem %d fp %d flags %x %x", i, n, did, a.j_bail, a.j_state->killed != killed, !memcmp(a.r, b.r, 32), !memcmp(ma, mb, SIZE), same_fp(&a, &b), x86_get_flags(&ta), x86_get_flags(&tb)); for (q = 0; q < 8; q++) if (memcmp(&a.st[q], &b.st[q], 8)) fprintf(stderr, " st%d %g %g", q, a.st[q], b.st[q]); for (q = 0; q < SIZE; q++) if (ma[q] != mb[q]) fprintf(stderr, " %x:%02x/%02x", CODE + q, ma[q], mb[q]); fprintf(stderr, " %d %d %x %x %x %x\n", a.top, b.top, a.fsw, b.fsw, a.ftw, b.ftw); }
            if (!a.fault && (n == did || ((a.j_bail || a.j_state->killed != killed) && n < did && did - n <= J86_OPS) || (flat && n < did)) && a.eip == b.eip && !memcmp(a.r, b.r, 32) && !memcmp(ma, image(&b, mb), SIZE) && same_fp(&a, &b)) {
                x86cpu ta = a, tb = b;
                uint32_t want = (ahead = 40, j86_flags_at(&a, a.eip, 6)), m = (want & JF_C ? X86_CF : 0) | (want & JF_R ? X86_ARITH & ~X86_CF : 0) | X86_DF, fa = (ahead = 8, x86_get_flags(&ta)), fb = x86_get_flags(&tb);
                if (a.eip - CODE < sizeof text - 64 && memcmp(ma + (a.eip - CODE), text + (a.eip - CODE), 64)) m &= X86_DF;    /* it changed the code it goes on with: which flags that wants was looked up before */
                if (loose & JF_R) m &= X86_DF; else if (loose) m &= ~X86_CF;
                if (!((fa ^ fb) & m)) { ok = 1; break; }
            }
            /* a store in two halves that stopped after the first is done again as a whole */
            if (!a.fault && a.j_bail && n < did && did - n <= J86_OPS && a.eip == b.eip && !memcmp(a.r, b.r, 32) && same_fp(&a, &b)) {
                static x86cpu ka, kb;
                static uint8_t kma[SIZE], kmb[SIZE];
                memcpy(kma, ma, SIZE); memcpy(kmb, image(&b, mb), SIZE);
                if (a.eip - CODE < sizeof text - 16) {
                    unsigned diff = 0, q;
                    for (q = 0; q < SIZE; q++) diff += kma[q] != kmb[q];
                    if (diff && diff <= 8) {
                        j86_op o;
                        x86_read_mem(&b, b.eip, insn, 16); j86_decode(insn, b.eip, &o);
                        if ((o.k == J_FPM || o.k == J_EXEC) && (o.xop == 0xDD || o.xop == 0xDF || o.xop == 0xDB)) {
                            ka = a; kb = b; a.jb = &jb;
                            exec_one(&a); exec_one(&b);
                            if (a.eip == b.eip && !memcmp(image(&a, ma), image(&b, mb), SIZE) && same_fp(&a, &b)) { ok = 1; break; }
                            a = ka; b = kb; x86_write_mem(&b, DATA, kmb + (DATA - CODE), SIZE - (DATA - CODE)); memcpy(ma, kma, SIZE);
                        }
                    }
                }
            }
            if (n == did) { snap = b; memcpy(ms, image(&b, mb), SIZE); at = 1; }
            if (n > max + 40 + J86_OPS && n > did) break;
            trace[n++] = b.eip;
            if (J86_ABI && b.eip - CODE < sizeof text - 16) {   /* flags the translator does not hand on through RET and indirect jumps, see JF_FAR */
                j86_op o;
                x86_read_mem(&b, b.eip, insn, 16); j86_decode(insn, b.eip, &o);
                if (o.k == J_INC) old |= JF_C;
                else if (o.k == J_BT) old |= JF_R;                  /* undefined after it, but for ZF */
                else if (o.k >= J_RET) loose |= old;
                else if (o.fw == JF_ALL || (o.k == J_EXEC && o.fr)) { loose = 0; old = o.k == J_ALU && o.imm && o.rm == X86_ESP && o.z == 2 && (o.alu == 0 || o.alu == 5) ? JF_ALL : 0; }
            }
            exec_one(&b);
        }
        steps += n; native += did;
        if (a.j_state) for (k = 0; k < J86_SOFT; k++) {         /* the literals are what memory holds */
            j86_softw *w = &a.j_state->soft[k];
            j86_patch *t;
            for (t = w->l; t; t = t->next) if (t->b->eip != J86_DEAD && *t->lit != (w->n == 4 ? ld32(ma + w->a - CODE) : t->sx ? (uint32_t)(int32_t)(int8_t)ma[w->a - CODE] : ma[w->a - CODE])) { printf("test %lu: literal of %x in block %x is %x, not %x\n", i, w->a, t->b->eip, *t->lit, ld32(ma + w->a - CODE)); ok = 0; }
        }
        if (a.fault) faults++;
        if (a.fault && b.fault == a.fault && a.fault_eip == b.fault_eip && !memcmp(a.r, b.r, 32) && !memcmp(ma, image(&b, mb), SIZE)) ok = 1;
        if (!ok) {
            bad++;
            printf("test %lu: differs; run of %u, %u steps, the translator says %u\n", i, max, n, did);
            if (getenv("JIT_CODE")) { j86_block *t = j86_find(a.j_state, getenv("JIT_AT") ? strtoul(getenv("JIT_AT"), 0, 16) : s.eip); FILE *f = t ? fopen(getenv("JIT_CODE"), "wb") : NULL; if (f) { fwrite(t->code, 1, 512, f); fclose(f); } }
            print("start", &s); print("jit  ", &a); if (at) { x86cpu ta = a, tb = snap; print("there", &snap); printf(" bail %d; there: eip %d regs %d mem %d fp %d flags %x %x\n", a.j_bail, a.eip == snap.eip, !memcmp(a.r, snap.r, 32), !memcmp(ma, ms, SIZE), same_fp(&a, &snap), x86_get_flags(&ta), x86_get_flags(&tb)); } if (!at || b.fault) print("core ", &b);
            for (k = 0; k < n; k++) { if (n > 60 && k == 30) k = n - 30; uint8_t *p = x86_host_ptr(&b, trace[k]); j86_op o; int q; if (!p) continue; j86_decode(text + (trace[k] & 0x1FFF), trace[k], &o); printf(" %05x k%d:", trace[k], o.k); for (q = 0; q < (o.len ? o.len : 4); q++) printf(" %02x", text[(trace[k] & 0x1FFF) + q]); if (trace[k] == a.eip) printf("   <-- jit"); puts(""); }
            { j86_op o; int q; j86_decode(text + (a.eip & 0x1FFF), a.eip, &o); printf(" jit stopped before k%d (flags wanted %x, mem %d fp %d):", o.k, j86_flags_at(&a, a.eip, 6), memcmp(ma, image(&b, mb), SIZE), same_fp(&a, &b)); for (q = 0; q < 8; q++) printf(" %02x", text[(a.eip & 0x1FFF) + q]); puts(""); }
            image(&b, mb);
            for (k = 0, n = 0; k < SIZE && n < 6; k++) if (ma[k] != mb[k]) { printf(" mem %05x: %02x %02x\n", CODE + k, ma[k], mb[k]); n++; }
        }
    }
    if (flat) printf("flat memory (ended %lu times), %lu left out, %lu on the way: ", ended, wild, late);
    printf("%lu programs, %lu steps, %lu by the translator, %lu faults, %u blocks, %u killed, %u dropped, %u evicted, %u constants changed: %lu differ\n", i, steps, native, faults, a.j_state->blocks, a.j_state->killed, a.j_state->flushes, a.j_state->evicts, softs, bad);
    return bad != 0;
}
