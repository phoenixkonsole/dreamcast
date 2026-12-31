/* The machine as a whole: time, interrupts and who runs when. Takes the place of Opera's opera_3do.c.
 *
 * Opera looks at every clock after each 32 cycles. Here the ARM runs for some scan lines (of about 794 cycles), unless it
 * touches a register that starts something. Then the DSP makes its samples, the timers count, the lines are shown. When the ARM reads a timer in the middle of a line, machine_sync() brings the timers up to that cycle first. */
#include "machine.h"
#include "opera_3do.h"
#include "opera_arm.h"
#include "opera_arm_core.h"
#include "opera_clio.h"
#include "opera_clock.h"
#include "opera_diag_port.h"
#include "opera_dsp.h"
#include "opera_madam.h"
#include "opera_mem.h"
#include "opera_pbus.h"
#include "opera_region.h"
#include "opera_sport.h"
#include "opera_vdlp.h"
#include "opera_xbus.h"
#include "opera_xbus_cdrom_plugin.h"
#include "prng16.h"
#include "prng32.h"
#include <string.h>

extern int flagtime;
arm_core_t *opera_arm_core(void);
int32_t cpu_left;
uint32_t machine_line, machine_fields;
void (*machine_line_hook)(uint32_t line);
static opera_ext_interface_t g_host;
static int32_t g_run;      /* cpu_left when time was last counted */
static int32_t g_frac;     /* cycles (20.12) not yet given to the clocks */
static int32_t g_line_acc, g_sample_acc, g_timer_acc; /* 16.16 */
static int32_t g_per_line = 1 << 30;
static int g_field;

#define PAGES_SHOWN 75                                          /* 320 * 240 pixels, of 2 KB */
#define BUFFERS 8
int picture_late, pictures_left_out;
static uint32_t g_filled[16], g_drawn_at; static struct { uint32_t base, page; int out, begun; } g_picture[BUFFERS]; static int g_clean, g_turn;

static void reset_time(void) {
    g_clean = 0; memset(g_filled, 0, sizeof g_filled); memset(g_picture, 0, sizeof g_picture);
    cpu_left = g_run = g_frac = g_line_acc = g_sample_acc = g_timer_acc = 0; g_field = 0;
    opera_clock_reset(); opera_pbus_reset(); opera_sport_init();
}
int opera_3do_init(opera_ext_interface_t callback) {
    if(opera_mem_cfg() == DRAM_VRAM_UNSET) { if(opera_mem_init(DRAM_VRAM_STOCK)) return -1; }
    else opera_mem_rom_select(ROM1);
    g_host = callback;
    reset_time();
    opera_arm_init(); opera_vdlp_init(); opera_madam_init(); opera_xbus_init(xbus_cdrom_plugin);
    opera_clio_init(1); /* power on */
    opera_dsp_init(); opera_diag_port_init(-1);
    return 0;
}
void opera_3do_destroy(void) { opera_arm_destroy(); opera_xbus_destroy(); }
void opera_3do_soft_reset(void) { opera_arm_soft_reset(); opera_madam_soft_reset(); opera_dsp_soft_reset(); }
void opera_3do_dipir_reset(void) {
    opera_arm_soft_reset(); opera_madam_soft_reset(); opera_xbus_dipir_reset(); opera_clio_soft_reset(1); opera_dsp_soft_reset();
}

void machine_sync(void) {
    int32_t gone = g_run - cpu_left + g_frac, period; uint32_t whole = gone >> OPERA_ARM_CYCLE_SHIFT;
    g_run = cpu_left; g_frac = gone & (OPERA_ARM_CYCLE_ONE - 1);
    if(!whole) return;
    opera_clock_push_cycles(whole);
    g_line_acc += whole << 16; g_sample_acc += whole << 16; g_timer_acc += whole << 16;
    /* One round of the sixteen timers takes 64 ticks of 25 MHz and the slack, and the ARM has half that clock. */
    period = (64 + opera_clock_timer_slack()) << 15;
    if(g_timer_acc >= period) { uint32_t n = g_timer_acc / period; g_timer_acc -= n * period; opera_clio_timers_run(n); }
    if(g_line_acc >= g_per_line) opera_clio_vcnt_update(machine_line + g_line_acc / g_per_line - 1, g_field);     /* for a program that watches the lines go by */
}
void machine_break(void) {
    /* What is left of this run is given back: the loop below starts again from the line's own count. */
    machine_sync(); g_run = cpu_left = 0;
}

