/* Levels that are loaded while another one runs. Here all of them are in memory from the beginning, with everything that stands
   in them; those that are not there yet sleep. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
typedef struct { const char *name; Obj *script, *face; int on, want, actor, placed, field, matter, land, sun; float light[3], colour[3], hour; } Share;
static Share *shares; static int nshares; static Obj **cast_; static Matter *asleep;      /* cast_: all actors as they stand in the file; asleep: what the ground was before it slept */

static void ways_forget(void);
static void lit_(void) {                                /* the light of the last level that has one */
    const Share *q = NULL; for (int i = 0; i < nshares; i++) if (shares[i].on && shares[i].sun) q = &shares[i];
    if (q) { memcpy(scene->light, q->light, 12); memcpy(scene->light_colour, q->colour, 12); game.hour = q->hour; game.relit = 1; }
}
static void scenery(const Share *q, int on) {           /* what nobody asks for: models, meadows, ground */
    for (int i = q->placed; i < q[1].placed; i++) scene->placed[i].model = on ? 0 : 2;
    for (int i = q->field; i < q[1].field; i++) scene->meadow[i].spare = on ? 0 : 1;
    for (int i = q->matter; i < q[1].matter; i++) { matters[i] = asleep[i]; if (!on) matters[i].block = matters[i].notice = 0; }
    for (int i = q->land; i < q[1].land; i++) lands[i].off = !on;
    ways_forget();
}
static void lull(Obj *o) {                              /* it is not there, but can come back */
    Actor *a = ACTOR(o); if (!a) return; for (int i = 0; i < a->nparts; i++) { Piece *p = a->part[i]; if (p->o->gone) continue; if (a->ready) { alone(p); quench(p); unmark(p); } if (p->person >= 0) { people[p->person] = NULL; p->person = -1; } p->o->gone = 1; for (int k = 0; k < nparts; k++) if (parts_[k] == p) parts_[k] = NULL; }
    o->gone = 1; a->ready = 0; forget(o);
}
static void rouse(Obj *o) {
    int k = 0; while (k < pr.nactor && pr.actor[k] != o) k++; if (k == pr.nactor) { if (k == MAXACTOR) return; pr.actor[pr.nactor++] = o; }
    o->gone = 0; o->begun = 0; Actor *a = (Actor *)o->thing; for (int i = 0; i < a->nparts; i++) a->part[i]->o->gone = 0;
}
static void sleepshare(int k) { Share *q = &shares[k]; q->on = 0; for (int i = q->actor; i < q[1].actor; i++) lull(cast_[i]); scenery(q, 0); }
static void prepare(Obj *o) { Actor *a = ACTOR(o); if (!a) return; for (int j = 0; j < a->nparts; j++) show_(a->part[j]); if (a->root) tellplace(a->root); a->dark = geti(a->o, ID("bHidden"), 0); for (int j = 0; j < a->nparts; j++) childof(a->part[j], 0); }
static void wakeshare(int k) {
    Share *q = &shares[k]; q->on = 1; scenery(q, 1); int from = q->actor, to = q[1].actor; for (int i = from; i < to; i++) if (cast_[i]->gone) rouse(cast_[i]);
    for (int i = from; i < to; i++) prepare(cast_[i]); for (int i = from; i < to; i++) if (cast_[i] != q->script) born(cast_[i]); if (q->script) born(q->script);
    if (q->sun) lit_();
}
static int shareof(const char *name) { const char *b = strrchr(name, '/'); b = b ? b + 1 : name; for (int i = 1; i < nshares; i++) if (!strcasecmp(shares[i].name, b)) return i; printf("PR no level %s to load\n", b); return -1; }
static void streams(void) {                             /* between two steps, when nobody is in the middle of something */
    for (int i = 1; i < nshares; i++) { Share *q = &shares[i]; if (q->want == q->on) continue; if (q->want) wakeshare(i); else { sleepshare(i); if (q->sun) lit_(); } if (q->face) tell(q->face, q->on ? ID("OnLevelShown") : ID("OnLevelHidden"), NULL, 0); if (q->face && q->on) tell(q->face, ID("OnLevelLoaded"), NULL, 0); }
}
static const char *readshares(void) {
    int n = g2(&here); if (n < 1 || n > 256) return "damaged file"; nshares = n; shares = get((n + 1) * sizeof *shares); cast_ = get((pr.nactor + 1) * sizeof *cast_); if (!shares || !cast_) return pr.err; memcpy(cast_, pr.actor, pr.nactor * sizeof *cast_); const int all = pr.nactor;
    for (int i = 0; i <= n; i++) {
        Share *q = &shares[i]; int script = -1; if (i < n) { int s = g2(&here); if (s >= nstr) return "damaged file"; q->name = strs[s]->c; q->on = q->want = *here++; script = (int16_t)g2(&here); }
        q->actor = g2(&here); q->placed = g4(&here); q->field = g2(&here); q->matter = g2(&here); q->land = g2(&here); if (i < n) { q->sun = *here++; for (int k = 0; k < 3; k++) q->light[k] = gf(&here); for (int k = 0; k < 3; k++) q->colour[k] = gf(&here); q->hour = gf(&here); }
        if (q->actor > all || q->placed > here_ || q->field > (int)scene->nmeadows || q->land > nlands || (i && (q->actor < q[-1].actor || q->placed < q[-1].placed || q->field < q[-1].field || q->matter < q[-1].matter || q->land < q[-1].land)) || script >= all) return "damaged file";
        q->script = script >= 0 ? cast_[script] : NULL;
    }
    n = shares[n].matter; asleep = get((n + 1) * sizeof *asleep); if (!asleep) return pr.err; memcpy(asleep, matters, n * sizeof *asleep);
    shares[0].on = shares[0].want = 1; for (int i = 1; i < nshares; i++) if (!shares[i].on) sleepshare(i); lit_(); return NULL;
}
static void latent(const Val *l) { if (l->t == T_LATENT && l->l.o) later(0, l->l.o, l->h, l->l.link, l->l.uuid ? l->l.uuid : -1, 0); }
G(LoadStreamLevel, 5) int k = shareof(chars(a[1])); if (k >= 0) shares[k].want = 1; latent(a[4]); }
G(UnloadStreamLevel, 3) int k = shareof(chars(a[1])); if (k >= 0) shares[k].want = 0; latent(a[2]); }
G(GetStreamingLevel, 2) int k = shareof(chars(a[1])); if (k >= 0 && !shares[k].face) { shares[k].face = thing(class_(ID("LevelStreaming")), ID("LevelStreaming"), K_ASSET, NULL); if (shares[k].face) { shares[k].face->name = shares[k].name; set(shares[k].face, ID("bShouldBeLoaded"), yes(shares[k].want)); set(shares[k].face, ID("bShouldBeVisible"), yes(shares[k].want)); } } OBJ(k >= 0 ? shares[k].face : NULL) }
static Share *faceof(Obj *o) { for (int i = 0; i < nshares; i++) if (o && shares[i].face == o) return &shares[i]; return NULL; }
static void heeds(Obj *o) { Share *q = faceof(o); if (q) q->want = geti(o, ID("bShouldBeLoaded"), 0) && geti(o, ID("bShouldBeVisible"), 0); }
G(SetShouldBeLoaded, 1) set(me, ID("bShouldBeLoaded"), yes(a[0]->i)); heeds(me); }
G(SetShouldBeVisible, 1) set(me, ID("bShouldBeVisible"), yes(a[0]->i)); heeds(me); }
G(IsLevelLoaded, 0) Share *q = faceof(me); BOOL(q && (q->on || geti(me, ID("bShouldBeLoaded"), 0))) }
G(IsLevelVisible, 0) Share *q = faceof(me); BOOL(q && q->on) }
G(IsStreamingStatePending, 0) Share *q = faceof(me); BOOL(q && q->on != q->want) }
G(GetWorldAssetPackageFName, 0) Share *q = faceof(me); r->t = T_NAME; r->i = q ? name_id(q->name) : 0; }
