/* QRX OS One for the Sega Dreamcast. */
#include "kernel.h"
#include <arch/arch.h>
#include <string.h>

KOS_INIT_FLAGS(INIT_DEFAULT);
extern void aros_init(void);

int main(void)
{
    uint32_t f, t, v;
    dbgio_dev_select("scif");
    video_init();
    draw_init();
    proc_init();
    cfg_load();
    sound_init();
    midi_init();
    input_init();
    aros_init();
    shell_init();
    cfg_apply();
    qrx_meminfo(&f, &t, &v);
    qrx_log("QRX OS One is up: %lu KB free, %lu KB of video memory", (unsigned long)f / 1024, (unsigned long)v / 1024);
#ifdef QRX_ALIGN
    { extern int align_selftest(void); align_selftest(); }
#endif
    thd_set_prio(thd_current, 8);                       /* before the programs, after the mixer */
    net_start();
    {   /* tests and special discs: commands run at the start */
        FILE *a = fopen("/cd/Startup", "r");
        char l[256];
        if (a) { while (fgets(l, sizeof l, a)) if (l[0] > ' ' && l[0] != ';') { l[strcspn(l, "\r\n")] = 0; if (!strcmp(l, "debug")) input_debug = hg_debug = 1, proc_watch(); else if (!strncmp(l, "profile ", 8)) proc_profile(atoi(l + 8)); else terminal_open(l); } fclose(a); }
    }
    for (;;) {
        uint32_t t0 = qrx_ms(), d;
        input_poll();
        proc_reap();
        shell_tick();
        terminal_tick();
        video_frame();
        d = qrx_ms() - t0;
        if (d < 16) thd_sleep(16 - d);                  /* the programs get what is left */
        else thd_sleep(1);
    }
}
