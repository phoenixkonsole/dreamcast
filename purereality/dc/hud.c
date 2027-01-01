/* Numbers, words, lists and keys above the picture, and the chests. (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "hud.h"
#include "view.h"
char said[256]; float said_for; Obj *speaker;
enum { DAY, COINS, STRENGTH, TALK, BAG, BACK, SKILL, LOOK, PUNCH, KICK, THROW, GUARD, TAKE, NEXT, EMPTY, WORDS };
static const char *words[WORDS] = { "Day", "Coins", "Strength", "Talk", "Bag", "Back", "Skill", "Look", "Punch", "Kick", "Throw", "Guard", "Take", "Next", "Empty" };
#define DARK 0xa0101018
#define WHITE 0xffffffff
#define GOLD 0xffffd080
int v_int(Obj *o, const char *n) { Val *v = o ? pr_var(o, n) : NULL; return !v ? 0 : v->t == T_FLOAT ? (int)v->f : v->t == T_INT || v->t == T_BOOL ? v->i : 0; }
float v_num(Obj *o, const char *n) { Val *v = o ? pr_var(o, n) : NULL; return v && v->t == T_FLOAT ? v->f : v && v->t == T_INT ? v->i : 0; }
const char *v_name(Obj *o, const char *n) { Val *v = o ? pr_var(o, n) : NULL; return v && v->t == T_NAME ? pr_name(v->i) : v && v->t == T_STR && v->s ? v->s->c : "None"; }
Obj *v_obj(Obj *o, const char *n) { Val *v = o ? pr_var(o, n) : NULL; return v && v->t == T_OBJ && v->o && !v->o->gone ? v->o : NULL; }
Arr *v_list(Obj *o, const char *n) { Val *v = o ? pr_var(o, n) : NULL; return v && v->t == T_ARR && v->a && v->a->n ? v->a : NULL; }
int v_is(Obj *o, const char *n, const char *what) { return !strcasecmp(v_name(o, n), what); }
static const char *text_of(const Val *v) { return v->t == T_NAME ? pr_name(v->i) : v->t == T_STR && v->s ? v->s->c : ""; }

static Box *out; static int n_out, most_out;
static void box(const float *at, float turn, float x0, float y0, float z0, float x1, float y1, float z1, uint32_t c) { if (n_out < most_out) out[n_out++] = (Box){ { at[0], at[1], at[2] }, turn, { x0, y0, z0 }, { x1, y1, z1 }, c }; }
int hud_boxes(void *where, int most) {
    out = where; n_out = 0; most_out = most; Obj *me = pr.player >= 0 ? pr.actor[pr.player] : NULL;
    for (int i = 0; i < pr.nactor; i++) {
        Obj *o = pr.actor[i]; Arr *d = v_list(o, "Drawers"), *in = v_list(o, "Inside"), *st = v_list(o, "Stops"), *q = v_list(o, "Quick"); float t = o->rot[1] * 3.14159265f / 180;
        if (d) {
            int here = v_obj(me, "Search") == o ? v_int(me, "Picked") : -1; float h = 78.f / d->n; box(o->pos, t, -22, -50, 0, 18, 50, 88, 0x5c3c26); box(o->pos, t, -24, -53, 88, 25, 53, 93, 0x7a5434);
            for (int k = 0; k < d->n && k < 6; k++) { float z = 84 - (k + 1) * h, a = d->v[k].f * 32; uint32_t c = k == here ? 0xb88850 : 0x8a6038;
                if (a > .5f) { box(o->pos, t, 18, -44, z + 3, 18 + a, 44, z + 5, 0x6b4a2e); box(o->pos, t, 18, -45, z + 3, 18 + a, -43, z + h * .6f, 0x7a5434); box(o->pos, t, 18, 43, z + 3, 18 + a, 45, z + h * .6f, 0x7a5434); }
                box(o->pos, t, 18 + a, -47, z + 2, 21 + a, 47, z + h - 1, c); box(o->pos, t, 21 + a, -5, z + h * .45f, 24 + a, 5, z + h * .6f, 0xd0b060);
                if (a > 14 && in && k < in->n && strcasecmp(text_of(&in->v[k]), "None")) box(o->pos, t, 22, -9, z + 5, 18 + a * .85f, 9, z + 11, 0xc04838 + k * 0x203010); }
        } else if (st && q && st->n > 1 && st->v[1].t == T_VEC) {       /* crates that may fall */
            int busy = v_obj(me, "Partner") == o && v_list(me, "Quick"), at = busy ? v_int(me, "QuickAt") : 9; float left = busy ? v_num(me, "QuickLeft") : 1; const float *v = st->v[1].v; float p[3] = { v[0] + 85, v[1] + 10, v[2] };
            if (pr.ground) { int g = pr.ground(p[0], p[1]); if (g > PR_NOWHERE && fabsf(g - p[2]) < 60) p[2] = g; else p[0] -= 170; }
            for (int k = 0; k < 4; k++) { float away = k > at - 1 && busy && k ? (1 - left) * (k + 1) * 9 : 0; box(p, .12f * ((k * 7) % 5 - 2), -22 + away, -26, k * 34 - away * .4f, 22 + away, 26, k * 34 + 32 - away * .4f, k & 1 ? 0xa07a48 : 0x8c683c); }
        }
    } return n_out;
}
static void put(float x, float y, uint32_t c, const char *t) { stage_text(x, y, c, t, 200); }
static float key(float x, float y, char k, const char *what, int right) {      /* a button and what it does. right: ends at x */
    static const char names[] = "ABXYR"; static const uint32_t colour[5] = { 0xffd04830, 0xff3868c8, 0xffd8a820, 0xff38985a, 0xff707078 }; int i = 0; while (i < 4 && names[i] != k) i++; float w = 34 + stage_wide(what, 60); if (right) x -= w;
    stage_disc(x + 13, y + 13, 14, colour[i]); stage_big(x + 13, y + 13, 24, WHITE, k); put(x + 32, y, WHITE, what); return x + w + 18;
}
static void bar(float x, float y, float w, float k, uint32_t c) { k = k < 0 ? 0 : k > 1 ? 1 : k; stage_box(x - 2, y - 2, x + w + 2, y + 10, 0xc0000000); stage_box(x, y, x + w, y + 8, 0x80404048); stage_box(x, y, x + w * k, y + 8, c); }
static void speech(int plain) {
    int cut[6] = { 0 }, n = 0; const char *p = said; while (*p && n < 4) { int i = 0, k = 0; while (p[i]) { while (p[i] && p[i] != ' ') i++; if (stage_wide(p, i) > 500) break; k = i; if (p[i]) i++; } if (!k) k = i; p += k; while (*p == ' ') p++; cut[++n] = p - said; }
    float y = (plain ? 418 : 392) - n * 26; stage_box(48, y, 592, 444, 0xb0101018); stage_box(48, y, 592, y + 2, 0xffd8b070); if (!plain) put(66, y + 6, GOLD, speaker ? speaker->name : ""); for (int i = 0; i < n; i++) stage_text(66, y + (plain ? 10 : 32) + i * 26, WHITE, said + cut[i], cut[i + 1] - cut[i]);
}
static void menu(Obj *me, const Arr *m) {
    int at = v_int(me, "Picked"), n = m->n > 9 ? 9 : m->n, from = at > 8 ? at - 8 : 0; const char *title = v_name(me, "Title"); float w = stage_wide(title, 60); for (int i = 0; i < n; i++) { float k = stage_wide(text_of(&m->v[from + i]), 60); if (k > w) w = k; }
    w += 60; if (w < 262) w = 262; float x = 604 - w, y = 84; stage_box(x, y, 604, y + 48 + n * 30, 0xc8101018); stage_box(x, y, 604, y + 2, 0xffd8b070); put(x + 18, y + 8, GOLD, title);
    for (int i = 0; i < n; i++) { float t = y + 40 + i * 30; if (from + i == at) stage_box(x + 8, t - 1, 596, t + 28, 0xa0886030); put(x + 24, t, WHITE, text_of(&m->v[from + i])); }
    float a = key(x, y + 58 + n * 30, 'A', words[TAKE], 0); key(a, y + 58 + n * 30, 'B', words[BACK], 0);
}
void hud(Obj *me) {
    Obj *clock = pr_find("Clock"), *foe = v_obj(me, "Foe"), *chest = v_obj(me, "Search"); Val *h = clock ? pr_var(clock, "Hour") : NULL; Arr *w = v_list(clock, "Words"), *quick = v_list(me, "Quick"), *list = v_is(me, "Mode", "None") ? NULL : v_list(me, "Menu"); char a[16] = "", b[96];
    for (int i = 0; w && i < WORDS && i < w->n; i++) if (*text_of(&w->v[i])) words[i] = text_of(&w->v[i]);
    if (v_int(me, "Scene")) { stage_box(0, 0, 640, 44, 0xff000000); stage_box(0, 436, 640, 480, 0xff000000); if (said_for > 0) speech(speaker == me); return; }
    if (foe) {
        put(40, 26, WHITE, me->name); bar(40, 56, 220, v_num(me, "Health") / 100, 0xff60b060); put(600 - stage_wide(foe->name, 60), 26, WHITE, foe->name); bar(380, 56, 220, v_num(foe, "Health") / 100, 0xffd07040);
        if (said_for > 0) speech(0); else { float x = key(60, 420, 'A', words[PUNCH], 0); x = key(x, 420, 'X', words[KICK], 0); x = key(x, 420, 'Y', words[THROW], 0); key(x, 420, 'R', words[GUARD], 0); } return;
    }
    if (h) { int m = (int)(h->f * 60); snprintf(a, sizeof a, "%02d:%02d", m / 60, m % 60); }
    snprintf(b, sizeof b, "%s %d    %s %d", words[DAY], clock ? v_int(clock, "Day") : 1, words[COINS], v_int(me, "Coins")); int x = 40 + stage_wide(a, 9) + 14, wide = x + stage_wide(b, 95) + 14, st = pr_var(me, "Strength") != NULL;
    stage_box(28, 22, wide, st ? 70 : 56, 0x90101018); put(40, 26, 0xffffe0a0, a); put(x, 26, WHITE, b); if (st) { float k = v_num(me, "Strength") / 100; bar(40, 56, wide - 52, k, k < .2f ? 0xffd06040 : 0xff80b060); }
    if (quick) {
        int at = v_int(me, "QuickAt"); if (at < quick->n) { static const char names[5] = "ABXY"; static const uint32_t colour[4] = { 0xffd04830, 0xff3868c8, 0xffd8a820, 0xff38985a }; char k = *text_of(&quick->v[at]); k = k >= 'a' ? k - 32 : k; const char *f = strchr(names, k); float left = v_num(me, "QuickLeft"), r = 44 + 10 * (left > .8f ? (left - .8f) * 5 : 0);
            stage_disc(320, 330, r + 8, 0xb0000000); stage_disc(320, 330, r, colour[f && *f ? f - names : 0]); stage_big(320, 330, 72, WHITE, k); bar(240, 396, 160, left, 0xffffd080); for (int i = 0; i < quick->n; i++) stage_disc(320 + (i - (quick->n - 1) / 2.f) * 26, 424, 7, i < at ? 0xff80c070 : 0x90ffffff); }
        return;
    }
    if (list) menu(me, list);
    if (said_for > 0) speech(0);
    else if (chest) {
        Arr *d = v_list(chest, "Drawers"), *in = v_list(chest, "Inside"); int i = v_int(me, "Picked"); int full = d && in && i < d->n && i < in->n && d->v[i].f >= 1 && strcasecmp(text_of(&in->v[i]), "None"); snprintf(b, sizeof b, "%s%s%s", words[full ? TAKE : LOOK], full ? ": " : "", full ? text_of(&in->v[i]) : "");
        key(key(60, 420, 'A', b, 0), 420, 'B', words[BACK], 0);
    } else if (!list) { Obj *o = v_obj(me, "Near"), *c = v_obj(me, "NearBox"); if (o || c) { snprintf(b, sizeof b, "%s: %s", words[c ? LOOK : TALK], (c ? c : o)->name); int k = stage_wide(b, 95) / 2 + 17; stage_box(300 - k, 400, 340 + k, 436, 0x90101018); key(320 - k, 405, 'A', b, 0); } }
}
