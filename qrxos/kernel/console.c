/* Terminal windows. Programs write from their own threads into a grid of characters, the desktop's
 * thread draws what changed. The usual ANSI sequences work (Linux programs expect them). */
#include "kernel.h"
#include <dc/maple/keyboard.h>
#include <dirent.h>
#include <string.h>

#define CW 7
#define CH 13
#define PADX 5
#define PADY 4
#define INVERSE 0x8000
/* cell: 0-7 character, 8-11 colour, 12-14 background, 15 inverse */
static const uint32_t pal[16] = {
    0x0B1220, 0xEF4444, 0x22C55E, 0xF59E0B, 0x3B82F6, 0xC026D3, 0x22B8E0, 0xE2E8F0,
    0x64748B, 0xF87171, 0x4ADE80, 0xFCD34D, 0x60A5FA, 0xE879F9, 0x67E8F9, 0xFFFFFF };
#define BLANK(c) (((c)->attr & 0x7000) | 0x0700 | ' ')
static int con_event(QWin *w, const QEvent *e);

QConsole *qcon_new(void)
{
    QConsole *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->cols = 80; c->rows = 25;
    c->cell = malloc(c->cols * c->rows * 2);
    c->dirty = malloc(c->rows);
    if (!c->cell || !c->dirty) { free(c->cell); free(c->dirty); free(c); return NULL; }
    mutex_init(&c->lock, MUTEX_TYPE_RECURSIVE);
    sem_init(&c->sem, 0);
    c->attr = 0x0700; c->sy1 = c->rows; c->cursor = 1;
    strcpy(c->cwd, "/cd");
    strcpy(c->title, "Terminal");
    qcon_clear(c);
    return c;
}
void qcon_free(QConsole *c)
{
    int i;
    if (c->win) { c->win->user = NULL; qwin_close(c->win); }
    for (i = 0; i < c->nhist; i++) free(c->hist[i]);
    mutex_destroy(&c->lock); sem_destroy(&c->sem);
    free(c->cell); free(c->dirty); free(c->args); free(c);
}
QConsole *qcon_current(void) { QProc *p = proc_current(); return p ? p->con : NULL; }
static void mark(QConsole *c, int a, int b) { for (; a < b; a++) c->dirty[a] = 1; }
void qcon_clear(QConsole *c)
{
    int i;
    mutex_lock(&c->lock);
    for (i = 0; i < c->cols * c->rows; i++) c->cell[i] = BLANK(c);
    c->cx = c->cy = 0;
    mark(c, 0, c->rows);
    mutex_unlock(&c->lock);
}
static void blank(QConsole *c, int from, int to) { if (to > c->cols * c->rows) to = c->cols * c->rows; for (; from < to; from++) c->cell[from] = BLANK(c); }
static void scroll(QConsole *c, int n)                  /* n > 0: up */
{
    int w = c->cols, a = c->sy0, b = c->sy1, k = n < 0 ? -n : n;
    if (k > b - a) k = b - a;
    if (n > 0) { memmove(c->cell + a * w, c->cell + (a + k) * w, (b - a - k) * w * 2); blank(c, (b - k) * w, b * w); }
    else { memmove(c->cell + (a + k) * w, c->cell + a * w, (b - a - k) * w * 2); blank(c, a * w, (a + k) * w); }
    mark(c, a, b);
}
static void newline(QConsole *c) { if (c->cy == c->sy1 - 1) scroll(c, 1); else if (c->cy < c->rows - 1) c->cy++; }
static void sgr(QConsole *c)
{
    int i;
    if (!c->npar) c->npar = 1;
    for (i = 0; i < c->npar; i++) {
        int p = c->par[i];
        if (p == 0) c->attr = 0x0700;
        else if (p == 1) c->attr |= 0x0800;
        else if (p == 7) c->attr |= INVERSE;
        else if (p == 22) c->attr &= ~0x0800;
        else if (p == 27) c->attr &= ~INVERSE;
        else if (p >= 30 && p <= 37) c->attr = (c->attr & ~0x0700) | (p - 30) << 8;
        else if (p == 39) c->attr = (c->attr & ~0x0700) | 0x0700;
        else if (p >= 40 && p <= 47) c->attr = (c->attr & ~0x7000) | (p - 40) << 12;
        else if (p == 49) c->attr &= ~0x7000;
        else if (p >= 90 && p <= 97) c->attr = (c->attr & ~0x0F00) | (p - 90 + 8) << 8;
    }
}
static void push(QConsole *c, const char *s, int n)
{
    for (; n > 0; n--, s++) { int t = (c->it + 1) % (int)sizeof c->in; if (t == c->ih) break; c->in[c->it] = *s; c->it = t; }
    sem_signal(&c->sem);
}
static void csi(QConsole *c, int f)
{
    int w = c->cols, p = c->par[0], n = p ? p : 1, i;
    mark(c, c->cy, c->cy + 1);
    switch (f) {
    case 'A': c->cy -= n; break;
    case 'B': case 'e': c->cy += n; break;
    case 'C': case 'a': c->cx += n; break;
    case 'D': c->cx -= n; break;
    case 'E': c->cy += n; c->cx = 0; break;
    case 'F': c->cy -= n; c->cx = 0; break;
    case 'G': case '`': c->cx = n - 1; break;
    case 'd': c->cy = n - 1; break;
    case 'H': case 'f': c->cy = n - 1; c->cx = (c->npar > 1 && c->par[1] ? c->par[1] : 1) - 1; break;
    case 'J':
        if (p == 0) blank(c, c->cy * w + c->cx, w * c->rows);
        else if (p == 1) blank(c, 0, c->cy * w + c->cx + 1);
        else blank(c, 0, w * c->rows);
        mark(c, 0, c->rows);
        break;
    case 'K': blank(c, c->cy * w + (p ? 0 : c->cx), c->cy * w + (p == 1 ? c->cx + 1 : w)); break;
    case 'L': case 'M': i = c->sy0; c->sy0 = c->cy; if (c->cy < c->sy1) scroll(c, f == 'M' ? n : -n); c->sy0 = i; break;
    case 'P': case '@':
        if (n > w - c->cx) n = w - c->cx;
        if (f == 'P') { memmove(&c->cell[c->cy * w + c->cx], &c->cell[c->cy * w + c->cx + n], (w - c->cx - n) * 2); blank(c, c->cy * w + w - n, c->cy * w + w); }
        else { memmove(&c->cell[c->cy * w + c->cx + n], &c->cell[c->cy * w + c->cx], (w - c->cx - n) * 2); blank(c, c->cy * w + c->cx, c->cy * w + c->cx + n); }
        break;
    case 'X': blank(c, c->cy * w + c->cx, c->cy * w + (c->cx + n > w ? w : c->cx + n)); break;
    case 'S': scroll(c, n); break;
    case 'T': scroll(c, -n); break;
    case 'm': sgr(c); break;
    case 'n': if (p == 6) { char b[24]; push(c, b, snprintf(b, sizeof b, "\033[%d;%dR", c->cy + 1, c->cx + 1)); } break;
    case 'r': c->sy0 = n - 1; c->sy1 = c->npar > 1 && c->par[1] ? c->par[1] : c->rows;
        if (c->sy1 > c->rows) c->sy1 = c->rows;
        if (c->sy0 >= c->sy1) c->sy0 = 0;
        c->cx = c->cy = 0; break;
    case 's': c->saved_x = c->cx; c->saved_y = c->cy; break;
    case 'u': c->cx = c->saved_x; c->cy = c->saved_y; break;
    case 'h': case 'l': if (c->priv && p == 25) c->cursor = f == 'h'; break;
    }
    if (c->cx < 0) c->cx = 0;
    if (c->cx > w - 1) c->cx = w - 1;
    if (c->cy < 0) c->cy = 0;
    if (c->cy > c->rows - 1) c->cy = c->rows - 1;
    mark(c, c->cy, c->cy + 1);
}
static void putch(QConsole *c, int ch)
{
    if (c->esc == 1) {
        c->esc = 0;
        if (ch == '[') { c->esc = 2; c->npar = 0; c->priv = 0; memset(c->par, 0, sizeof c->par); }
        else if (ch == '(' || ch == ')') c->esc = 3;
        else if (ch == ']') c->esc = 4;
        else if (ch == '7') { c->saved_x = c->cx; c->saved_y = c->cy; }
        else if (ch == '8') { mark(c, c->cy, c->cy + 1); c->cx = c->saved_x; c->cy = c->saved_y; }
        else if (ch == 'M') { if (c->cy == c->sy0) scroll(c, -1); else if (c->cy) { mark(c, c->cy, c->cy + 1); c->cy--; } }
        else if (ch == 'D') newline(c);
        else if (ch == 'c') { c->attr = 0x0700; c->sy0 = 0; c->sy1 = c->rows; qcon_clear(c); }
        return;
    }
    if (c->esc == 2) {
        if (ch >= '0' && ch <= '9') { if (!c->npar) c->npar = 1; if (c->par[c->npar - 1] < 1000) c->par[c->npar - 1] = c->par[c->npar - 1] * 10 + ch - '0'; return; }
        if (ch == ';') { if (!c->npar) c->npar = 1; if (c->npar < 8) c->npar++; return; }
        if (ch == '?' || ch == '>') { c->priv = 1; return; }
        if (ch < 0x40) return;
        c->esc = 0;
        csi(c, ch);
        return;
    }
    if (c->esc == 3) { c->esc = 0; return; }
    if (c->esc == 4) { if (ch == 7) c->esc = 0; if (ch == 27) c->esc = 3; return; }
    switch (ch) {
    case 27: c->esc = 1; return;
    case 0x9B: c->esc = 2; c->npar = 0; c->priv = 0; memset(c->par, 0, sizeof c->par); return;       /* the Amiga's CSI */
    case '\n': mark(c, c->cy, c->cy + 1); newline(c); c->cx = 0; mark(c, c->cy, c->cy + 1); return;
    case '\r': c->cx = 0; mark(c, c->cy, c->cy + 1); return;
    case '\b': if (c->cx) c->cx--; mark(c, c->cy, c->cy + 1); return;
    case '\t': c->cx = (c->cx + 8) & ~7; if (c->cx > c->cols - 1) c->cx = c->cols - 1; mark(c, c->cy, c->cy + 1); return;
    case 12: qcon_clear(c); return;
    case 7: qsnd_beep(880, 80); return;
    }
    if (ch < 32) return;
    if (c->cx >= c->cols) { mark(c, c->cy, c->cy + 1); c->cx = 0; newline(c); }
    c->cell[c->cy * c->cols + c->cx++] = c->attr | ch;
    c->dirty[c->cy] = 1;
}
int qcon_write(QConsole *c, const char *s, int n)
{
    int i;
    if (!c) return n;
    if (input_debug) { char t[200]; for (i = 0; i < n; i += 199) { snprintf(t, sizeof t, "%.*s", n - i > 199 ? 199 : n - i, s + i); serial_write(t); } }
    mutex_lock(&c->lock);
    for (i = 0; i < n; i++) {
        int ch = (uint8_t)s[i];
        if (c->esc == 0 && (ch == 0xC2 || ch == 0xC3) && i + 1 < n && ((uint8_t)s[i + 1] & 0xC0) == 0x80)
            ch = (ch & 3) << 6 | ((uint8_t)s[++i] & 63);                                 /* UTF-8 for Latin-1 */
        putch(c, ch);
    }
    if (c->lazy == 1) c->lazy = 2;                      /* the desktop's thread opens the window */
    mutex_unlock(&c->lock);
    video_dirty();
    return n;
}
void qcon_printf(QConsole *c, const char *fmt, ...)
{
    char b[512];
    va_list a;
    va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    if (c) qcon_write(c, b, strlen(b)); else dbglog(DBG_INFO, "%s", b);
}
void qcon_size(QConsole *c, int *cols, int *rows) { *cols = c ? c->cols : 80; *rows = c ? c->rows : 25; }
void qcon_raw(QConsole *c, int on) { if (c) c->raw = on; }
int qcon_ready(QConsole *c) { return c ? c->ih != c->it || c->eof || c->closing : 1; }
int qcon_read(QConsole *c, char *b, int n)
{
    int k = 0;
    if (!c || n <= 0) return 0;
    if (c->lazy == 1) c->lazy = 2;
    for (;;) {
        mutex_lock(&c->lock);
        while (k < n && c->ih != c->it) { b[k] = c->in[c->ih]; c->ih = (c->ih + 1) % (int)sizeof c->in; if (b[k++] == '\n') break; }
        if (!k && c->eof) { c->eof = 0; mutex_unlock(&c->lock); return 0; }
        mutex_unlock(&c->lock);
        if (k || c->closing || qrx_broken()) return k;
        sem_wait_timed(&c->sem, 200);
    }
}

