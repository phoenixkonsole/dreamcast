/* Boreout DC: the pages behind Options, Special and the pause of a race. Their order follows what the original shows on the screen. GPL v3 */
#include <stdio.h>
#include "options.h"
#include "ui.h"
#include "sound.h"
static int page, row, root, root_row, playing = -1; static const char *told = "";
typedef struct { const char *title, *paused; int n; const char *row[5]; } Page;
static const Page pages[] = {
    [O_OPTIONS]  = { "Options", 0, 4, { "Controls", "Audio", "Display", "Load / Save" } },
    [O_SPECIAL]  = { "Special", 0, 3, { "Music Player", "Voices", "Credits" } },
    [O_PAUSE]    = { "Pause / Options", "Pause / Options", 2, { "Audio", "Controls" } },
    [O_CONTROLS] = { "Options / Controls", "Pause / Controls", 3, { "Rumble Feature", "Configuration", "Exit" } },
    [O_AUDIO]    = { "Options / Audio", "Pause / Audio", 5, { "Music Volume", "SFX Volume", "Output", "Restore Defaults", "Exit" } },
    [O_DISPLAY]  = { "Options / Display", 0, 3, { "Default Camera", "Screen Size", "Exit" } },
    [O_CARD]     = { "Save / Load", 0, 2, { "Save Game", "Load Game" } },
    [O_PLAYER]   = { "Special / Music Player", 0, 0, { 0 } },
    [O_CREDITS]  = { "Special / Credits", 0, 0, { 0 } },
};
void options_open(int p) { page = root = p; row = root_row = 0; told = ""; }
int options_page(void) { return page; }
static void enter(int p) { root_row = row; page = p; row = 0; told = ""; }
static int leave_(void) { if (page == root) return O_BACK; if (page == O_PLAYER && playing >= 0) { playing = -1; song(0); } page = root; row = root_row; told = ""; return O_STAY; }
static void flip(int bit) { save.set ^= bit; dirty = 1; settings_use(); }
int options_step(int move, int side, int ok, int back) {
    if (back) return leave_();
    const int n = page == O_PLAYER ? songs() : pages[page].n; if (n > 0) row = (row + move + n) % n;
    switch (page) {
    case O_OPTIONS: if (ok) enter(O_CONTROLS + row); break;
    case O_PAUSE: if (ok) enter(row ? O_CONTROLS : O_AUDIO); break;
    case O_SPECIAL: if (ok && row == 1) return O_VOICES; if (ok) enter(row ? O_CREDITS : O_PLAYER); break;
    case O_CONTROLS: if (row == 2) { if (ok) return leave_(); } else if (side || ok) flip(row ? SET_PADB : SET_STILL); break;
    case O_AUDIO:
        if (row < 2 && side) { uint8_t *v = row ? &save.effects : &save.music; const int to = *v + side; *v = to < 0 ? 0 : to > 10 ? 10 : to; dirty = 1; settings_use(); }
        else if (row == 2 && (side || ok)) flip(SET_MONO); else if (row == 3 && ok) { save.music = save.effects = 8; save.set &= ~SET_MONO; dirty = 1; settings_use(); } else if (row == 4 && ok) return leave_(); break;
    case O_DISPLAY: if (row == 0 && (side || ok)) { save.view = (save.view + (side < 0 ? NVIEW - 1 : 1)) % NVIEW; dirty = 1; settings_use(); } else if (row == 1 && (side || ok)) flip(SET_WIDE); else if (row == 2 && ok) return leave_(); break;
    case O_CARD: if (ok) told = row ? (card_fetch() ? "There is no game on the memory card" : "Loaded") : card_store() ? "There is no memory card" : "Saved"; break;
    case O_PLAYER: if (ok && n) song(playing = row); break;
    }
    return O_STAY;
}
static void mark(float x, float y, int right) { const float d = right ? 8 : -8; tri(x, y - 9, x + d, y, x, y + 9, 0xffffffff); }
static void choice(float y, const char *s) { layer(); flat_head(); mark(416, y + 15, 0); mark(576, y + 15, 1); ui_centre(F_EDGE, 496, y + 2, 28, 0xffffffff, s, 0); }
static void bar(float y, int v) { layer(); flat_head(); mark(416, y + 15, 0); mark(576, y + 15, 1); box(430, y + 6, 562, y + 24, 0xffc8d4e8, 0xffc8d4e8); box(432, y + 8, 560, y + 22, 0xff101828, 0xff101828); if (v) box(432, y + 8, 432 + 12.8f * v, y + 22, 0xff28c8f8, 0xffa0f0ff); }
void options_draw(void) {
    const int paused = root == O_PAUSE; const Page *p = &pages[page]; const float y0 = paused ? 150 : 118, step = page == O_CONTROLS ? 38 : 44; char s[24]; const int b = save.set & SET_PADB;
    if (paused) ui_title(p->paused); else ui_frame(p->title, P_MENU);
    for (int i = 0; i < p->n; i++) { const float y = page == O_CONTROLS && i == 2 ? 366 : y0 + i * step; ui_item(82, y, p->row[i], i == row, 1);
        if (page == O_CONTROLS && i < 2) choice(y, i ? b ? "B" : "A" : save.set & SET_STILL ? "Off" : "On"); if (page == O_AUDIO && i < 2) bar(y, i ? save.effects : save.music); if (page == O_AUDIO && i == 2) choice(y, save.set & SET_MONO ? "Mono" : "Stereo");
        if (page == O_DISPLAY && i < 2) choice(y, i ? save.set & SET_WIDE ? "16:9" : "4:3" : save.view == V_BUMPER ? "Internal" : save.view == V_FAR ? "Far" : "External"); }
    if (page == O_CONTROLS) {
        static const char *const what[2][10] = { { "R", "Accelerate", "L", "Brake", "A", "Boost", "B", "Horn", "D-pad up", "Views" }, { "A", "Accelerate", "B", "Brake", "R", "Boost", "L", "Horn", "D-pad up", "Views" } }; static const char *const more[8] = { "Stick", "Steering", "D-pad down", "Look back", "Y", "Gear up", "X", "Gear down" };
        for (int i = 0; i < 5; i++) { const float y = y0 + 84 + i * 25; ui_text(F_EDGE, 84, y, 22, 0xffffe070, what[!!b][i * 2], 0); ui_text(F_EDGE, 176, y, 22, 0xffffffff, what[!!b][i * 2 + 1], 0); if (i < 4) { ui_text(F_EDGE, 330, y, 22, 0xffffe070, more[i * 2], 0); ui_text(F_EDGE, 450, y, 22, 0xffffffff, more[i * 2 + 1], 0); } } }
    if (page == O_PLAYER) for (int i = 0; i < songs(); i++) { snprintf(s, sizeof s, i ? "Race %d" : "Menu", i); ui_item(i < 7 ? 82 : 340, 108 + i % 7 * 42, s, i == row, 1); if (i == playing) { layer(); flat_head(); tri(i < 7 ? 60 : 318, 114 + i % 7 * 42, i < 7 ? 74 : 332, 123 + i % 7 * 42, i < 7 ? 60 : 318, 132 + i % 7 * 42, 0xff30e040); } }
    if (page == O_CREDITS) { ui_text(F_EDGE, 82, 130, 24, 0xffffffff, "Boreout DC: program and missions by Pascal Papara, GPL v3.", 0); ui_text(F_EDGE, 82, 164, 24, 0xffc8d4e8, "Roads, cars, pictures and sounds of a disc belong to its makers.", 0); }
    if (told[0]) ui_centre(F_EDGE, 320, 300, 26, 0xffffe070, told, 0); ui_buttons("Back", page == O_CREDITS ? NULL : page == O_PLAYER ? "Play" : "Select");
}
