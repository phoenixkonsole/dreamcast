/* Mouse, keyboard and controller on the Maple bus, turned into window events.
 * Without a mouse the controller moves the pointer: stick or pad, A left, B right button,
 * Start the QRX menu, X the overview, Y Return. */
#include "kernel.h"
#include <dc/maple.h>
#include <dc/maple/mouse.h>
#include <dc/maple/keyboard.h>
#include <dc/maple/controller.h>
#include <dc/flashrom.h>
#include <dc/vblank.h>
#include <string.h>

int input_debug;
int input_have_mouse, input_have_kbd, input_have_pad, input_kbd_region;
static volatile int sum[3];
static volatile unsigned mbtn, mclicked;
#define KQ 64
static volatile struct { uint8_t key, down, rep, mods, leds, region; } kq[KQ];
static volatile int kq_h, kq_t;

/* The mouse reports its movement since the last request, KOS asks at every vertical blank */
static void on_vblank(uint32_t code, void *data)
{
    maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_MOUSE);
    mouse_state_t *s = d ? (mouse_state_t *)maple_dev_status(d) : NULL;
    (void)code; (void)data;
    if (!s) { mbtn = 0; return; }
    sum[0] += s->dx; sum[1] += s->dy; sum[2] += s->dz;
    mbtn = s->buttons;
    mclicked |= s->buttons;
}
static void on_key(maple_device_t *dev, kbd_key_t key, key_state_t state, kbd_mods_t mods, kbd_leds_t leds, void *u)
{
    kbd_state_t *st = kbd_get_state(dev);
    int n = (kq_t + 1) % KQ;
    (void)u;
    if (n == kq_h) return;
    kq[kq_t].key = key; kq[kq_t].down = state.is_down; kq[kq_t].rep = state.is_down && state.was_down;
    kq[kq_t].mods = mods.raw; kq[kq_t].leds = leds.raw; kq[kq_t].region = st ? st->region : KBD_REGION_US;
    kq_t = n;
}
void input_init(void)
{
    kbd_set_event_handler(on_key, NULL);
    vblank_handler_add(on_vblank, NULL);
}

static QWin *grab;                                      /* gets the mouse while a button is down */
static int drag_mode, drag_x, drag_y, drag_w, drag_h;
static QWin *hover;
static unsigned last_mods;
enum { DRAG_NO, DRAG_MOVE, DRAG_SIZE };