/* ------------------------------------------------------------------ keys: a line editor, or raw */
static void redraw_line(QConsole *c, int old)           /* from where the line starts */
{
    int i, x = c->lx, y = c->ly;
    char pad = ' ';
    for (i = 0; i < (old > c->llen ? old : c->llen); i++) {
        if (x >= c->cols) { x = 0; if (++y >= c->rows) { c->cy = c->rows - 1; scroll(c, 1); y--; c->ly--; } }
        if (y >= 0) { c->cell[y * c->cols + x] = 0x0F00 | (uint8_t)(i < c->llen ? c->line[i] : pad); c->dirty[y] = 1; }
        x++;
    }
    mark(c, c->cy, c->cy + 1);
    c->cx = (c->lx + c->lpos) % c->cols; c->cy = c->ly + (c->lx + c->lpos) / c->cols;
    if (c->cy >= c->rows) { c->cy = c->rows - 1; scroll(c, 1); c->ly--; }
    mark(c, c->cy, c->cy + 1);
}
static void set_line(QConsole *c, const char *s) { int old = c->llen; snprintf(c->line, sizeof c->line, "%s", s); c->llen = c->lpos = strlen(c->line); redraw_line(c, old); }
static void complete(QConsole *c)
{
    char dir[256], best[128] = "", real[256];
    const char *w, *slash;
    int from = c->lpos, n, hits = 0, isdir = 0;
    DIR *d;
    struct dirent *e;
    while (from && c->line[from - 1] != ' ' && c->line[from - 1] != '"') from--;
    snprintf(dir, sizeof dir, "%.*s", c->lpos - from, c->line + from);
    slash = strrchr(dir, '/');
    if (!slash) slash = strrchr(dir, ':');
    w = slash ? slash + 1 : dir;
    n = strlen(w);
    char part[128];
    snprintf(part, sizeof part, "%s", w);
    if (slash) dir[slash + 1 - dir] = 0; else dir[0] = 0;
    if (dir[0] == '/' || strchr(dir, ':')) qrx_path(dir, real, sizeof real);
    else { char t[256]; snprintf(t, sizeof t, "%.120s/%.120s", c->cwd, dir); qrx_path(t, real, sizeof real); }
    d = opendir(real);
    if (!d) return;
    while ((e = readdir(d))) {
        if (strncasecmp(e->d_name, part, n) || e->d_name[0] == '.') continue;
        if (!hits++) { snprintf(best, sizeof best, "%s", e->d_name); isdir = e->d_type == DT_DIR; }
        else { int i = 0; while (best[i] && strncasecmp(best + i, e->d_name + i, 1) == 0) i++; best[i] = 0; isdir = 0; }
    }
    closedir(d);
    if (!hits || (int)strlen(best) < n) return;
    if (c->llen - c->lpos == 0 && from + dir[0] < (int)sizeof c->line) {
        char l[512];
        snprintf(l, sizeof l, "%.*s%s%s%s", from, c->line, dir, best, hits == 1 ? isdir ? "/" : " " : "");
        set_line(c, l);
    }
}
static void key(QConsole *c, const QEvent *e)
{
    int k = e->key, ch = e->ch;
    char b[2];
    if ((e->mods & QMOD_CTRL) && ch == 3) { if (c->running) qrx_break(c->running); if (!c->raw) { qcon_write(c, "^C\n", 3); c->llen = c->lpos = 0; if (!c->running) push(c, "\n", 1); return; } }
    mutex_lock(&c->lock);
    if (c->raw) {
        const char *s = k == KBD_KEY_UP ? "\033[A" : k == KBD_KEY_DOWN ? "\033[B" : k == KBD_KEY_RIGHT ? "\033[C" : k == KBD_KEY_LEFT ? "\033[D" :
                        k == KBD_KEY_HOME ? "\033[1~" : k == KBD_KEY_END ? "\033[4~" : k == KBD_KEY_DEL ? "\033[3~" : k == KBD_KEY_PGUP ? "\033[5~" : k == KBD_KEY_PGDOWN ? "\033[6~" : NULL;
        if (s) push(c, s, strlen(s)); else if (ch) { b[0] = ch == 8 ? 127 : ch; push(c, b, 1); }
        mutex_unlock(&c->lock);
        return;
    }
    if (!c->llen) { c->lx = c->cx; c->ly = c->cy; if (c->lx >= c->cols) { c->lx = 0; newline(c); c->ly = c->cy; } }
    if (k == KBD_KEY_LEFT) { if (c->lpos) c->lpos--; redraw_line(c, 0); }
    else if (k == KBD_KEY_RIGHT) { if (c->lpos < c->llen) c->lpos++; redraw_line(c, 0); }
    else if (k == KBD_KEY_HOME || ch == 1) { c->lpos = 0; redraw_line(c, 0); }
    else if (k == KBD_KEY_END || ch == 5) { c->lpos = c->llen; redraw_line(c, 0); }
    else if (k == KBD_KEY_UP && c->prompt) { if (c->hpos > 0) set_line(c, c->hist[--c->hpos]); }
    else if (k == KBD_KEY_DOWN && c->prompt) { if (c->hpos < c->nhist - 1) set_line(c, c->hist[++c->hpos]); else { c->hpos = c->nhist; set_line(c, ""); } }
    else if (k == KBD_KEY_TAB && c->prompt) complete(c);
    else if (ch == 4) { if (!c->llen) { c->eof = 1; sem_signal(&c->sem); } }
    else if (ch == 13) {
        c->lpos = c->llen; redraw_line(c, 0);
        qcon_write(c, "\n", 1);
        if (c->prompt && c->llen && !(c->nhist && !strcmp(c->hist[c->nhist - 1], c->line))) {
            if (c->nhist == 16) { free(c->hist[0]); memmove(c->hist, c->hist + 1, 15 * sizeof(char *)); c->nhist--; }
            if ((c->hist[c->nhist] = strdup(c->line))) c->nhist++;
        }
        c->hpos = c->nhist;
        push(c, c->line, c->llen); push(c, "\n", 1);
        c->llen = c->lpos = 0; c->line[0] = 0;
    } else if (ch == 8 || k == KBD_KEY_DEL) {
        int old = c->llen;
        if (ch == 8) { if (!c->lpos) goto out; c->lpos--; }
        if (c->lpos < c->llen) { memmove(c->line + c->lpos, c->line + c->lpos + 1, c->llen - c->lpos); c->llen--; }
        redraw_line(c, old);
    } else if (ch >= 32 && c->llen < 250) {
        memmove(c->line + c->lpos + 1, c->line + c->lpos, c->llen - c->lpos + 1);
        c->line[c->lpos++] = ch; c->llen++; c->line[c->llen] = 0;
        redraw_line(c, 0);
    }
out:
    mutex_unlock(&c->lock);
    video_dirty();
}

