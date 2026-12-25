/* Shared by the files of the AROS API. They see AROS's headers, not KallistiOS's. */
#ifndef AROS_INT_H
#define AROS_INT_H
#define __typedef_STRPTR
#define __typedef_CONST_STRPTR
typedef char *STRPTR;
typedef const char *CONST_STRPTR;
#define __NOLIBBASE__
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/timer.h>
#include <proto/cybergraphics.h>
#include <proto/alib.h>
#include <proto/gadtools.h>
#include <proto/diskfont.h>
#include <proto/layers.h>
#include <proto/keymap.h>
int input_char(int key, unsigned mods);
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "qrx/qrx.h"
/* aros_glue.c: what is needed from the kernel */
void *krn_tls(void);
void krn_set_tls(void *p);
int  krn_lock(void);                      /* short sections, interrupts off */
void krn_unlock(int s);
void krn_block(void *obj, int ms);        /* inside krn_lock */
void krn_wake(void *obj);
void krn_forbid(void);
void krn_permit(void);
int  krn_thread(void *(*fn)(void *), void *arg, int stack, const char *name);
void *krn_malloc(size_t n);               /* the kernel's own memory */
void krn_free(void *p);
FILE *krn_std(int out);
const char *krn_args(void);
const char *krn_name(void);
int  krn_time(long long *sec, int *usec); /* local time since 1970 */
unsigned long long krn_us(void);
void krn_on_exit(void (*fn)(void *proc));
void krn_on_break(void (*fn)(void *proc));
void *krn_proc(void);
QConsole *krn_con(void);
void krn_vbl(void);
int  krn_exists(const char *path, int *dir, long *size, long long *mtime);
void *qrx_malloc(size_t n);
void qrx_free(void *p);
FILE *qrx_fopen(const char *path, const char *mode);
int  qrx_fclose(FILE *f);
char *qrx_getcwd(char *b, size_t n);
int  qrx_chdir(const char *p);
int  qrx_unlink(const char *p);
int  qrx_mkdir(const char *p, int m);
int  qrx_rename(const char *a, const char *b);
void *krn_opendir(const char *p);
const char *krn_readdir(void *d, int *dir, long *size, long long *mtime);
void krn_closedir(void *d);

struct ATask;
struct ATask *aros_task(void);            /* the running thread as an AROS task */
/* colours behind the pens */
extern uint32_t aros_pal[256];
#define PEN565(p) QRX_HEX(aros_pal[(UBYTE)(p)])
/* a RastPort's picture; NULL for none. *w is its window */
QBitmap *aros_bm(struct RastPort *rp, QWin **w);
void aros_bind(struct RastPort *rp, struct BitMap *bm, QWin *w);
void aros_bind_bm(struct BitMap *bm, QBitmap *q, QWin *w);
extern struct TextFont aros_font, aros_ui_font;
int aros_nearest(uint32_t rgb);
struct TagItem *aros_tags(Tag t, va_list a, struct TagItem *out, int max);
/* aros_gadtools.c. aros_gt_mouse: 1 draw again, 2 tell GADGETDOWN, 4 MOUSEMOVE, 8 GADGETUP */
void aros_gt_draw(struct RastPort *rp, struct Gadget *g, int x, int y, int w, int h, int hl);
int aros_gt_mouse(struct Gadget *g, int phase, int x, int y, int w, int h, UWORD *code);
void aros_gfx_init(void);
void aros_intui_init(void);
void aros_dos_init(void);
void aros_intui_gone(void *proc);
int aros_vformat(char *out, int n, const char *fmt, IPTR *args);
#endif
