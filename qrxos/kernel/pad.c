/* The controller: all of QRX OS One without a mouse and a keyboard.
 * On the desktop the stick is the pointer; in games the buttons are keys, by a table for each game. START held down
 * opens a menu over everything: keys or pointer, the keyboard on the screen, the way back. Any port will do, and
 * several controllers are one. */
#include "kernel.h"
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/maple/keyboard.h>
#include <string.h>

enum { UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, A = 16, B = 32, X = 64, Y = 128, L = 256, R = 512, START = 1024 };
#define DIRS (UP | DOWN | LEFT | RIGHT)
#define CTRL 0xE0
#define SHIFT 0xE1
#define ALT 0xE2
#define NEXT 0xFF                                       /* 1 to 7, one after the other: weapons */
#define HOLD 700                                        /* ms */
#define K(k) KBD_KEY_##k

/* ------------------------------------------------------------------ keys of games */
typedef struct {
    const char *name;                                   /* part of the program's name; the last line is for all others */
    int window;                                         /* 1: plays in a window too; 2: and looks at the keys only about twice a second */
    struct { uint8_t k[2]; const char *what; } b[7];    /* A B X Y L R START */
} Game;
static const Game games[] = {
    { "doom", 0, { { { CTRL, K(ENTER) }, "Fire, choose" }, { { K(SPACE) }, "Open, use" }, { { SHIFT }, "Run" }, { { NEXT }, "Next weapon" },
                   { { K(COMMA) }, "Step left" }, { { K(PERIOD) }, "Step right" }, { { K(ESCAPE) }, "Menu" } } },
    { "quake", 1, { { { K(ENTER) }, "Jump, choose" }, { { CTRL }, "Fire" }, { { SHIFT }, "Run" }, { { K(SLASH) }, "Next weapon" },
                    { { ALT }, "Step sideways" }, { { CTRL }, "Fire" }, { { K(ESCAPE) }, "Menu" } } },
    { "daytona", 1, { { { K(X) }, "Accelerate" }, { { K(Z) }, "Brake" }, { { K(F5) }, "View 1" }, { { K(F7) }, "View 3" },
                      { { K(Z) }, "Brake" }, { { K(X) }, "Accelerate" }, { { K(ENTER) }, "Start, choose" } } },
    { "rally", 2, { { { K(PAD_0) }, "Accelerate; menus: back" }, { { K(PAD_1) }, "Brake; menus: choose" }, { { K(PAD_4) }, "View" }, { { K(ESCAPE) }, "Back" },
                    { { K(PAD_1) }, "Brake" }, { { K(PAD_0) }, "Accelerate" }, { { K(ENTER) }, "Start, choose" } } },
    { "tomb2", 0, { { { CTRL, K(ENTER) }, "Action, choose" }, { { ALT }, "Jump" }, { { K(SPACE) }, "Draw weapons" }, { { K(END) }, "Roll" },
                    { { SHIFT }, "Walk" }, { { K(INSERT) }, "Look" }, { { K(ESCAPE) }, "Inventory, back" } } },
    { "", 0, { { { CTRL, K(ENTER) }, "Ctrl, Enter" }, { { K(SPACE) }, "Space" }, { { ALT }, "Alt" }, { { SHIFT }, "Shift" },
               { { K(Z) }, "Z" }, { { K(X) }, "X" }, { { K(ESCAPE) }, "Esc" } } },
};
#define NGAMES (int)(sizeof games / sizeof games[0])
static int part(const char *s, const char *f) { int n = strlen(f); for (; s && *s; s++) if (!strncasecmp(s, f, n)) return 1; return !n; }
static const Game *game_of(const QWin *w)
{
    int i;
    for (i = 0; i < NGAMES - 1; i++) if (w && w->proc && (part(w->proc->name, games[i].name) || part(w->proc->args0, games[i].name))) break;
    return &games[i];
}
/* do the buttons play in this window? What the user chose, else yes for a game's own window and the whole screen */
static int plays(const QWin *w)
{
    const Game *g = game_of(w);
    if (!w || !w->proc) return 0;
    if (w->pad) return w->pad == 2;
    if (!strncasecmp(w->proc->kind, "Amiga", 5)) return 0;
    return (w->flags & QWF_FULLSCREEN) || (g->window && w->w >= 320 && w->h >= 200);
}

