/* Random DSP programs, interpreted and recompiled: the DSP's memory and all it did to the outside must be the same.
 * dsp_test [programs] [first seed] */
#include "../engine/opera/opera_dsp.c"
static uint32_t rs = 1, seen, noise;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static uint32_t pick(uint32_t n) { return (rnd() >> 7) % n; }
static uint16_t say(uint32_t a, uint32_t b) { seen = seen * 1000003 + a * 65599 + b; return seen >> 7; }
uint16_t opera_clio_fifo_ei(uint16_t c) { return say(1, c); }
uint16_t opera_clio_fifo_ei_read(uint16_t c) { return say(2, c); }
uint16_t opera_clio_fifo_ei_status(uint8_t c) { return say(3, c) & 3; }
uint16_t opera_clio_fifo_eo_status(uint8_t c) { return say(4, c) & 3; }
void opera_clio_fifo_eo(uint16_t c, uint16_t v) { say(5 + c, v); }
void opera_clio_fiq_generate(uint32_t a, uint32_t b) { say(a, b); }
uint32_t prng16(void) { return say(6, noise++); }
#define LEN 60
static uint32_t address(void) { static const uint16_t v[] = {0x100, 0x100, 0x100, 0x140, 0x1C0, 0, 0x20, 0x60, 0xD0, 0xE8, 0x200, 0x2F0}; return v[pick(12)] + pick(16); }
static uint32_t target(void) { static const uint16_t v[] = {0x100, 0x110, 0x140, 0x200, 0x2FF - 16, 0x3EB, 0x3F0, 0x80, 0x300}; return v[pick(9)] + pick(16); }
static uint32_t operand(void) {
    switch(pick(6)) {
    case 0: return pick(0x8000);                                                                 /* three registers */
    case 1: return 0xA000 | pick(0x2000);                                                        /* one or two */
    case 2: return 0xC000 | pick(0x4000);                                                        /* a number */
    default: return 0x8000 | (pick(3) ? address() : target()) | (pick(6) ? 0 : 0x400) | pick(2) << 11;
    }
}
static uint16_t prog[1024], mem[1024];
static void make(void) {
    int i = 0, k; for(k = 0; k < 1024; k++) { prog[k] = 0x8380; mem[k] = pick(3) ? rnd() >> 5 : (uint16_t)(pick(3) - 1); }
    while(i < LEN) {
        uint32_t to = i + 1 + pick(12);
        switch(pick(10)) {
        case 0: prog[i++] = 0x9000 | pick(0x400); prog[i++] = operand(); break;
        case 1: prog[i++] = 0x9800 | target() | (pick(8) ? 0 : 0x400); prog[i++] = operand(); break;
        case 2: if(!pick(8)) prog[i++] = pick(3) ? 0x8200 : 0x8080; else if(!pick(3)) { prog[i++] = 0x8000 | (pick(4) ? pick(2) + 2 : 5) << 7 | pick(128); if((prog[i - 1] >> 7 & 0xFF) == 5) { if(!pick(3)) prog[i - 1] = 0x8000; } } break;
        case 3: prog[i++] = (pick(4) ? 0x8400 : 0x8800) | to; break;
        case 4: case 5: prog[i++] = 0xA000 + pick(0x18) * 0x400 | to; break;
        default: { uint32_t in = pick(0x8000), n; if(!pick(3)) in &= ~15; ITAG_t t; t.raw = in; prog[i++] = in; n = t.aif.NUMOPS; if(!n && DSP.INSTTRAS[in].req.raw) n = 4; for(k = 0; k < (int)n; k++) prog[i++] = operand(); }
        }
    }
}
static dsp_t was;
typedef struct { uint16_t mem[1024]; uint32_t seen; REGSTAG_t r; } Result;
static void run(Result *r, bool jit) {
    int i; DSP = was; memcpy(DSP.NMem, prog, sizeof prog); memcpy(DSP.IMem, mem, sizeof mem); for(i = 0; i < 16; i++) DSP.CPUSupply[i] = i & 1;
    seen = noise = 0; DSP.flags.nOP_MASK = ~0; DSP.flags.MULT1 = DSP.flags.MULT2 = DSP.flags.ALU1 = DSP.flags.ALU2 = 0;
    for(i = 0; i < 5; i++) {
        for(int k = 0; i && k < LEN; k++) if(prog[k] >> 14 == 3 && !((k * 7 + i) % 3)) opera_dsp_mem_write(k, 0xC000 | (prog[k] * 31 + i * 977) & 0x3FFF);     /* knobs turned */
        for(int k = 0; i && k < LEN; k++) if((prog[k] & 0xFC00) == 0x8400 && !((k + i) & 1)) opera_dsp_mem_write(k, 0x8400 | (k + 1 + (k * 5 + i * 3) % 16));
        opera_dsp_reset(); if(jit) dsp_jit_run(); else dsp_interpret(0, 0, 0, 0); if(dsp_endless) break; }
    memset(r, 0, sizeof *r); memcpy(r->mem, DSP.IMem, sizeof mem); r->seen = seen; r->r = DSP.dregs; r->r.PC = 0;
}
static bool differs(bool show) {
    static Result a, b; int i; run(&a, false); if(dsp_endless) return false; dj_stale = true; run(&b, true);
    if(show) { for(i = 0; i < 1024; i++) if(a.mem[i] != b.mem[i]) printf("  [%x]: %x, recompiled %x (before %x)\n", i, a.mem[i], b.mem[i], mem[i]); if(a.seen != b.seen) printf("  outside: different\n"); }
    return memcmp(&a, &b, sizeof a) != 0;
}
int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 2000, first = argc > 2 ? atoi(argv[2]) : 1, i, k, bad = 0;
    setvbuf(stdout, NULL, _IOLBF, 0); opera_dsp_init(); was = DSP;
    for(i = first; i < first + n && bad < 6; i++) {
        rs = i * 2654435761u | 1; for(k = 0; k < 5; k++) rnd();
        make(); if(getenv("VERBOSE")) printf("%d\n", i); if(!differs(false)) continue;
        for(k = LEN + 10; k >= 0; k--) { uint16_t w = prog[k]; prog[k] = 0x8380; if(!differs(false)) prog[k] = w; }  /* shorter: "sleep" earlier */
        for(k = 0; k < LEN + 10; k++) { uint16_t w = prog[k]; if(w == 0x8380) continue; prog[k] = 0x8000; if(!differs(false)) prog[k] = w; }
        printf("seed %d\n", i); for(k = 0; k < LEN + 10; k++) if(prog[k] != 0x8000 && prog[k] != 0x8380) {
            ITAG_t t; t.raw = prog[k]; printf("  %02x: %04x", k, prog[k]); if(!(prog[k] & 0x8000)) printf("  alu %d bs %d muxa %d muxb %d m2sel %d ops %d", t.aif.ALU, t.aif.BS, t.aif.MUXA, t.aif.MUXB, t.aif.M2SEL & 1, t.aif.NUMOPS); printf("\n"); }
        differs(true); bad++;
    }
    printf("%d programs, %d differ\n", i - first, bad); return bad != 0;
}
