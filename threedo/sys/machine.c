/* The machine as a whole: time, interrupts and who runs when. Takes the place of Opera's opera_3do.c.
 *
 * Opera looks at every clock after each 32 cycles. Here the ARM runs for a whole scan line (about 794 cycles), unless it
 * touches a register that starts something. Then the DSP makes its two or three samples, the timers count, the next line
 * begins. When the ARM reads a timer in the middle of a line, machine_sync() brings the timers up to that cycle first. */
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

extern int flagtime;
int32_t cpu_left;
uint32_t machine_line, machine_fields;
void (*machine_line_hook)(uint32_t line);
static opera_ext_interface_t g_host;
static int32_t g_run;      /* cpu_left when time was last counted */
static int32_t g_frac;     /* cycles (20.12) not yet given to the clocks */
static int32_t g_line_acc, g_sample_acc, g_timer_acc; /* 16.16 */
static int g_field, g_syncing;

static void reset_time(void) {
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
}
void machine_break(void) {
    /* What is left of this run is given back: the loop below starts again from the line's own count. */
    machine_sync(); g_run = cpu_left = 0;
}

void opera_3do_process_frame(void) {
    uint32_t lines = opera_region_scanlines();
    int32_t per_line = opera_clock_line_cycles_1616(), per_sample = opera_clock_sample_cycles_1616();
    if(flagtime) flagtime--;
    for(machine_line = 0; machine_line < lines; ) {
        if(g_line_acc < per_line) {
            int32_t want = (per_line - g_line_acc + 15) >> (16 - OPERA_ARM_CYCLE_SHIFT);
            opera_madam_cel_tick();
            cpu_left += want; g_run += want;
            cpu_run();
            machine_sync();
        }
        while(g_sample_acc >= per_sample) { g_sample_acc -= per_sample; g_host(EXT_DSP_TRIGGER, NULL); }
        if(g_line_acc >= per_line) {
            g_line_acc -= per_line;
            opera_clio_vcnt_update(machine_line, g_field);
            if(machine_line_hook) machine_line_hook(machine_line); else opera_vdlp_process_line(machine_line);
            if(machine_line == opera_clio_line_vint0()) opera_clio_fiq_generate(1 << 0, 0);
            if(machine_line == opera_clio_line_vint1()) opera_clio_fiq_generate(1 << 1, 0);
            machine_line++;
        }
        opera_xbus_tick();
    }
    g_field = !g_field; machine_fields++;
}