/* ------------------------------------------------------------------ windows above everything, without the focus */
#define ROOM_W 512                                      /* fits the keyboard and the menu */
#define ROOM_H 160
static void *room;                                      /* texture memory kept for them; NULL: in use */
int pad_room_gone(void)
{
    void *r = room;
    room = NULL;
    return r && sheet_free_now(r);
}
static QWin *top_open(int x, int y, int w, int h, int (*fn)(QWin *, const QEvent *))
{
    QWin *t;
    qrx_lock();                                         /* a game may have taken all other memory: sheet_alloc() takes the room then */
    t = qwin_open(x, y, w, h, NULL, QWF_BORDERLESS | QWF_TOPMOST | QWF_NOFOCUS | QWF_SHELL);
    if (!t && video_lend_wallpaper()) t = qwin_open(x, y, w, h, NULL, QWF_BORDERLESS | QWF_TOPMOST | QWF_NOFOCUS | QWF_SHELL);
    qrx_unlock();
    if (!t) {
        uint32_t f, a, v;
        qrx_meminfo(&f, &a, &v);
        qrx_log("pad: no memory for %d x %d: %lu KB free, %lu KB of video memory", w, h, (unsigned long)f / 1024, (unsigned long)v / 1024);
        return NULL;
    }
    t->handler = fn; t->alpha = 250;
    qwin_front(t);
    return t;
}
static void top_close(QWin **p) { QWin *w = *p; *p = NULL; if (w) qwin_close(w); }
static void frame(QBitmap *b, const char *title)
{
    qdraw_fill(b, 0, 0, b->w, b->h, C(SH_PANEL)); qdraw_frame(b, 0, 0, b->w, b->h, C(SH_ACCENT));
    if (title) qdraw_text_max(b, 14, 8, title, b->w - 28, QFONT_BOLD, C(SH_ACCENT2));
}

static QWin *note;                                      /* a line for a few seconds */
static uint32_t note_end;
static int note_ev(QWin *w, const QEvent *e) { (void)w; if (e->type == QEV_MDOWN) top_close(&note); return 1; }
static void tell(const char *s, int ms)
{
    int w = qdraw_textw(s, -1, QFONT_BOLD) + 28;
    top_close(&note);
    if (!(note = top_open((QRX_SCREEN_W - w) / 2, 40, w, 30, note_ev))) return;
    frame(&note->bm, NULL);
    qdraw_text(&note->bm, 14, 8, s, -1, QFONT_BOLD, C(0xFFFFFF));
    qwin_damage(note, 0, 0, w, 30);
    note_end = qrx_ms() + ms;
}