static void post(QWin *w, int type, int button)
{
    QEvent e = { 0 };
    e.type = type; e.button = button; e.mods = last_mods;
    e.x = wm_mx - w->x; e.y = wm_my - w->y;
    if (w->flags & QWF_SCALED) { e.x = e.x * w->src_w / w->w; e.y = e.y * w->src_h / w->h; }
    e.ms = qrx_ms();
    qwin_post(w, &e);
}
static void button(int b, int down)
{
    QWin *w = grab ? grab : wm_at(wm_mx, wm_my);
    unsigned bit = 1u << (b - 1);
    if (down) wm_buttons |= bit; else wm_buttons &= ~bit;
    if (cfg.swap_buttons && b < 3) b = 3 - b;
    if (expo_on) {                                      /* the overview: a click brings one to the front */
        QWin *p;
        FRectf r;
        if (!down) return;
        for (p = wm_top; p; p = p->below)
            if (expo_rect(p, &r) && wm_mx >= r.x && wm_my >= r.y && wm_mx < r.x + r.w && wm_my < r.y + r.h) {
                if (b == QBTN_MIDDLE) { QEvent e = { QEV_CLOSE }; qwin_post(p, &e); return; }
                qwin_activate(p);
                break;
            }
        shell_overview(0);
        return;
    }
    if (!w) return;
    if (!down) {
        if (drag_mode == DRAG_SIZE && grab) {
            int cw = drag_w - grab->bl - grab->br, ch = drag_h - grab->bt - grab->bb;
            if (drag_w != grab->w || drag_h != grab->h) qwin_resize(grab, cw, ch);
        } else if (drag_mode == DRAG_NO) post(w, QEV_MUP, b);
        drag_mode = DRAG_NO;
        if (!wm_buttons) grab = NULL;
        return;
    }
    if (!(w->flags & (QWF_NOFOCUS | QWF_DESKTOP)) && (w != wm_active || w != wm_top)) qwin_activate(w);
    grab = w;
    drag_mode = DRAG_NO;
    if (!(w->flags & (QWF_BORDERLESS | QWF_SCALED)) && b == QBTN_LEFT) {
        int x = wm_mx - w->x, y = wm_my - w->y, bx = w->w - 20;
        if (y < TITLE_H) {
            if (!(w->flags & QWF_NOCLOSE)) {
                if (x >= bx) { QEvent e = { QEV_CLOSE }; e.ms = qrx_ms(); grab = NULL; qwin_post(w, &e); return; }
                bx -= 19;
            }
            if (!(w->flags & QWF_NODEPTH) && x >= bx) { grab = NULL; qwin_minimize(w, 1); return; }
            if (!(w->flags & QWF_NODRAG)) { drag_mode = DRAG_MOVE; drag_x = x; drag_y = y; }
            return;
        }
        if ((w->flags & QWF_RESIZE) && x > w->w - 14 && y > w->h - 14) {
            drag_mode = DRAG_SIZE; drag_x = w->w - x; drag_y = w->h - y; drag_w = w->w; drag_h = w->h;
            return;
        }
    }
    post(w, QEV_MDOWN, b);
}
static void moved(void)
{
    QWin *w;
    if (wm_mx < 0) wm_mx = 0;
    if (wm_my < 0) wm_my = 0;
    if (wm_mx > QRX_SCREEN_W - 1) wm_mx = QRX_SCREEN_W - 1;
    if (wm_my > QRX_SCREEN_H - 1) wm_my = QRX_SCREEN_H - 1;
    video_dirty();
    if (grab && drag_mode == DRAG_MOVE) {
        int y = wm_my - drag_y;
        if (y < 0) y = 0;
        if (y > QRX_SCREEN_H - BAR_H - 10) y = QRX_SCREEN_H - BAR_H - 10;
        qwin_move(grab, wm_mx - drag_x, y);
        return;
    }
    if (grab && drag_mode == DRAG_SIZE) {               /* the size is taken when the button goes up */
        drag_w = wm_mx - grab->x + drag_x; drag_h = wm_my - grab->y + drag_y;
        if (drag_w < grab->min_w) drag_w = grab->min_w;
        if (drag_h < grab->min_h) drag_h = grab->min_h;
        if (drag_w > QRX_SCREEN_W) drag_w = QRX_SCREEN_W;
        if (drag_h > QRX_SCREEN_H - BAR_H) drag_h = QRX_SCREEN_H - BAR_H;
        return;
    }
    w = grab ? grab : wm_at(wm_mx, wm_my);
    if (w != hover) {
        QWin *p;
        for (p = wm_top; p; p = p->below) if (p == hover) { post(p, QEV_LEAVE, 0); break; }
        hover = w;
    }
    if (w) post(w, QEV_MMOVE, 0);
}

static void key_event(int key, int down, int rep, unsigned kmods, int leds, int region)
{
    QEvent e = { 0 };
    kbd_mods_t m = { .raw = kmods };
    kbd_leds_t l = { .raw = leds };
    last_mods = (kmods & KBD_MOD_SHIFT ? QMOD_SHIFT : 0) | (kmods & KBD_MOD_CTRL ? QMOD_CTRL : 0) | (kmods & KBD_MOD_LALT ? QMOD_ALT : 0) |
                (kmods & (KBD_MOD_S1 | KBD_MOD_S2) ? QMOD_META : 0) | (leds & KBD_LED_CAPSLOCK ? QMOD_CAPS : 0);
    e.type = down ? QEV_KDOWN : QEV_KUP;
    e.key = key; e.repeat = rep; e.mods = last_mods; e.ms = qrx_ms();
    if (cfg.kbd_layout) region = cfg.kbd_layout;
    input_kbd_region = region;
    if (region < 1 || region > 7) region = KBD_REGION_US;
    e.ch = key >= 0xE0 ? 0 : (uint8_t)kbd_key_to_ascii(key, region, m, l);
    if (key == KBD_KEY_ENTER || key == KBD_KEY_PAD_ENTER) e.ch = 13;
    if (key == KBD_KEY_BACKSPACE) e.ch = 8;
    if (key == KBD_KEY_TAB) e.ch = 9;
    if (key == KBD_KEY_ESCAPE) e.ch = 27;
    if ((last_mods & QMOD_CTRL) && key >= KBD_KEY_A && key <= KBD_KEY_Z) e.ch = kbd_key_to_ascii(key, region, (kbd_mods_t){ 0 }, (kbd_leds_t){ 0 }) & 31;
    if (shell_hotkey(&e)) return;
    if (wm_active) qwin_post(wm_active, &e);
}