/* ------------------------------------------------------------------ the window */
static QConsole *cons[12];
static void draw(QConsole *c)
{
    QWin *w = c->win;
    int x, y;
    mutex_lock(&c->lock);
    for (y = 0; y < c->rows; y++) {
        const uint16_t *cl = c->cell + y * c->cols;
        int py = w->bt + PADY + y * CH, on = c->cursor && y == c->cy && w->active && (c->blink & 1);
        if (!c->dirty[y]) continue;
        c->dirty[y] = 0;
        for (x = 0; x < c->cols; x++) {
            unsigned v = cl[x];
            uint32_t fg = pal[(v >> 8) & 15], bg = (v >> 12) & 7 ? pal[(v >> 12) & 7] : pal[0];
            char ch = v & 255;
            int px = w->bl + PADX + x * CW;
            if (((v & INVERSE) != 0) != (on && x == c->cx)) { uint32_t t = fg; fg = bg; bg = t; }
            qdraw_fill(&w->bm, px, py, CW, CH, C(bg));
            if (ch != ' ') qdraw_text(&w->bm, px, py, &ch, 1, QFONT_MONO, C(fg));
        }
        qwin_damage(w, w->bl, py, w->w, CH);
    }
    mutex_unlock(&c->lock);
}
static void paint_all(QConsole *c)
{
    QWin *w = c->win;
    qdraw_fill(&w->bm, w->bl, w->bt, w->w - w->bl - w->br, w->h - w->bt - w->bb, C(pal[0]));
    qwin_damage(w, w->bl, w->bt, w->w, w->h);
    mark(c, 0, c->rows);
}
static int con_open(QConsole *c)
{
    c->win = qwin_open(-1, -1, c->cols * CW + 2 * PADX, c->rows * CH + 2 * PADY, c->title, QWF_SHELL);
    if (!c->win) return 0;
    c->win->flags &= ~QWF_SHELL;                        /* it has a button in the taskbar */
    c->win->handler = con_event; c->win->user = c; c->win->icon = SH_ACCENT2;
    wm_draw_frame(c->win);
    paint_all(c);
    return 1;
}
static int con_event(QWin *w, const QEvent *e)
{
    QConsole *c = w->user;
    if (!c) return 0;
    switch (e->type) {
    case QEV_KDOWN: key(c, e); break;
    case QEV_CLOSE:
        c->closing = 1;
        if (c->running) qrx_kill(c->running);
        sem_signal(&c->sem);
        break;
    case QEV_ACTIVE: case QEV_INACTIVE: c->blink = 1; mark(c, c->cy, c->cy + 1); video_dirty(); break;
    }
    return 1;
}
int terminal_gives(void)
{
    int i, n = 0;
    if (!video_whole()) return 0;
    qrx_lock();
    for (i = 0; i < 12; i++) if (cons[i] && cons[i]->win && cons[i]->win->bm.pix) { free(cons[i]->win->bm.pix); cons[i]->win->bm.pix = NULL; n++; }
    qrx_unlock();
    return n;
}
void terminal_tick(void)
{
    static uint32_t last;
    uint32_t t = qrx_ms();
    int i, blink = t - last > 500;
    if (blink) last = t;
    for (i = 0; i < 12; i++) {
        QConsole *c = cons[i];
        if (!c) continue;
        if (c->closing == 2) { cons[i] = NULL; qcon_free(c); continue; }
        if (c->lazy == 2 && !c->win) { if (con_open(c)) c->lazy = 0; else c->lazy = 3; }
        if (!c->win) continue;
        if (blink && c->win->active) { c->blink ^= 1; c->dirty[c->cy] = 1; }
        qrx_lock();
        if (!c->win->bm.pix && !video_whole() && qwin_new_backing(c->win)) paint_all(c);
        if (c->win->bm.pix) draw(c);
        qrx_unlock();
    }
}