static QWin *help;
static int help_ev(QWin *w, const QEvent *e) { (void)w; if (e->type == QEV_MUP) top_close(&help); return 1; }
void pad_help(void)
{
    static const char *const desk[][2] = { { "Stick", "Pointer" }, { "Pad", "Pointer; menus, files: choose" }, { "A", "Click, open (twice)" }, { "B", "Right button, back" },
        { "X", "All windows" }, { "Y", "Keyboard on the screen" }, { "L  R", "Scroll" }, { "START", "QRX menu" }, { "START held", "Menu of the program" } };
    static const char *const kb[][2] = { { "Pad, A", "Choose, type" }, { "B", "Delete" }, { "X", "Shift" }, { "START", "Enter" }, { "Y", "Close" } };
    static const char *const names[] = { "A", "B", "X", "Y", "L", "R", "START" };
    const Game *g = game_of(wm_active);
    QBitmap *b;
    char t[80];
    int i, y;
    top_close(&note);
    if (help) { top_close(&help); return; }
    if (!(help = top_open(60, 40, 520, 340, help_ev))) {        /* the game leaves little memory: only its keys */
        if (!(help = top_open(150, 120, 340, 158, help_ev))) return;
        b = &help->bm;
        frame(b, "Controller");
        for (i = 0, y = 32; i < 7; i++, y += 16) { qdraw_text(b, 14, y, names[i], -1, QFONT_BOLD, C(SH_ACCENT)); qdraw_text(b, 90, y, g->b[i].what, -1, QFONT_UI, C(SH_TEXT)); }
        qwin_damage(help, 0, 0, b->w, b->h);
        return;
    }
    b = &help->bm;
    frame(b, "Controller");
    qdraw_text(b, 14, 34, "On the desktop", -1, QFONT_BOLD, C(0xFFFFFF));
    for (i = 0, y = 54; i < 9; i++, y += 17) { qdraw_text(b, 14, y, desk[i][0], -1, QFONT_BOLD, C(SH_ACCENT)); qdraw_text(b, 90, y, desk[i][1], -1, QFONT_UI, C(SH_TEXT)); }
    qdraw_text(b, 14, 216, "Keyboard on the screen", -1, QFONT_BOLD, C(0xFFFFFF));
    for (i = 0, y = 236; i < 5; i++, y += 17) { qdraw_text(b, 14, y, kb[i][0], -1, QFONT_BOLD, C(SH_ACCENT)); qdraw_text(b, 90, y, kb[i][1], -1, QFONT_UI, C(SH_TEXT)); }
    snprintf(t, sizeof t, "In a game%s%.20s", *g->name ? ": " : "", *g->name ? wm_active->title : "");
    qdraw_text_max(b, 286, 34, t, 220, QFONT_BOLD, C(0xFFFFFF));
    qdraw_text(b, 286, 54, "Pad, stick", -1, QFONT_BOLD, C(SH_ACCENT)); qdraw_text(b, 362, 54, "Arrow keys", -1, QFONT_UI, C(SH_TEXT));
    for (i = 0, y = 71; i < 7; i++, y += 17) { qdraw_text(b, 286, y, names[i], -1, QFONT_BOLD, C(SH_ACCENT)); qdraw_text(b, 362, y, g->b[i].what, -1, QFONT_UI, C(SH_TEXT)); }
    qdraw_text(b, 286, 216, "START held down", -1, QFONT_BOLD, C(0xFFFFFF));
    {
        static const char *const l[] = { "opens a menu over every program:", "game keys or pointer, keyboard,", "back to the desktop, end the program" };
        for (i = 0; i < 3; i++) qdraw_text(b, 286, 236 + i * 17, l[i], -1, QFONT_UI, C(SH_TEXT));
    }
    qdraw_text(b, 286, 316, "Any button closes this page", -1, QFONT_UI, C(SH_DIM));
    qwin_damage(help, 0, 0, b->w, b->h);
}