/* a key's character in the layout in use, for keymap.library; KBD_KEY_*, QMOD_* */
int input_char(int key, unsigned mods)
{
    int r = cfg.kbd_layout ? cfg.kbd_layout : input_kbd_region;
    kbd_mods_t m = { .raw = (mods & QMOD_SHIFT ? KBD_MOD_LSHIFT : 0) | (mods & QMOD_ALT ? KBD_MOD_RALT : 0) };
    kbd_leds_t l = { .raw = mods & QMOD_CAPS ? KBD_LED_CAPSLOCK : 0 };
    if (r < 1 || r > 7) r = KBD_REGION_US;
    if (key == KBD_KEY_ENTER || key == KBD_KEY_PAD_ENTER) return 13;
    if (key == KBD_KEY_BACKSPACE) return 8;
    if (key == KBD_KEY_TAB) return 9;
    if (key == KBD_KEY_ESCAPE) return 27;
    if ((mods & QMOD_CTRL) && key >= KBD_KEY_A && key <= KBD_KEY_Z) return kbd_key_to_ascii(key, r, (kbd_mods_t){ 0 }, (kbd_leds_t){ 0 }) & 31;
    return (uint8_t)kbd_key_to_ascii(key, r, m, l);
}

static void pad(void)
{
    static uint32_t was;
    static float fx, fy;
    maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    cont_state_t *s = d ? (cont_state_t *)maple_dev_status(d) : NULL;
    uint32_t now, ch;
    float vx = 0, vy = 0;
    static float speed;
    input_have_pad = d != NULL;
    if (!s) return;
    now = s->buttons; ch = now ^ was; was = now;
    if (s->joyx > 12 || s->joyx < -12) vx = s->joyx / 128.0f;
    if (s->joyy > 12 || s->joyy < -12) vy = s->joyy / 128.0f;
    if (now & CONT_DPAD_LEFT) vx = -0.45f;
    if (now & CONT_DPAD_RIGHT) vx = 0.45f;
    if (now & CONT_DPAD_UP) vy = -0.45f;
    if (now & CONT_DPAD_DOWN) vy = 0.45f;
    if (vx != 0 || vy != 0) {
        if (speed < 7) speed += 0.35f;
        fx += vx * (2 + speed); fy += vy * (2 + speed);
        if ((int)fx || (int)fy) { wm_mx += (int)fx; wm_my += (int)fy; fx -= (int)fx; fy -= (int)fy; moved(); }
    } else speed = 0;
    if (ch & CONT_A) button(QBTN_LEFT, !!(now & CONT_A));
    if (ch & CONT_B) button(QBTN_RIGHT, !!(now & CONT_B));
    if (ch & now & CONT_START) shell_home();
    if (ch & now & CONT_X) shell_overview(!expo_on);
    if (ch & CONT_Y) key_event(KBD_KEY_ENTER, !!(now & CONT_Y), 0, 0, 0, KBD_REGION_US);
}

/* Control, Shift, Alt and the S keys are no keys to KOS, only a state. Games fire with them, so they are
 * keys here, with the numbers they have on USB: 0xE0 to 0xE7 */