/* A program that asks again and again from the same place is waiting: the time in between passes at once. */
void machine_poll(uint64_t until) {
    static uint32_t pc[2]; static uint64_t at; uint64_t now = opera_clock_cpu_get_cycles(); const uint32_t here = opera_arm_core()->USER[15];
    if((pc[0] == here || pc[1] == here) && now - at < 400 && until > now) {      /* the system asks in two places */
        int32_t skip = cpu_left >> OPERA_ARM_CYCLE_SHIFT;
        if((uint64_t)skip > until - now) skip = until - now;
        if(skip > 0) { cpu_left -= skip << OPERA_ARM_CYCLE_SHIFT; machine_sync(); now = opera_clock_cpu_get_cycles(); }
    }
    if(pc[0] != here) { pc[1] = pc[0]; pc[0] = here; }
    at = now;
}

/* Lines are taken together, up to SLICE of them, but never beyond one that has an interrupt at its end. */
#define SLICE 6
void opera_3do_process_frame(void) {
    const uint32_t lines = opera_region_scanlines();
    const int32_t per_sample = opera_clock_sample_cycles_1616();
    g_per_line = opera_clock_line_cycles_1616();
    if(flagtime) flagtime--;
    for(machine_line = 0; machine_line < lines; ) {
        uint32_t last = machine_line + SLICE - 1, v0 = opera_clio_line_vint0(), v1 = opera_clio_line_vint1();
        if(last >= lines) last = lines - 1;
        if(v0 >= machine_line && v0 < last) last = v0;
        if(v1 >= machine_line && v1 < last) last = v1;
        int32_t due = (int32_t)(last - machine_line + 1) * g_per_line - g_line_acc;
        if(due > 0) {
            int32_t want = (due + 15) >> (16 - OPERA_ARM_CYCLE_SHIFT);
            opera_madam_cel_tick();
            cpu_left += want; g_run += want;
            cpu_run();
            machine_sync();
        }
        while(g_sample_acc >= per_sample) { g_sample_acc -= per_sample; g_host(EXT_DSP_TRIGGER, NULL); }
        while(g_line_acc >= g_per_line && machine_line < lines) {
            g_line_acc -= g_per_line;
            opera_clio_vcnt_update(machine_line, g_field);
            if(machine_line_hook) machine_line_hook(machine_line); else opera_vdlp_process_line(machine_line);
            if(machine_line == v0) opera_clio_fiq_generate(1 << 0, 0);
            if(machine_line == v1) opera_clio_fiq_generate(1 << 1, 0);
            machine_line++;
        }
        opera_xbus_tick();
    }
    g_field = !g_field; machine_fields++;
}

/* A program that fills its whole buffer before it draws into it owes nothing to what was there. If eight pictures in a row began that way
 * and the Dreamcast is behind, the cels of the next one are not drawn and the screen keeps the picture before. The program notices nothing.
 * Which buffers there are is known from what the screen showed so far; a program may draw into parts of one. */
