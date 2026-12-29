/* AmigaOS 3.x programs on the Dreamcast: what QRXOS3 takes from parts that are not built here
 * (PowerPC, MUI, Reggae), and the chip registers. */
#include <stdio.h>
#include <math.h>
#include "qrx_mos.h"
#include "qrx_vorbis.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

/* ---- $BFD000-$BFEFFF (CIAs) and $DFF000-$DFF5FF (custom chips) lie far above the program's
 * memory: a small copy that the CPU and the runtime read and write instead */
static uint8_t chips[0x2600];
static uint64_t us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u; }
uint8_t *qrx_dc_chip(uint32_t a, uint32_t n)
{
    if (a - 0xBFD000u < 0x2000u && a - 0xBFD000u + n <= 0x2000u) return chips + (a - 0xBFD000u);
    if (a - 0xDFF000u < 0x600u && a - 0xDFF000u + n <= 0x600u) {
        uint8_t *p = chips + 0x2000 + (a - 0xDFF000u);
        if (a - 0xDFF004u < 4u) {                       /* the beam now: 312 lines, 50 pictures a second */
            uint32_t t = (uint32_t)(us() % 40000u), l = t % 20000u * 312u / 20000u, h = t % 64u * 227u / 64u;
            uint8_t *b = chips + 0x2004;
            b[0] = t < 20000u ? 0x80 : 0; b[1] = (uint8_t)(l >> 8); b[2] = (uint8_t)l; b[3] = (uint8_t)h;
        }
        return p;
    }
    if (a - 0xDC0000u < 0x40u && a - 0xDC0000u + n <= 0x40u) {      /* the battery clock: a digit per long word */
        static uint8_t clock[0x40];
        time_t now = time(NULL);
        struct tm *t = localtime(&now);
        int v[7] = { t->tm_sec, t->tm_min, t->tm_hour, t->tm_mday, t->tm_mon + 1, t->tm_year % 100, t->tm_wday }, i;
        for (i = 0; i < 6; i++) { clock[i * 8 + 3] = (uint8_t)(v[i] % 10); clock[i * 8 + 7] = (uint8_t)(v[i] / 10); }
        clock[51] = (uint8_t)v[6]; clock[63] = 4;
        return clock + (a - 0xDC0000u);
    }
    if (a >= 0xA00000u && a + n <= 0x1000000u) {        /* the Kickstart's version; elsewhere nothing answers */
        static const uint8_t rom[16] = { 0x11, 0x14, 0x4E, 0xF9, 0, 0xF8, 0, 0xD2, 0, 0, 0xFF, 0xFF, 0, 47, 0, 96 };
        static uint8_t none[16];
        memset(none, 0, sizeof none);
        if ((a & 0xFFFFFu) >= 0x80000u && (a & 0x7FFFFu) + n <= 16u) memcpy(none, rom + (a & 0x7FFFFu), n);
        return none;
    }
    return NULL;
}

/* ---- PowerPC: none */
int64_t qrx_ppc_tb_offset;
uint64_t qrx_ppc_host_tb(void) { return us() * 33u; }
void qrx_ppc_init(qrx_ppc_t *p, uint8_t *mem, uint32_t size) { memset(p, 0, sizeof *p); p->mem.data = mem; p->mem.size = size; }
qrx_ppc_status_t qrx_ppc_run(qrx_ppc_t *p, uint32_t n) { (void)n; p->fault_addr = p->cpu.pc; return QRX_PPC_FAULT; }
qrx_ppc_status_t qrx_ppc_run_door(qrx_ppc_t *p, uint32_t n) { return qrx_ppc_run(p, n); }
int qrx_ppc_door_active(void) { return 0; }
void qrx_ppc_door_flush(void) { }
void qrx_ppc_door_invalidate(uint32_t a, uint32_t n) { (void)a; (void)n; }
void qrx_ppc_door_fast(void *f) { (void)f; }