static void mod_keys(unsigned mods, int leds, int region)
{
    static unsigned had;
    int i;
    for (i = 0; i < 8; i++) if ((mods ^ had) >> i & 1) { had ^= 1u << i; key_event(0xE0 + i, mods >> i & 1, 0, had, leds, region); }
}
void input_poll(void)
{
    static unsigned was;
    int d[3], irq = irq_disable();
    unsigned b, seen;
    d[0] = sum[0]; d[1] = sum[1]; d[2] = sum[2];
    sum[0] = sum[1] = sum[2] = 0;
    b = mbtn; seen = mclicked; mclicked = 0;
    irq_restore(irq);
    input_have_mouse = maple_enum_type(0, MAPLE_FUNC_MOUSE) != NULL;
    input_have_kbd = maple_enum_type(0, MAPLE_FUNC_KEYBOARD) != NULL;
    if (d[0] || d[1]) {
        int k = cfg.mouse_speed ? cfg.mouse_speed : 2, f = (d[0] > 8 || d[0] < -8 || d[1] > 8 || d[1] < -8) && !input_debug ? k : 1;
        wm_mx += d[0] * (k > 1 ? f : 1); wm_my += d[1] * (k > 1 ? f : 1);
        moved();
    }
    if (d[2]) {
        QWin *w = wm_at(wm_mx, wm_my);
        if (w) { QEvent e = { QEV_WHEEL }; e.y = d[2]; e.ms = qrx_ms(); qwin_post(w, &e); }
    }
    seen |= b;
    static const struct { unsigned bit; int b; } map[] = { { MOUSE_LEFTBUTTON, QBTN_LEFT }, { MOUSE_RIGHTBUTTON, QBTN_RIGHT }, { MOUSE_MIDDLEBUTTON, QBTN_MIDDLE } };
    for (unsigned i = 0; i < 3; i++) {
        int now = !!(b & map[i].bit), old = !!(was & map[i].bit);
        if (now != old) button(map[i].b, now);
        else if (!now && (seen & map[i].bit)) { button(map[i].b, 1); button(map[i].b, 0); }   /* a click between two looks */
    }
    was = b;
    while (kq_h != kq_t) {
        int i = kq_h;
        mod_keys(kq[i].mods, kq[i].leds, kq[i].region);
        key_event(kq[i].key, kq[i].down, kq[i].rep, kq[i].mods, kq[i].leds, kq[i].region);
        kq_h = (i + 1) % KQ;
    }
    {
        maple_device_t *k = maple_enum_type(0, MAPLE_FUNC_KEYBOARD);
        kbd_state_t *st = k ? kbd_get_state(k) : NULL;
        mod_keys(st ? st->cond.modifiers.raw : 0, st ? st->cond.leds.raw : 0, st ? st->region : KBD_REGION_US);
    }
    pad();
    if (input_debug) {                                  /* tests follow the pointer on the serial line */
        static int lx = -1, ly;
        static uint32_t last;
        if ((lx != wm_mx || ly != wm_my) && qrx_ms() - last > 60) { lx = wm_mx; ly = wm_my; last = qrx_ms(); qrx_log("pointer %d %d", lx, ly); }
    }
}

/* ------------------------------------------------------------------ translations */
int qrx_key_amiga(int k)
{
    static const uint8_t t[0x64] = {
        [4] = 0x20, 0x35, 0x33, 0x22, 0x12, 0x23, 0x24, 0x25, 0x17, 0x26, 0x27, 0x28, 0x37, 0x36, 0x18, 0x19, 0x10, 0x13, 0x21, 0x14,
        0x16, 0x34, 0x11, 0x32, 0x15, 0x31, /* 1..0 */ 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A,
        0x44, 0x45, 0x41, 0x42, 0x40, 0x0B, 0x0C, 0x1A, 0x1B, 0x0D, 0x2B, 0x29, 0x2A, 0x00, 0x38, 0x39, 0x3A, 0x62,
        0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x4B, 0x6F, 0, 0, 0x6E, 0x47, 0x70, 0x48, 0x46, 0x71, 0x49,
        0x4E, 0x4F, 0x4D, 0x4C, 0x5A, 0x5C, 0x5D, 0x4A, 0x5E, 0x43, 0x1D, 0x1E, 0x1F, 0x2D, 0x2E, 0x2F, 0x3D, 0x3E, 0x3F, 0x0F, 0x3C };
    if (k >= 0xE0 && k <= 0xE7) return "\x63\x60\x64\x66\x63\x61\x65\x67"[k - 0xE0];
    if (k == KBD_KEY_TILDE) return 0;
    if (k < 4 || k >= 0x64 || !t[k]) return -1;
    return t[k];
}
int qrx_key_vk(int k)
{
    static const uint8_t t[0x64] = {
        [0x28] = 0x0D, 0x1B, 0x08, 0x09, 0x20, 0xBD, 0xBB, 0xDB, 0xDD, 0xDC, 0xDC, 0xBA, 0xDE, 0xC0, 0xBC, 0xBE, 0xBF, 0x14,
        0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x7B, 0x2C, 0x91, 0x13, 0x2D, 0x24, 0x21, 0x2E, 0x23, 0x22,
        0x27, 0x25, 0x28, 0x26, 0x90, 0x6F, 0x6A, 0x6D, 0x6B, 0x0D, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x60, 0x6E };
    if (k >= 4 && k <= 0x1D) return 'A' + k - 4;
    if (k >= 0x1E && k <= 0x26) return '1' + k - 0x1E;
    if (k == 0x27) return '0';
    return k >= 0 && k < 0x64 ? t[k] : 0;
}