/* ------------------------------------------------------------------ what runs in it */
int terminal_ended(const QWin *w)
{
    int i;
    for (i = 0; w && i < (int)(sizeof cons / sizeof cons[0]); i++) if (cons[i] && cons[i]->win == w) return cons[i]->ended && !cons[i]->closing;
    return 0;
}
static void *shell_thread(void *a)
{
    QConsole *c = a;
    char l[256];
    if (c->path[0]) {                                   /* one program, then the window goes or waits */
        char err[160];
        QProc *p = qrx_launch(c->path, c->args, c, err, sizeof err);
        if (!p) { if (c->lazy) shell_error(c->title, err); else qcon_printf(c, "%s\n", err); }
        else {
            int code = qrx_wait(p);
            if (c->win && !c->closing) { qcon_printf(c, "\n\033[90m[ended with %d - Return%s closes the window]\033[0m ", code, input_have_pad ? " or A" : ""); c->raw = 0; c->ih = c->it; c->ended = 1; qcon_read(c, l, 2); }
        }
    } else {
        qcon_printf(c, "\033[96mQRX OS One\033[0m for Dreamcast   \033[90mhelp lists the commands\033[0m\n");
        while (!c->closing) {
            int n;
            c->raw = 0; c->prompt = 1;
            qcon_printf(c, "\033[0m\033[?25h\033[96mqrx:%s>\033[0m ", c->cwd);
            if (c->args) { snprintf(l, sizeof l, "%s", c->args); free(c->args); c->args = NULL; qcon_printf(c, "%s\n", l); n = strlen(l); }
            else n = qcon_read(c, l, sizeof l - 1);
            c->prompt = 0;
            if (n <= 0) break;
            l[n] = 0;
            if (shell_command(c, l, c->cwd, sizeof c->cwd) < 0) break;
        }
    }
    c->closing = 2;
    video_dirty();
    return NULL;
}
static QConsole *start(const char *title, const char *path, const char *args)
{
    kthread_attr_t at = { .stack_size = 32768, .prio = 9, .label = "terminal", .create_detached = 1 };
    QConsole *c = NULL;
    int i;
    for (i = 0; i < 12; i++) if (!cons[i]) break;
    if (i == 12 || !(c = qcon_new())) { shell_error("Terminal", "No memory for another terminal."); return NULL; }
    if (title) snprintf(c->title, sizeof c->title, "%s", title);
    if (args) c->args = strdup(args);
    if (path) { snprintf(c->path, sizeof c->path, "%s", path); c->lazy = 1; }
    else if (!con_open(c)) { qcon_free(c); shell_error("Terminal", "No memory for another terminal."); return NULL; }
    cons[i] = c;
    if (!thd_create_ex(&at, shell_thread, c)) { cons[i] = NULL; qcon_free(c); return NULL; }
    return c;
}
QWin *terminal_open(const char *cmd) { QConsole *c = start(NULL, NULL, cmd); return c ? c->win : NULL; }
QWin *terminal_run(const char *title, const char *path, const char *args) { start(title, path, args); return NULL; }