/* ---- MUI, Reggae, ixemul, xadmaster: none */
uint32_t qrx_mos_mui_sigmask(qrx_mos_t *m) { (void)m; return 0; }
int64_t qrx_mos_mui_timer_ms(qrx_mos_t *m) { (void)m; return -1; }
void qrx_mos_mui_timer_wake(qrx_mos_t *m) { (void)m; }
void qrx_mos_mui_got(qrx_mos_t *m, uint32_t g) { (void)m; (void)g; }
void qrx_mos_mui_cleanup(qrx_mos_t *m) { (void)m; }
int qrx_mos_mui_poll(qrx_mos_t *m) { (void)m; return 0; }
uint32_t qrx_mos_mui_process_entry(qrx_mos_t *m) { (void)m; return 0; }
uint32_t qrx_mos_boopsi_dispatch(qrx_mos_t *m, uint32_t c, uint32_t o, uint32_t g) { (void)m; (void)c; (void)o; (void)g; return 0; }
uint64_t qrx_mos_reggae_pump(qrx_mos_t *m) { (void)m; return 0; }
void qrx_mos_reggae_cleanup(qrx_mos_t *m) { (void)m; }
void qrx_mos_ixemul_init(qrx_mos_t *m, uint32_t b, uint32_t i) { (void)m; (void)b; (void)i; }
void qrx_mos_xad_init(qrx_mos_t *m) { (void)m; }
const qrx_mos_func_t *qrx_mos_direct_func(const char *lib, int32_t lvo) { (void)lib; (void)lvo; return NULL; }

/* ---- AmigaOS 4's outline fonts, Maggie: none */
int qrx_os4_font_text() { return 0; }
unsigned qrx_os4_font_length() { return 0; }
int gethostname(char *n, size_t k) { snprintf(n, k, "dreamcast"); return 0; }
void qrx_os3_maggie_reset(void) { }

/* ---- Ogg Vorbis: none */
qrx_vorbis_t *qrx_vorbis_open(const uint8_t *d, size_t n) { (void)d; (void)n; return NULL; }
void qrx_vorbis_info(qrx_vorbis_t *v, int *c, int *r) { (void)v; *c = 2; *r = 44100; }
int qrx_vorbis_read(qrx_vorbis_t *v, int16_t *f, int n) { (void)v; (void)f; (void)n; return 0; }
void qrx_vorbis_close(qrx_vorbis_t *v) { (void)v; }
void qrx_vorbis_rewind(qrx_vorbis_t *v) { (void)v; }

/* ---- the C library's rest */
long telldir(void *d) { (void)d; return 0; }
void seekdir(void *d, long p) { (void)d; (void)p; }
int atexit(void (*f)(void)) { (void)f; return 0; }
int unsetenv(const char *n) { (void)n; return 0; }
void (*signal(int s, void (*f)(int)))(int) { (void)s; (void)f; return 0; }
double atanh(double x) { return 0.5 * log((1 + x) / (1 - x)); }
FILE *tmpfile(void)                                     /* stays on the RAM disk until the system ends */
{
    static int n;
    char name[32];
    snprintf(name, sizeof name, "/ram/os3tmp%d", n++ & 15);
    return fopen(name, "w+b");
}
/* one processor: 64-bit atomics are plain ones with the scheduler held */
void Forbid(void);
void Permit(void);
uint64_t dc_load8(const volatile void *p, int o) __asm__("___atomic_load_8");
void dc_store8(volatile void *p, uint64_t v, int o) __asm__("___atomic_store_8");
uint64_t dc_add8(volatile void *p, uint64_t v, int o) __asm__("___atomic_fetch_add_8");
_Bool dc_cas8(volatile void *p, void *e, uint64_t v, _Bool w, int a, int b) __asm__("___atomic_compare_exchange_8");
uint64_t dc_load8(const volatile void *p, int o) { uint64_t r; (void)o; Forbid(); r = *(const volatile uint64_t *)p; Permit(); return r; }
void dc_store8(volatile void *p, uint64_t v, int o) { (void)o; Forbid(); *(volatile uint64_t *)p = v; Permit(); }
uint64_t dc_add8(volatile void *p, uint64_t v, int o) { uint64_t r; (void)o; Forbid(); r = *(volatile uint64_t *)p; *(volatile uint64_t *)p = r + v; Permit(); return r; }
_Bool dc_cas8(volatile void *p, void *e, uint64_t v, _Bool w, int a, int b)
{
    uint64_t r;
    (void)w; (void)a; (void)b;
    Forbid();
    r = *(volatile uint64_t *)p;
    if (r == *(uint64_t *)e) { *(volatile uint64_t *)p = v; Permit(); return 1; }
    Permit();
    *(uint64_t *)e = r;
    return 0;
}

/* ---- BOOPSI objects (the original has them with MUI): NewObject() finds no class */
uint32_t qrx_mos_boopsi_newobject(qrx_mos_t *m) { (void)m; return 0; }
uint32_t qrx_mos_boopsi_dispose(qrx_mos_t *m) { (void)m; return 0; }
uint32_t qrx_mos_boopsi_setattrs(qrx_mos_t *m) { (void)m; return 0; }
uint32_t qrx_mos_boopsi_getattr(qrx_mos_t *m) { (void)m; return 0; }
int qrx_mos_mui_active(qrx_mos_t *m) { (void)m; return 0; }