static int filled(uint32_t p) { return g_filled[p >> 5 & 15] >> (p & 31) & 1; }
static int unclean(void) { if(g_clean > 0) g_clean = 0; return 0; }
void picture_page(uint32_t page, int from, int whole) {
    if(whole) g_filled[page >> 5 & 15] |= 1u << (page & 31); else unclean();
    if(from >= 0) for(int i = 0; i < BUFFERS; i++) if(g_picture[i].out && (uint32_t)from - g_picture[i].page < PAGES_SHOWN) g_clean = -1000;      /* it wanted to use what was not drawn */
}
int picture_left_out(uint32_t base) {
    uint32_t p, n = 0, first = (base & 0xFFFFF) >> 11; int i;
    if(base < 0x200000) return 0;
    for(i = 0; i < BUFFERS && !(g_picture[i].base && base >= g_picture[i].base && base < g_picture[i].base + PAGES_SHOWN * 2048); i++);
    if(i == BUFFERS) return 0;                                  /* a picture that is used later, or a buffer not seen yet */
    if(!filled(first)) return g_picture[i].begun ? g_picture[i].out : unclean();
    for(p = 0; p < PAGES_SHOWN; p++) n += filled(g_picture[i].page + p);
    if(n < PAGES_SHOWN) return g_picture[i].begun = g_picture[i].out = 0, unclean();
    for(p = 0; p < PAGES_SHOWN; p++) g_filled[(g_picture[i].page + p) >> 5 & 15] &= ~(1u << ((g_picture[i].page + p) & 31));
    g_clean++; g_picture[i].begun = 1;
    g_picture[i].out = g_clean > 8 && picture_late > 0 && machine_fields - g_drawn_at < (picture_late > 6 ? 5u : 3u);
    if(g_picture[i].out) pictures_left_out++; else g_drawn_at = machine_fields;
    return g_picture[i].out;
}
int picture_shown(uint32_t base, int first) {
    for(int i = 0; i < BUFFERS; i++) if(g_picture[i].base == base) return !g_picture[i].out;
    if(first && base >= 0x200000) { int i = g_turn++ % BUFFERS; memset(&g_picture[i], 0, sizeof g_picture[i]); g_picture[i].base = base; g_picture[i].page = (base & 0xFFFFF) >> 11; }
    return 1;
}

/* The whole machine as a row of bytes, the same on the PC and on the Dreamcast. */
static uint32_t memory_state_size(void) { return 0x300000 + NVRAM_SIZE; }
static uint32_t memory_state_save(void *to) { memcpy(to, DRAM, 0x300000); memcpy((uint8_t *)to + 0x300000, NVRAM, NVRAM_SIZE); return memory_state_size(); }
static uint32_t memory_state_load(const void *from, uint32_t n) {
    if(n < memory_state_size()) return 0;
    memcpy(DRAM, from, 0x300000); memcpy(NVRAM, (const uint8_t *)from + 0x300000, NVRAM_SIZE); return memory_state_size();
}
#define PARTS(X) X(opera_arm) X(opera_clio) X(opera_clock) X(opera_dsp) X(opera_madam) X(memory) X(opera_sport) X(opera_vdlp) X(opera_xbus)
uint32_t machine_state_size(void) {
    uint32_t n = 40;
    #define X(P) n += P##_state_size();
    PARTS(X)
    #undef X
    return n;
}
uint32_t machine_state_save(void *to) {
    uint8_t *d = to; int32_t h[10] = { 0x334F4431, g_field, g_frac, g_line_acc, g_sample_acc, g_timer_acc, prng16_state_get(), prng32_state_get(), machine_fields, cpu_left };
    memcpy(d, h, 40); d += 40;
    #define X(P) d += P##_state_save(d);
    PARTS(X)
    #undef X
    return d - (uint8_t *)to;
}
int machine_state_load(const void *from, uint32_t n) {
    const uint8_t *s = from, *e = s + n; int32_t h[10]; uint32_t k;
    if(n < 40) return -1;
    memcpy(h, s, 40); s += 40; if(h[0] != 0x334F4431) return -1;
    #define X(P) if(!(k = P##_state_load(s, e - s))) return -2; s += k;
    PARTS(X)
    #undef X
    g_field = h[1]; g_frac = h[2]; g_line_acc = h[3]; g_sample_acc = h[4]; g_timer_acc = h[5]; prng16_state_set(h[6]); prng32_state_set(h[7]); machine_fields = h[8]; g_run = cpu_left = h[9];
    machine_code_written(0, 0x300000); g_clean = 0; memset(g_filled, 0, sizeof g_filled); memset(g_picture, 0, sizeof g_picture);
    return 0;
}
