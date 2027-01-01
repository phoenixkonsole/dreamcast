/* The 68EC020: Musashi on the PC; on the Dreamcast the recompiler (jit.c), and Musashi for what is rare. */
#include "cd32.h"
#include "m68k.h"
void m68k_cd32_run(void); void m68k_cd32_ipl(int level);
extern uint8_t *rom, *ext;
#define top cs.top
/* what an access to the chip memory costs more than Musashi's tables say, in CPU cycles */
#ifndef SLOW
#define SLOW 2
#endif
unsigned int m68k_read_memory_8(unsigned int a) { if (a < top) { cpu_left -= SLOW; return ram[a]; } return bus_r(a, 0); }
unsigned int m68k_read_memory_16(unsigned int a) { if (a < top && !(a & 1)) { cpu_left -= SLOW; return rd16(ram + a); } return bus_r(a, 1); }
unsigned int m68k_read_memory_32(unsigned int a) { if (a < top && !(a & 1)) { cpu_left -= SLOW; return rd32(ram + a); } return bus_r(a, 2); }
void m68k_write_memory_8(unsigned int a, unsigned int v) { if (a < top) { cpu_left -= SLOW; ram[a] = (uint8_t)v; mem_dirty(a, 1); } else bus_w(a, v, 0); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { if (a < top && !(a & 1)) { cpu_left -= SLOW; wr16(ram + a, v); mem_dirty(a, 2); } else bus_w(a, v, 1); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { if (a < top && !(a & 1)) { cpu_left -= SLOW; wr32(ram + a, v); mem_dirty(a, 4); } else bus_w(a, v, 2); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }

#ifdef CD32_JIT
void m68k_from_state(void); void m68k_to_state(void); void m68k_cd32_step(void); void m68k_cd32_check(void); void m68k_cd32_table(void);
int m68k_cd32_wants(void), m68k_cd32_stopped(void), m68k_cd32_trap(int slow);
extern uint8_t m68k_cycles[0x10000];
#undef top
#include "jit.h"
#define top cs.top
void code_written(uint32_t a, uint32_t n) { j68_written(a, n); }
void cpu_drop(void) { if (j68.map) j68_drop(); }
#else
void code_written(uint32_t a, uint32_t n) { (void)a; (void)n; }
void jit_trim(void) {}
void cpu_drop(void) { }
#endif
uint8_t *code_map;
void cpu_reset(void)
{
    static int once;
    if (!once) m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68EC020);
#ifdef CD32_JIT
    if (!once) { m68k_cd32_table(); j68_init(); }
#endif
    once = 1;
    cpu_top(CHIP_SIZE);
    /* the first two words come from the ROM, which lies over the memory at a reset */
    { uint8_t keep[8]; memcpy(keep, ram, 8); memcpy(ram, rom, 8); m68k_pulse_reset(); memcpy(ram, keep, 8); }
#ifdef CD32_JIT
    m68k_to_state();
#endif
}
void cpu_top(uint32_t n) { top = n - 4; cpu_drop(); }
#ifdef CD32_JIT
void cpu_run(void)
{
    if (m68k_cd32_wants() || m68k_cd32_stopped()) {
        m68k_from_state(); m68k_cd32_check(); m68k_to_state();
        if (m68k_cd32_stopped()) { if (cs.left > 0) cs.left = 0; return; }
    }
    j68_run();
}
#else
void cpu_run(void) { m68k_cd32_run(); }
#endif
void cpu_ipl(int l) { poll_irq(); m68k_cd32_ipl(l); }
#ifdef CD32_JIT
uint32_t cpu_at(void) { return cs.pc; }
#else
uint32_t cpu_at(void) { return m68k_get_reg(NULL, M68K_REG_PPC); }
#endif
uint32_t cpu_pc(void) { return cs.pc; }
uint32_t cpu_reg(int i) { return cs.r[i]; }
void cpu_state_(state_fn *f, int load)
{
    static uint8_t rest[1024]; uint32_t n = m68k_context_size();
    if (n > sizeof rest) return;
    S_(cs); m68k_get_context(rest); f(rest, n);
    if (load == 2) { m68k_set_context(rest); cpu_drop(); }
}