/* ------------------------------------------------------------------ the keyboard on the screen */
typedef struct { uint8_t key, w; const char *t; } Key;
static const Key r0[] = { { K(ESCAPE), 2, "Esc" }, { K(1), 2 }, { K(2), 2 }, { K(3), 2 }, { K(4), 2 }, { K(5), 2 }, { K(6), 2 }, { K(7), 2 }, { K(8), 2 }, { K(9), 2 }, { K(0), 2 }, { K(MINUS), 2 }, { K(PLUS), 2 }, { K(BACKSPACE), 4, "Delete" } };
static const Key r1[] = { { K(TAB), 3, "Tab" }, { K(Q), 2 }, { K(W), 2 }, { K(E), 2 }, { K(R), 2 }, { K(T), 2 }, { K(Y), 2 }, { K(U), 2 }, { K(I), 2 }, { K(O), 2 }, { K(P), 2 }, { K(LBRACKET), 2 }, { K(RBRACKET), 2 }, { K(BACKSLASH), 3 } };
static const Key r2[] = { { CTRL, 4, "Ctrl" }, { K(A), 2 }, { K(S), 2 }, { K(D), 2 }, { K(F), 2 }, { K(G), 2 }, { K(H), 2 }, { K(J), 2 }, { K(K), 2 }, { K(L), 2 }, { K(SEMICOLON), 2 }, { K(QUOTE), 2 }, { K(ENTER), 4, "Enter" } };
static const Key r3[] = { { SHIFT, 5, "Shift" }, { K(Z), 2 }, { K(X), 2 }, { K(C), 2 }, { K(V), 2 }, { K(B), 2 }, { K(N), 2 }, { K(M), 2 }, { K(COMMA), 2 }, { K(PERIOD), 2 }, { K(SLASH), 2 }, { K(UP), 3, "Up" }, { 1, 2, "F1.." } };
static const Key r4[] = { { ALT, 4, "Alt" }, { K(SPACE), 13, "Space" }, { K(LEFT), 4, "Left" }, { K(DOWN), 4, "Down" }, { K(RIGHT), 5, "Right" } };
static const struct { const Key *k; int n; } rows[] = { { r0, 14 }, { r1, 14 }, { r2, 13 }, { r3, 13 }, { r4, 5 } };
#define KU 16                                           /* pixels of a unit, 30 in a row */
#define KH 26
static QWin *osk;
static int kr = 2, kc = 1, kfn, osk_ptr;                /* where the pad is; F keys instead of numbers; the pointer was used last */
static unsigned kmods;                                  /* bits of KBD_MOD_*, for the next key */
static int key_x(int r, int c) { int i, x = 0; for (i = 0; i < c; i++) x += rows[r].k[i].w; return x; }
static uint8_t key_code(int r, int c) { uint8_t k = rows[r].k[c].key; return kfn && !r && c >= 1 && c <= 12 ? K(F1) + c - 1 : k; }
static void osk_draw(void)
{
    QBitmap *b = &osk->bm;
    int r, c;
    frame(b, NULL);
    for (r = 0; r < 5; r++) for (c = 0; c < rows[r].n; c++) {
        const Key *k = &rows[r].k[c];
        uint8_t code = key_code(r, c);
        int x = 6 + key_x(r, c) * KU, y = 6 + r * KH, w = k->w * KU - 2, on = r == kr && c == kc;
        int lit = (code >= CTRL && (kmods >> (code - CTRL) & 1)) || (code == 1 && kfn);
        char t[8];
        if (k->t) snprintf(t, sizeof t, "%s", k->t);
        else if (code != k->key) snprintf(t, sizeof t, "F%d", c);
        else { t[0] = input_char(code, kmods & KBD_MOD_LSHIFT ? QMOD_SHIFT : 0); t[1] = 0; if (!t[0]) t[0] = '?'; }
        qdraw_round(b, x, y, w, KH - 2, C(on ? SH_ACCENT : lit ? SH_ACCENT2 : SH_HOVER));
        qdraw_text(b, x + (w - qdraw_textw(t, -1, QFONT_BOLD)) / 2, y + 5, t, -1, QFONT_BOLD, C(0xFFFFFF));
    }
    qdraw_text(b, 10, 6 + 5 * KH + 2, "A type   B delete   X shift   START enter   Y close", -1, QFONT_UI, C(SH_DIM));
    qwin_damage(osk, 0, 0, b->w, b->h);
}
static void type_key(int k)
{
    unsigned m = kmods;
    int i;
    if (k == 1) { kfn = !kfn; osk_draw(); return; }
    if (k >= CTRL) { kmods ^= 1u << (k - CTRL); osk_draw(); return; }
    for (i = 0; i < 3; i++) if (m >> i & 1) input_key(CTRL + i, 1, 0, m, 1);
    input_key(k, 1, 0, m, 1); input_key(k, 0, 0, m, 1);
    for (i = 0; i < 3; i++) if (m >> i & 1) input_key(CTRL + i, 0, 0, 0, 1);
    if (kmods) { kmods = 0; if (osk) osk_draw(); }
}
static int osk_at(int x, int y)
{
    int r = (y - 6) / KH, c, u = (x - 6) / KU;
    if (x < 6 || y < 6 || r > 4) return 0;
    for (c = 0; c < rows[r].n && key_x(r, c) + rows[r].k[c].w <= u; c++) ;
    if (c == rows[r].n) return 0;
    if (r != kr || c != kc) { kr = r; kc = c; osk_draw(); }
    return 1;
}
static int osk_ev(QWin *w, const QEvent *e)
{
    (void)w;
    if (e->type == QEV_MMOVE) osk_at(e->x, e->y);
    if (e->type == QEV_MDOWN && osk_at(e->x, e->y)) type_key(key_code(kr, kc));
    return 1;
}
static void osk_go(int d)
{
    if (d & (UP | DOWN)) {                              /* the key below or above the middle of this one */
        int m = key_x(kr, kc) * 2 + rows[kr].k[kc].w, c;
        kr = (kr + (d & UP ? 4 : 1)) % 5;
        for (c = 0; c < rows[kr].n - 1 && (key_x(kr, c) + rows[kr].k[c].w) * 2 <= m; c++) ;
        kc = c;
    }
    if (d & LEFT) kc = kc ? kc - 1 : rows[kr].n - 1;
    if (d & RIGHT) kc = kc + 1 < rows[kr].n ? kc + 1 : 0;
    osk_draw();
}
void pad_keyboard(void)
{
    int h = 6 + 5 * KH + 22, low;
    if (osk) { top_close(&osk); return; }
    low = wm_active && wm_active->y + wm_active->h / 2 > QRX_SCREEN_H / 2 + 60;         /* not over what is written to */
    if (!(osk = top_open((QRX_SCREEN_W - 492) / 2, low ? 6 : QRX_SCREEN_H - BAR_H - h - 4, 492, h, osk_ev))) return;
    kmods = 0; kfn = 0; osk_ptr = 0;
    osk_draw();
}

