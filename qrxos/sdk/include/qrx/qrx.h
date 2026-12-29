/* QRX OS One for Dreamcast: the kernel's own API (windows, events, sound, consoles, programs).
 *
 * The AROS API (proto/exec.h, proto/intuition.h, ...) is built on these calls, and so are the
 * backends of the Windows, Linux and AmigaOS 3.x runtimes. Everything here is C and is bound by
 * name when a program is loaded (kernel/loader.c). */
#ifndef QRX_QRX_H
#define QRX_QRX_H
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#ifdef __cplusplus
extern "C" {
#endif

#define QRX_SCREEN_W 640
#define QRX_SCREEN_H 480
#define QRX_RGB(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define QRX_HEX(c) QRX_RGB(((c) >> 16) & 255, ((c) >> 8) & 255, (c) & 255)

/* ------------------------------------------------------------------ events */
enum { QEV_NONE, QEV_MDOWN, QEV_MUP, QEV_MMOVE, QEV_WHEEL, QEV_KDOWN, QEV_KUP, QEV_CLOSE,
       QEV_ACTIVE, QEV_INACTIVE, QEV_RESIZE, QEV_TICK, QEV_LEAVE };
enum { QMOD_SHIFT = 1, QMOD_CTRL = 2, QMOD_ALT = 4, QMOD_CAPS = 8, QMOD_META = 16 };
enum { QBTN_LEFT = 1, QBTN_RIGHT = 2, QBTN_MIDDLE = 3 };
typedef struct QEvent {
    uint8_t type, button, mods, repeat;
    int16_t x, y;           /* window coordinates, the frame included */
    int16_t key;            /* USB HID usage */
    uint16_t ch;            /* Latin-1 character, 0 for none */
    uint32_t ms;
} QEvent;

/* ------------------------------------------------------------------ windows */
enum { QWF_BORDERLESS = 1, QWF_TOPMOST = 2, QWF_NOFOCUS = 4, QWF_RESIZE = 8, QWF_NOCLOSE = 16,
       QWF_DESKTOP = 32, QWF_SHELL = 64, QWF_HIDDEN = 128, QWF_NOBACKING = 256, QWF_NODRAG = 512,
       QWF_FULLSCREEN = 1024, QWF_SCALED = 2048, QWF_NODEPTH = 4096,
       QWF_POPUP = 8192 /* menus: no frame, no focus, not in the taskbar */ };
struct QProc;
struct QConsole;
typedef struct QBitmap { uint16_t *pix; int w, h, pitch; /* pixels */ } QBitmap;
typedef struct QWin {
    struct QWin *above, *below;
    int x, y, w, h;                     /* the whole window */
    int bl, bt, br, bb;                 /* the frame */
    uint32_t flags;
    int minimized, active;
    uint8_t alpha;
    char title[64];
    QBitmap bm;                         /* NULL pix with QWF_NOBACKING */
    void *tex;                          /* PowerVR memory, tex_pitch x h */
    int tex_pitch, tex_h;
    int dx0, dy0, dx1, dy1;             /* changed since the last upload */
    int min_w, min_h;
    int src_w, src_h;                   /* QWF_SCALED: the picture inside, stretched to w x h */
    void *gl;                           /* 3D picture shown in the client area, see qgl.h */
    int gl_w, gl_h;
    struct QProc *proc;
    int (*handler)(struct QWin *w, const QEvent *e);    /* runs on the desktop's thread */
    void *user;
    uint32_t icon;                      /* accent colour in the taskbar */
    /* queue of programs without a handler */
    QEvent q[48];
    volatile int qh, qt;
    void (*notify)(struct QWin *w);     /* an event was queued (any thread) */
    uint32_t ms2d;                      /* when something was drawn here without 3D */
    int pad;                            /* the controller: 1 is the pointer, 2 is keys, 0 as it fits */
} QWin;

QWin *qwin_open(int x, int y, int cw, int ch, const char *title, uint32_t flags);   /* cw x ch inside; x < 0: placed */
void qwin_close(QWin *w);
void qwin_title(QWin *w, const char *title);
void qwin_damage(QWin *w, int x, int y, int cw, int ch);    /* window coordinates */
void qwin_front(QWin *w);
void qwin_back(QWin *w);
void qwin_activate(QWin *w);
void qwin_move(QWin *w, int x, int y);
int  qwin_resize(QWin *w, int cw, int ch);                   /* new client size, 0 without memory */
void qwin_minimize(QWin *w, int on);
int  qwin_event(QWin *w, QEvent *e, int timeout_ms);         /* 1 an event, 0 none; -1 waits for ever */
void qwin_post(QWin *w, const QEvent *e);
/* rows of 0x00RRGGBB pixels into a window; goes straight to PowerVR memory without a backing */
void qwin_blit32(QWin *w, int x, int y, const uint32_t *src, int pitch, int cw, int ch);
void qwin_blit16(QWin *w, int x, int y, const uint16_t *src, int pitch, int cw, int ch);
/* 8-bit pixels through a palette of RGB565 */
void qwin_blit8(QWin *w, int x, int y, const uint8_t *src, int pitch, const uint16_t *pal, int cw, int ch);
/* Textured quads for programs that draw in software: the PowerVR2 draws them in their order (kernel/qflat.c) */
typedef struct { short x[4], y[4]; int tex; } QFlatQuad;        /* corners at the texels (0,0) (w,0) (w,h) (0,h); texture -1: black in every other pixel */
#define QFLAT_KEY 0xF81F                                        /* what no quad covers */
int  qflat_open(int w, int h);
int  qflat_reserve(void);                         /* the main memory for it, before the program fills it */
void qflat_close(void);
int  qflat_texture(int id, const void *pix, int pitch, int w, int h, int keyed, unsigned key);      /* id 0..255 */
void qflat_drop(int id);
int  qflat_run(const QFlatQuad *q, int n, int *y0, int *y1);
const uint16_t *qflat_row(int y);
void qrx_lock(void);                                          /* the window list */
void qrx_unlock(void);
void qrx_mouse(int *x, int *y, unsigned *buttons);

/* ------------------------------------------------------------------ drawing (RGB565) */
enum { QFONT_UI, QFONT_BOLD, QFONT_MONO, QFONT_TOPAZ, QFONT_N };
void qdraw_fill(QBitmap *b, int x, int y, int w, int h, uint16_t c);
void qdraw_frame(QBitmap *b, int x, int y, int w, int h, uint16_t c);
void qdraw_round(QBitmap *b, int x, int y, int w, int h, uint16_t c);
void qdraw_line(QBitmap *b, int x0, int y0, int x1, int y1, uint16_t c);
int  qdraw_text(QBitmap *b, int x, int y, const char *s, int n, int font, uint16_t c);   /* n < 0: all; returns x after */
int  qdraw_textw(const char *s, int n, int font);
int  qdraw_fonth(int font);
int  qdraw_baseline(int font);
void qdraw_text_max(QBitmap *b, int x, int y, const char *s, int max, int font, uint16_t c);  /* cut with ".." */

/* ------------------------------------------------------------------ sound */
typedef struct QVoice QVoice;
/* frames are signed 16-bit, interleaved when stereo; called on the mixer's thread */
typedef int (*QVoiceFn)(void *user, int16_t *out, int frames);
QVoice *qsnd_open(int rate, int chans, QVoiceFn fn, void *user);
void qsnd_volume(QVoice *v, int left, int right);            /* 0..256 */
void qsnd_rate(QVoice *v, int rate);
void qsnd_close(QVoice *v);
int  qsnd_play_wav(const char *path);                        /* 1 when it plays */
void qsnd_beep(int hz, int ms);
void qsnd_master(int percent, int mute);
int  qsnd_get_master(int *mute);
/* General MIDI on the voices of the sound chip; messages as for midiOutShortMsg: status | data1 << 8 | data2 << 16 */
int  qmidi_open(void);                                       /* 0 when there is no synthesizer */
void qmidi_short(uint32_t msg);
void qmidi_reset(void);
void qmidi_volume(int v);                                    /* 0..256 */
typedef struct QMidiSong QMidiSong;                          /* a Standard MIDI File */
QMidiSong *qmidi_song_open(const char *path);
void qmidi_song_play(QMidiSong *s, int on, int loop);
void qmidi_song_seek(QMidiSong *s, uint32_t ms);
int  qmidi_song_state(QMidiSong *s, uint32_t *ms, uint32_t *total_ms);     /* 1 while it plays */
void qmidi_song_close(QMidiSong *s);

/* ------------------------------------------------------------------ consoles and programs */
typedef struct QConsole QConsole;
QConsole *qcon_current(void);
int  qcon_write(QConsole *c, const char *s, int n);
int  qcon_read(QConsole *c, char *buf, int n);               /* a line; 0 at the end */
int  qcon_ready(QConsole *c);
void qcon_printf(QConsole *c, const char *fmt, ...);
void qcon_size(QConsole *c, int *cols, int *rows);
void qcon_raw(QConsole *c, int on);                          /* keys as they come, no echo, no editing */

typedef struct QProc QProc;
/* starts whatever the file is: SH-4 (native), Windows PE, Linux i386, AmigaOS HUNK. NULL: err says why */
QProc *qrx_launch(const char *path, const char *args, QConsole *con, char *err, int errn);
int  qrx_wait(QProc *p);                                     /* its exit code */
void qrx_break(QProc *p);                                    /* CTRL-C */
void qrx_kill(QProc *p);
int  qrx_broken(void);                                       /* CTRL-C came for the running program */
void qrx_exit(int code) __attribute__((noreturn));
/* an AmigaOS or QRX path (SYS:C/Dir, RAM:x, /cd/x) as the file system has it */
char *qrx_path(const char *path, char *out, int n);
uint32_t qrx_ms(void);
unsigned long long qrx_us(void);
void qrx_sleep(int ms);
void qrx_sync_code(void *p, size_t n);                       /* after writing instructions */
struct kthread *qrx_thread(void *(*fn)(void *), void *arg, int stack, int prio);     /* ends with the program */
void *qrx_mutex_new(void);                                   /* recursive */
void qrx_mutex_lock(void *m);
void qrx_mutex_unlock(void *m);
void qrx_mutex_free(void *m);
void *qrx_memalign(size_t align, size_t n);
void *qrx_spare_memory(size_t *n);                           /* zeroed texture memory, slower; the program's until it ends */
void qrx_low_memory(int (*give)(size_t n));                  /* called when there are not n (few) bytes: 1 some were freed */
int  qrx_heap_window(size_t n, void *from, int (*mine)(const void *u), uint8_t **lo, uint8_t **hi);   /* a place for n bytes once mine() blocks have moved */
void qrx_meminfo(uint32_t *freeb, uint32_t *total, uint32_t *vfree);
int  qrx_cpu_load(void);                                     /* percent */
int  qrx_net_up(char *ip, int n);                            /* 1 connected */
void qrx_log(const char *fmt, ...);

/* raw key translations for the personalities */
int qrx_key_amiga(int hid);                                  /* Amiga raw key, -1 none */
int qrx_key_vk(int hid);                                     /* Windows virtual key, 0 none */

#ifdef __cplusplus
}
#endif
#endif
