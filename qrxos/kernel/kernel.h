/* Shared by the kernel's files only. */
#ifndef QRX_KERNEL_H
#define QRX_KERNEL_H
#include <kos.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include "qrx/qrx.h"

/* the colours of QRX OS One's shell (tools/armithlon/desktop/qrx_shell.c) */
#define SH_BG       0x0F172A
#define SH_BAR      0x111827
#define SH_PANEL    0x1E293B
#define SH_PANEL2   0x273449
#define SH_HOVER    0x334155
#define SH_TEXT     0xE2E8F0
#define SH_DIM      0x94A3B8
#define SH_ACCENT   0x3B82F6
#define SH_ACCENT2  0x60A5FA
#define SH_GOOD     0x22C55E
#define SH_WARN     0xF59E0B
#define SH_BAD      0xEF4444
#define C(x) QRX_HEX(x)

#define BAR_H 32
#define TITLE_H 20

/* video.c */
void video_init(void);
void video_frame(void);
void video_dirty(void);
int  video_load_wallpaper(const char *path);
void video_no_wallpaper(void);
int  video_lend_wallpaper(void);
void video_wallpaper_back(void);
const char *video_cable_text(void);
void video_free_later(void *tex);
QWin *video_whole(void);                /* the window that has the whole screen */
int qwin_new_backing(QWin *w);
int terminal_gives(void);                /* no memory: terminals behind such a window let go of their pictures */
void qwin_drop_picture(QWin *w);         /* what it shows comes from elsewhere from now on */
int sheet_free_now(void *tex);
extern int hg_debug;
int qrx_trylock(int ms);
int video_owner(void);
void proc_watch(void);
void proc_profile(int second);
int hg_pending(void);                     /* qhg.c: triangles of the Windows programs */
int  hg_direct(int blocked, int dirty);     /* dirty: something above it changed */
void video_flush(void);
void video_overlays(QWin *w);
int hg_windows(void);
void hg_window_gone(QWin *w);
void hg_proc_gone(QProc *p);
void qflat_proc_gone(QProc *p);
void *sheet_alloc(int w, int h);          /* a picture in texture memory, video_free_later() frees it */
#define SHEET_PITCH 640
uint32_t video_sheet_free(void);
void video_overscan(int percent);
extern int video_overscan_pct, video_frames, video_gl_busy;
extern QWin *wm_top, *wm_bottom, *wm_active;
extern int wm_mx, wm_my;
extern unsigned wm_buttons;
typedef struct { float x, y, w, h; } FRectf;
extern int expo_on;                       /* the overview is shown */
extern float expo_t;                      /* 0..1 */
int  expo_rect(QWin *w, FRectf *r);
extern QWin *peek_win;                    /* preview above the taskbar */
extern int peek_x;
void wm_draw_frame(QWin *w);
QWin *wm_at(int x, int y);
int  wm_listed(QWin *w);                  /* has a button in the taskbar */
/* input.c */
void input_init(void);
void input_poll(void);
extern int input_have_mouse, input_have_kbd, input_have_pad;
void serial_write(const char *s);
void proc_prof(int show);
size_t qrx_fread(void *p, size_t size, size_t n, FILE *f);
extern int input_kbd_region, input_debug;
int  input_char(int key, unsigned mods);
void input_key(int key, int down, int rep, unsigned kmods, int hot);
void input_button(int b, int down);
void input_moved(void);
void input_wheel(int n);
/* pad.c */
void pad_poll(void);
void pad_help(void);                      /* what the buttons do */
void pad_keyboard(void);                  /* the keyboard on the screen, on and off */
extern int pad_pointer;
int  shell_by_keys(const QWin *w);        /* a window of the desktop where arrow keys choose: 1 the menu, 2 files */
void shell_home_first(void);
/* draw.c */
int draw_init(void);
/* sound.c */
void sound_init(void);
extern int sound_voices;
/* net.c */
enum { NET_OFF, NET_DIALING, NET_LOGIN, NET_UP, NET_FAILED };
extern volatile int net_state;
extern char net_text[96];
extern int net_rate;
typedef struct { char number[40], user[48], pass[48], dns[20]; int blind; } NetCfg;
extern NetCfg net_cfg;
void net_start(void);                     /* looks for a broadband adapter in the background */
void net_dial(void);
void net_hangup(void);
int  net_http_get(const char *url, FILE *out, char *err, int errn);
/* proc.c / loader.c */
typedef struct QAlloc { struct QAlloc *next, *prev; uint32_t size; /* the upper 8 bits: padding / 16 */ struct QProc *p; } QAlloc;
struct QProc {
    struct QProc *next;
    int id;
    char name[48], kind[12];
    char path[256];
    char *args, *args0;                   /* cut into words by run(); as given */
    QConsole *con;
    kthread_t *thd;
    void *image;
    uint32_t image_size;
    int (*entry)(int, char **);
    void (**ctors)(void), (**inits)(void);
    int nctors, ninits;
    jmp_buf quit;
    int code;
    volatile int done, broken, waited, killed;
    semaphore_t sem;
    QAlloc mem;
    uint32_t mem_used; int mem_told;
    int (*give)(size_t n); struct kthread *giver;               /* qrx_low_memory */
    void *aros;                           /* struct Process of the AROS API */
    void (*on_break)(struct QProc *);
    void (*on_exit)(struct QProc *);
    char cwd[256];
    FILE *files[24]; void *fbuf[24];
    int fds[24];
    kthread_t *threads[16];
    FILE *std, *in;                       /* stdout and stderr, stdin: the console */
};
QProc *proc_current(void);
extern QProc *proc_list;
void proc_init(void);
void proc_reap(void);
int  loader_load(QProc *p, const char *path, char *err, int errn);
void *qrx_malloc(size_t n);
void qrx_free(void *p);
void sound_proc_gone(QProc *p);
void midi_init(void);
void midi_proc_gone(QProc *p);
int midi_play_file(const char *path);
void video_proc_gone(QProc *p);
typedef struct { const char *name; void *addr; } QExport;
extern const QExport qrx_exports[];
extern const int qrx_nexports;
/* console.c */
struct QConsole {
    QWin *win;                            /* NULL until something is written, with lazy */
    int lazy, cols, rows, cx, cy, sy0, sy1;
    uint16_t *cell;                       /* character, 4 bits of colour, 3 of background, bold */
    uint8_t *dirty;
    int attr, saved_x, saved_y, cursor;
    int esc, npar, par[8], priv;
    int raw, closing, eof, ended, prompt;        /* prompt: the shell waits for a command */
    char in[512];
    volatile int ih, it;
    char line[256];
    int llen, lpos, lx, ly;
    char *hist[16];
    int nhist, hpos;
    char cwd[256];
    char title[64], path[256], *args;
    QProc *running;
    mutex_t lock;
    semaphore_t sem;
    int blink;
};
void qcon_clear(QConsole *c);
QConsole *qcon_new(void);
void qcon_free(QConsole *c);
QWin *terminal_open(const char *cmd);
QWin *terminal_run(const char *title, const char *path, const char *args);
void terminal_tick(void);
int  terminal_ended(const QWin *w);       /* only waits for Return */
int  shell_command(QConsole *c, char *line, char *cwd, int cwdn);   /* cmds.c */
/* shell.c */
void shell_init(void);
void shell_tick(void);
int  shell_hotkey(const QEvent *e);
void *sheet_last(int w, int h);
int  pad_room_gone(void);                /* gives back the texture memory kept for the controller's menus */
int  shell_home(void);                   /* 0: no memory for the menu */
void shell_overview(int on);
void shell_error(const char *title, const char *text);
void open_files(const char *path);
void open_settings(int page);
void open_about(void);
void open_tasks(void);
void open_file(const char *path);         /* what a double click does */
/* settings kept on a VMU */
typedef struct {
    char magic[8];
    int volume, mute, overscan, wallpaper, kbd_layout, mouse_speed, swap_buttons;
    NetCfg net;
} QSettings;
extern QSettings cfg;
void cfg_load(void);
int  cfg_save(void);
void cfg_apply(void);
#endif