/* ------------------------------------------------------------------ the menu of the program: START held down */
enum { M_ON, M_MODE, M_KEYS, M_HELP, M_DESK, M_END, M_N };
#define MW 250
#define MROW 21
static QWin *pm, *pm_for;
static int psel;
static const char *pm_text(int i)
{
    switch (i) {
    case M_ON: return "Go on";
    case M_MODE: return plays(pm_for) ? "Buttons: use the pointer" : "Buttons: play with keys";
    case M_KEYS: return "Keyboard on the screen";
    case M_HELP: return "What the buttons do";
    case M_DESK: return "To the desktop";
    default: return pm_for->proc ? "End the program" : "Close the window";
    }
}
static int pm_alive(void) { QWin *w; for (w = wm_bottom; w && w != pm_for; w = w->above) ; return w != NULL; }
static void pm_draw(void)
{
    QBitmap *b = &pm->bm;
    int i;
    frame(b, pm_for->title[0] ? pm_for->title : pm_for->proc ? pm_for->proc->name : "Program");
    for (i = 0; i < M_N; i++) {
        if (i == psel) qdraw_round(b, 8, 30 + i * MROW, MW - 16, MROW - 1, C(SH_ACCENT));
        qdraw_text(b, 18, 33 + i * MROW, pm_text(i), -1, QFONT_BOLD, C(i == M_MODE && !pm_for->proc ? SH_DIM : 0xFFFFFF));
    }
    qwin_damage(pm, 0, 0, b->w, b->h);
}
static void pm_do(int i)
{
    QWin *w = pm_for;
    if (!pm_alive()) { top_close(&pm); return; }
    if (i == M_MODE && !w->proc) return;
    top_close(&pm);
    if (i == M_MODE) { w->pad = plays(w) ? 1 : 2; tell(w->pad == 2 ? "The buttons are keys now" : "The stick is the pointer now", 2500); }
    if (i == M_KEYS && !osk) pad_keyboard();
    if (i == M_HELP && !help) pad_help();
    if (i == M_DESK) { while ((w = wm_active) && !(w->flags & QWF_SHELL && w->flags & QWF_NOFOCUS) && !w->minimized) qwin_minimize(w, 1); }
    if (i == M_END) { if (w->proc) qrx_kill(w->proc); else { QEvent e = { QEV_CLOSE }; e.ms = qrx_ms(); qwin_post(w, &e); } }
}
static int pm_ev(QWin *w, const QEvent *e)
{
    int i = e->y >= 30 ? (e->y - 30) / MROW : -1;
    (void)w;
    if (i >= M_N) i = -1;
    if (e->type == QEV_MMOVE && i >= 0 && i != psel) { psel = i; pm_draw(); }
    if (e->type == QEV_MUP && i >= 0) pm_do(i);
    return 1;
}
/* the QRX menu; with too little memory left for it the overview, which needs none and leads back to a game */
static void home(void)
{
    if (shell_home()) { shell_home_first(); return; }
    shell_overview(1);
}
static void pm_open(void)
{
    top_close(&help); top_close(&note); top_close(&osk);
    if (expo_on) shell_overview(0);
    if (!wm_active || wm_active->minimized || (wm_active->flags & QWF_SHELL && wm_active->flags & QWF_TOPMOST)) { home(); return; }
    pm_for = wm_active; psel = 0;
    pm = top_open((QRX_SCREEN_W - MW) / 2, 120, MW, 34 + M_N * MROW, pm_ev);
    if (pm) pm_draw(); else qwin_minimize(wm_active, 1);        /* no memory for it: at least the desktop */
}

