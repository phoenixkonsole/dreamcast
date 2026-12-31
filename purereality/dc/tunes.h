/* Sounds that go on: rain, engines, music. Short ones are repeated from the memory of the sound chip, long ones come from the disc,
   but only one of those at a time: the longest. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
typedef struct { float length, whole; const char *name; uint8_t loops; } Tune;      /* length: of what is in memory; whole: of the original; name: of the file, or empty */
static Tune *tunes; static int ntunes;
typedef struct { Piece *p; int n; float level, goal, speed, next, end; uint8_t disc, off; } Voice;
static Voice voices[48]; static int nvoices;

static const uint8_t *readtunes(const uint8_t *p) {
    ntunes = g2(&p); tunes = get((ntunes + 1) * sizeof *tunes); if (!tunes) return p;
    for (int i = 0; i < ntunes; i++) { tunes[i].length = gf(&p); tunes[i].whole = gf(&p); int s = g2(&p); tunes[i].name = s < nstr ? strs[s]->c : ""; tunes[i].loops = *p++; } return p;
}
static int tuneof(Piece *p) { Val *s = var(p->o, ID("Sound")); if (!s || s->t != T_OBJ || !s->o || s->o->kind != K_ASSET || !s->o->thing) return -1; typeof(things) t = s->o->thing; return t->what == 1 && t->i >= 0 && t->i < ntunes ? t->i : -1; }
static float loudof(const Voice *v) {
    float at[3], k = v->level * getf(v->p->o, ID("VolumeMultiplier"), 1), near = 1; if (geti(v->p->o, ID("bAllowSpatialization"), 1) && v->p->a->o != player) { place_(v->p, at); near = near_(at); } k *= near; return k > 1 ? 1 : k < 0 ? 0 : k;
}
static Voice *voiceof(const Piece *p) { for (int i = 0; i < nvoices; i++) if (voices[i].p == p) return &voices[i]; return NULL; }
static void discfor(void) {                             /* who may have the disc: the longest that can be heard */
    Voice *best = NULL; for (int i = 0; i < nvoices; i++) { Voice *v = &voices[i]; if (!*tunes[v->n].name || v->off) continue; if (loudof(v) < .01f && !v->disc) continue; if (!best || tunes[v->n].whole > tunes[best->n].whole) best = v; }
    for (int i = 0; i < nvoices; i++) if (&voices[i] != best) voices[i].disc = 0; if (best && !best->disc) { best->disc = 1; if (game.music) game.music(tunes[best->n].name, loudof(best), tunes[best->n].loops); } if (!best && game.music) game.music("", 0, 0);
}
static void hush(Piece *p) { Voice *v = voiceof(p); if (v) { *v = voices[--nvoices]; discfor(); } }
static void sing(Piece *p, float fade, float level) {
    int n = tuneof(p); if (n < 0) return; Voice *v = voiceof(p); if (!v) { if (nvoices == 48) return; v = &voices[nvoices++]; } memset(v, 0, sizeof *v); v->p = p; v->n = n; v->goal = level; v->level = fade > 0 ? 0 : level; v->speed = fade > 0 ? level / fade : 0; v->end = tunes[n].loops ? 1e30f : pr.time + tunes[n].whole; discfor();
}
static void fadeto(Piece *p, float time, float level, int off) { Voice *v = voiceof(p); if (!v) return; v->goal = level; v->off = off; v->speed = time > 0 ? fabsf(level - v->level) / time : 0; if (time <= 0) { v->level = level; if (off) hush(p); } }
static void singing(float dt) {
    int gone = 0; static float wait; wait -= dt;
    for (int i = nvoices; i--;) {
        Voice *v = &voices[i]; if (v->p->o->gone) { voices[i] = voices[--nvoices]; gone = 1; continue; }
        if (v->level != v->goal) { float d = v->speed * dt; v->level = v->speed <= 0 || fabsf(v->goal - v->level) <= d ? v->goal : v->level + (v->goal > v->level ? d : -d); }
        if ((v->off && v->level <= 0) || pr.time > v->end) { Obj *o = v->p->o; int over = pr.time > v->end; voices[i] = voices[--nvoices]; gone = 1; if (over) tell(o, ID("OnAudioFinished"), NULL, 0); continue; }
        if (v->disc) { if (game.music) game.music(tunes[v->n].name, loudof(v), tunes[v->n].loops); continue; }
        if (pr.time < v->next) continue; float l = loudof(v); if (l > .02f && game.sound) game.sound(v->n, l); v->next = pr.time + (l > .02f ? tunes[v->n].length : .5f); if (l > .02f && !tunes[v->n].loops) v->next = 1e30f;
    }
    if (gone || wait <= 0) { wait = 1; discfor(); }
}
G(FadeIn, 1) if (PART(me)) sing(PART(me), F(0), n > 1 ? F(1) : 1); }
G(FadeOut, 1) if (PART(me)) fadeto(PART(me), F(0), n > 1 ? F(1) : 0, n < 2 || F(1) <= 0); }
G(AdjustVolume, 2) if (PART(me)) fadeto(PART(me), F(0), F(1), 0); }
G(SetVolumeMultiplier, 1) set(me, ID("VolumeMultiplier"), num(F(0))); }
G(SetPitchMultiplier, 1) set(me, ID("PitchMultiplier"), num(F(0))); }
G(SetSound, 1) int was = voiceof(PART(me)) != NULL; if (PART(me)) hush(PART(me)); set(me, ID("Sound"), *a[0]); if (was) sing(PART(me), 0, 1); }
