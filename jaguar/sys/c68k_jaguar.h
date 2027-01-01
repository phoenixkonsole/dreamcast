/* How C68K reaches the memory of the Jaguar, included by c68kmac.inc. */
extern u8 *jag_ram, *jag_rom; extern u32 jag_rom_size;
extern u32 bus_r8(u32 a, int who), bus_r16(u32 a, int who);
extern void bus_w8(u32 a, u32 v, int who), bus_w16(u32 a, u32 v, int who);
extern int cpu_waited, cpu_waits(u32 pc, s32 by);
extern u8 cpu_code[]; extern void cpu_code_changed(u32 a, u32 n);
#define C68K_CODE(a) if (__builtin_expect(cpu_code[(a) >> 8 & 0x1FFF], 0)) cpu_code_changed(a, 2)
/* a short loop back that only looks at something: the rest of the slice cannot change what it sees */
#define HUNT(D, N) if ((s32)(D) < 0 && (s32)(D) >= -24 && cpu_waits(PC - CPU->BasePC, D)) { if (CCnt > 0) { cpu_waited = CCnt; CCnt = 0; } }
#define C68K_IN_RAM(A) (!((A) & 0xE00000))
static __attribute__((noinline, unused)) u32 C68K_RB(u32 a) { return C68K_IN_RAM(a) ? jag_ram[(a & 0x1FFFFF) ^ 1] : bus_r8(a, 0); }
static __attribute__((noinline, unused)) u32 C68K_RW(u32 a) { return C68K_IN_RAM(a) ? *(u16 *)(jag_ram + (a & 0x1FFFFE)) : bus_r16(a, 0); }
static __attribute__((noinline, unused)) void C68K_WB(u32 a, u32 d) { if (C68K_IN_RAM(a)) { a &= 0x1FFFFF; jag_ram[a ^ 1] = d; C68K_CODE(a); } else bus_w8(a, d, 0); }
static __attribute__((noinline, unused)) void C68K_WW(u32 a, u32 d) { if (C68K_IN_RAM(a)) { a &= 0x1FFFFE; *(u16 *)(jag_ram + a) = d; C68K_CODE(a); } else bus_w16(a, d, 0); }
static __attribute__((noinline, unused)) u32 C68K_RL(u32 a) { if (C68K_IN_RAM(a)) { u16 *p = (u16 *)(jag_ram + (a & 0x1FFFFE)); return (u32)p[0] << 16 | p[1]; } u32 h = bus_r16(a, 0); return h << 16 | bus_r16(a + 2, 0); }
static __attribute__((noinline, unused)) void C68K_WL(u32 a, u32 d) { if (C68K_IN_RAM(a)) { a &= 0x1FFFFE; u16 *p = (u16 *)(jag_ram + a); p[0] = d >> 16; p[1] = d; C68K_CODE(a); C68K_CODE(a + 2); } else { bus_w16(a, d >> 16, 0); bus_w16(a + 2, d, 0); } }