/* ------------------------------------------------------------------ */
static uint32_t look(int *sx, int *sy)
{
    uint32_t b = 0, p = 0;
    int i, big = -1;
    maple_device_t *d;
    *sx = *sy = 0;
    for (i = 0; (d = maple_enum_type(i, MAPLE_FUNC_CONTROLLER)); i++) {
        cont_state_t *s = (cont_state_t *)maple_dev_status(d);
        int m;
        if (!s) continue;
        b |= s->buttons;
        if (s->ltrig > 60) p |= L;
        if (s->rtrig > 60) p |= R;
        m = s->joyx * s->joyx + s->joyy * s->joyy;
        if (m > big) { big = m; *sx = s->joyx; *sy = s->joyy; }
    }
    input_have_pad = i > 0;
    if (b & CONT_DPAD_UP) p |= UP;
    if (b & CONT_DPAD_DOWN) p |= DOWN;
    if (b & CONT_DPAD_LEFT) p |= LEFT;
    if (b & CONT_DPAD_RIGHT) p |= RIGHT;
    if (b & CONT_A) p |= A;
    if (b & CONT_B) p |= B;
    if (b & CONT_X) p |= X;
    if (b & CONT_Y) p |= Y;
    if (b & CONT_START) p |= START;
    return p;
}

static uint8_t held[24]; static int nheld;              /* keys that are down in the game */
static unsigned mods_held(void) { unsigned m = 0; int i; for (i = 0; i < nheld; i++) if (held[i] >= CTRL && held[i] < CTRL + 8) m |= 1u << (held[i] - CTRL); return m; }
static void game_key(int k, int down)
{
    int i, n = 0, at = -1;
    for (i = 0; i < nheld; i++) if (held[i] == k) { n++; at = i; }
    if (down) { if (nheld < 24) held[nheld++] = k; if (!n) input_key(k, 1, 0, mods_held(), 0); }
    else if (n) { held[at] = held[--nheld]; if (n == 1) input_key(k, 0, 0, mods_held(), 0); }     /* two buttons may be one key */
}
static int tap_key; static uint32_t tap_end;            /* a short press, long enough for slow games to see it */
static void game(const Game *g, uint32_t now, uint32_t ch)
{
    static const uint8_t arrow[4] = { K(UP), K(DOWN), K(LEFT), K(RIGHT) };
    static int weapon;
    static uint32_t since[11], last;
    int i, j;
    if (g->window == 2) {                               /* a short press lasts until the game has seen it */
        uint32_t t = qrx_ms(), eff = now & 0x7FF;
        if (!nheld) last = 0;                           /* all let go: the menu was open */
        for (i = 0; i < 11; i++) {
            if (ch & now & 1u << i) since[i] = t;
            if ((last & 1u << i) && t - since[i] < 600) eff |= 1u << i;
        }
        now = eff; ch = eff ^ last; last = eff;
    }
    for (i = 0; i < 4; i++) if (ch >> i & 1) game_key(arrow[i], now >> i & 1);
    for (i = 0; i < 7; i++) if (ch >> (i + 4) & 1) {
        int down = now >> (i + 4) & 1;
        for (j = 0; j < 2; j++) {
            int k = g->b[i].k[j];
            if (!k) continue;
            if (k != NEXT) game_key(k, down);
            else if (down && !tap_key) { tap_key = K(1) + weapon; weapon = (weapon + 1) % 7; game_key(tap_key, 1); tap_end = qrx_ms() + 200; }
        }
    }
}

enum { C_DESK, C_GAME, C_OSK, C_MENU, C_HELP };
void pad_poll(void)
{
    static uint32_t was, dead, t_start, t_rep, seen;
    static uint32_t room_t;
    static int ctx, nav, ptr_down, start_done, welcome;
    static float fx, fy, speed;
    static QWin *cwin, *told;
    static const Game *g;
    uint32_t raw, now, ch, t = qrx_ms(), step = 0;
    int sx, sy, c, dir_ptr;
    QWin *w = wm_active;
    raw = look(&sx, &sy);
    if (!room && input_have_pad && !help && !pm && !osk && !note && t - room_t > 1000) { room_t = t; video_wallpaper_back(); if (video_sheet_free() > 900 * 1024) room = sheet_last(ROOM_W, ROOM_H); }
    if (note && (int)(t - note_end) >= 0) top_close(&note);
    if (pm && !pm_alive()) top_close(&pm);
    if (tap_key && (int)(t - tap_end) >= 0) { game_key(tap_key, 0); tap_key = 0; }
    if (!welcome && input_have_pad && t > 1500) { welcome = 1; if (!input_have_mouse) tell("START: menu    A: click    Y: keyboard    X: windows    START held: more", 9000); }
    c = help ? C_HELP : pm ? C_MENU : osk ? C_OSK : plays(w) && !expo_on ? C_GAME : C_DESK;
    if (c == C_GAME && (sx * sx + sy * sy > 45 * 45)) {  /* the stick is the pad, with diagonals */
        int ax = sx < 0 ? -sx : sx, ay = sy < 0 ? -sy : sy;
        if (ax * 2 > ay) raw |= sx < 0 ? LEFT : RIGHT;
        if (ay * 2 > ax) raw |= sy < 0 ? UP : DOWN;
    }
    if (c != ctx || (c == C_GAME && w != cwin)) {       /* what is down now was meant for something else */
        if (tap_key) tap_key = 0;
        while (nheld) { int k = held[0], n = nheld; game_key(k, 0); if (nheld == n) break; }
        if (ptr_down) { int b; for (b = 1; b < 4; b++) if (ptr_down >> b & 1) input_button(b, 0); ptr_down = 0; }
        dead = raw; was = 0; ctx = c; cwin = w; speed = 0;
        if (c == C_GAME) {
            g = game_of(w);
            qrx_log("pad: keys of \"%s\" for %s", g->name, w->proc->name);
            if (told != w && input_have_pad) { told = w; tell("The buttons play.  START held: menu", 3000); }
        }
    }
    dead &= raw;
    now = raw & ~dead; ch = now ^ was;
    if (now || sx * sx + sy * sy > 30 * 30) { seen = t; pad_pointer = c == C_GAME ? 2 : 1; }
    else if (c == C_GAME && pad_pointer == 1) pad_pointer = 2;
    else if (c != C_GAME && pad_pointer == 2) pad_pointer = 1;
    if (!seen && !input_have_mouse && input_have_pad) pad_pointer = c == C_GAME ? 2 : 1;
    was = now;

    /* START: short for what is below, long for the menu */
    if (input_debug && input_have_pad) {                /* tests go by this clock: games are slow in an emulator */
        static uint32_t said;
        if (ch || t - said >= 200) { said = t; qrx_log("pad: %lx in %d", (unsigned long)now, c); }
    }
    if (ch & now & START) { t_start = t; start_done = 0; }
    if ((now & START) && !start_done && t - t_start >= HOLD && c != C_MENU && c != C_HELP) { start_done = 1; pm_open(); return; }

    if (c != C_GAME && (sx > 12 || sx < -12 || sy > 12 || sy < -12)) {
        int ox = wm_mx, oy = wm_my;
        if (speed < 7) speed += 0.35f;
        fx += (sx > 12 || sx < -12 ? sx / 128.0f : 0) * (2 + speed); fy += (sy > 12 || sy < -12 ? sy / 128.0f : 0) * (2 + speed);
        wm_mx += (int)fx; wm_my += (int)fy; fx -= (int)fx; fy -= (int)fy;
        if (ox != wm_mx || oy != wm_my) { input_moved(); nav = 0; osk_ptr = 1; }
    }
    /* the pad where it goes from one thing to the next, again and again while it is down */
    if (ch & now & DIRS) { step = ch & now & DIRS; t_rep = t + 380; }
    else if ((now & DIRS) && (int)(t - t_rep) >= 0) { step = now & DIRS; t_rep = t + 90; }

    switch (c) {
    case C_GAME: game(g, now, ch); return;
    case C_HELP: if (ch & now) top_close(&help); return;
    case C_MENU:
        if (step & (UP | DOWN)) { psel = (psel + (step & UP ? M_N - 1 : 1)) % M_N; pm_draw(); }
        if (ch & now & A) pm_do(psel);
        else if (ch & now & (B | START)) top_close(&pm);
        return;
    case C_OSK:
        if (step) { osk_ptr = 0; osk_go(step); }
        if (ch & A) {
            if ((now & A) && (!osk_ptr || wm_at(wm_mx, wm_my) == osk)) type_key(key_code(kr, kc));
            else if (now & A) { input_button(QBTN_LEFT, 1); ptr_down |= 1 << QBTN_LEFT; }
            else if (ptr_down >> QBTN_LEFT & 1) { input_button(QBTN_LEFT, 0); ptr_down &= ~(1 << QBTN_LEFT); }
        }
        if (ch & now & B) type_key(K(BACKSPACE));
        if (ch & now & X) type_key(SHIFT);
        if ((ch & START) && !(now & START) && !start_done) type_key(K(ENTER));
        if (ch & now & Y) top_close(&osk);
        return;
    }
    dir_ptr = !shell_by_keys(w) || expo_on;
    if (dir_ptr && (now & DIRS)) {
        if (speed < 7) speed += 0.25f;
        fx += (now & LEFT ? -0.45f : now & RIGHT ? 0.45f : 0) * (2 + speed); fy += (now & UP ? -0.45f : now & DOWN ? 0.45f : 0) * (2 + speed);
        wm_mx += (int)fx; wm_my += (int)fy; fx -= (int)fx; fy -= (int)fy; input_moved(); nav = 0;
    } else if (step && !dir_ptr) {
        static const uint8_t arrow[4] = { K(UP), K(DOWN), K(LEFT), K(RIGHT) };
        int i;
        nav = 1;
        for (i = 0; i < 4; i++) if (step >> i & 1) { input_key(arrow[i], 1, 0, 0, 0); input_key(arrow[i], 0, 0, 0, 0); break; }
    } else if (!(now & DIRS) && sx <= 12 && sx >= -12 && sy <= 12 && sy >= -12) speed = 0;
    if (dir_ptr) nav = 0;
    if (ch & A) {
        if ((now & A) && (nav || (terminal_ended(w) && !expo_on && (wm_at(wm_mx, wm_my) == w || !wm_at(wm_mx, wm_my))))) { input_key(K(ENTER), 1, 0, 0, 0); input_key(K(ENTER), 0, 0, 0, 0); }
        else if (now & A) { input_button(QBTN_LEFT, 1); ptr_down |= 1 << QBTN_LEFT; }
        else if (ptr_down >> QBTN_LEFT & 1) { input_button(QBTN_LEFT, 0); ptr_down &= ~(1 << QBTN_LEFT); }
    }
    if (ch & B) {
        int k = shell_by_keys(w) == 1 ? K(ESCAPE) : K(BACKSPACE);
        if ((now & B) && expo_on) shell_overview(0);
        else if ((now & B) && !dir_ptr && (nav || k == K(ESCAPE))) { input_key(k, 1, 0, 0, 0); input_key(k, 0, 0, 0, 0); }
        else if (now & B) { input_button(QBTN_RIGHT, 1); ptr_down |= 1 << QBTN_RIGHT; }
        else if (ptr_down >> QBTN_RIGHT & 1) { input_button(QBTN_RIGHT, 0); ptr_down &= ~(1 << QBTN_RIGHT); }
    }
    if (ch & now & X) shell_overview(!expo_on);
    if (ch & now & Y) { if (expo_on) { input_button(QBTN_MIDDLE, 1); input_button(QBTN_MIDDLE, 0); } else pad_keyboard(); }
    if (now & (L | R)) {
        static uint32_t t_wheel;
        if ((ch & (L | R)) || t - t_wheel > 130) { t_wheel = t; input_wheel(now & L ? -1 : 1); }
    }
    if ((ch & START) && !(now & START) && !start_done) { top_close(&note); home(); nav = 1; }
}
