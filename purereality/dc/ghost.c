/* A whole level on a PC, for tests: ghost SCENE LOGIC SCRIPT. Lines "seconds x y rx ry buttons" (buttons as a number), or "see NAME", "panes" (what is above the picture), "minds" and "at x y z" (puts the player there).
   (c) 2026 Pascal Papara, GPL v3 */
#include "game.c"
#include <time.h>
static uint8_t *file(const char *n, uint32_t *l) { FILE *f = fopen(n, "rb"); if (!f) exit(2); fseek(f, 0, SEEK_END); *l = ftell(f); rewind(f); uint8_t *b = malloc(*l + 1); if (fread(b, 1, *l, f) != *l) exit(2); fclose(f); return b; }
int live_wide(const char *q, int n) { int w = 0; while (n-- && *q++) w += 12; return w; }
void live_text(float x, float y, float size, uint32_t c, const char *q, int n) { printf("  text %.0f %.0f size %.0f %08x '%.*s'\n", (double)x, (double)y, (double)size, c, n, q); }
void live_box(float a, float b, float c, float d, uint32_t e) { printf("  box %.0f %.0f %.0f %.0f %08x\n", (double)a, (double)b, (double)c, (double)d, e); }
void live_picture(float a, float b, float c, float d, uint32_t e, int m) { printf("  picture %d %.0f %.0f %.0f %.0f %08x\n", m, (double)a, (double)b, (double)c, (double)d, e); }
int live_where(const float *p, float *o) { (void)p; o[0] = 320; o[1] = 240; o[2] = .1f; return 0; }
static void say(Obj *o, const char *s) { printf("say %s: %s\n", o ? o->name : "?", s); }
static void hear_(int n, float l) { printf("sound %d %.2f\n", n, (double)l); }
static void print(const Val *v) {
    switch (v->t) { case T_BOOL: case T_INT: case T_CLASS: printf("%d", v->i); break; case T_FLOAT: printf("%g", (double)v->f); break; case T_NAME: case T_STR: printf("'%s'", chars(v)); break; case T_VEC: case T_ROT: printf("(%g %g %g)", (double)v->v[0], (double)v->v[1], (double)v->v[2]); break; case T_OBJ: printf("<%s>", v->o ? v->o->name : ""); break; case T_ARR: printf("[%d]", v->a ? v->a->n : 0); break; default: printf("-"); }
}
int main(int n, char **a) {
    static Scene s; uint32_t l, m; if (n < 4) return 2; uint8_t *x = file(a[1], &l), *y = file(a[2], &m); scene_spare = 400; const char *e = scene_open(&s, x, l); if (e) { puts(e); return 1; } pr.output = say; game.sound = hear_; e = game_open(y, m, &s); if (e) { printf("error %s\n", e); return 1; }
    printf("%d hard triangles, squares %d x %d of %.0f\n", ntris, grid.nx, grid.ny, (double)grid.cell); printf("open: %d actors, %d parts, %u bytes\n", pr.nactor, nparts, pr.bytes); FILE *f = fopen(a[3], "r"); char w[256]; if (!f) return 2; double busy = 0; int frames = 0;
    while (fgets(w, sizeof w, f)) {
        float t, p[4]; int b; char q[64]; if (!strncmp(w, "minds", 5)) {
            for (Mind *m = minds; m; m = m->next) { Obj *b = pawnof(m->who); printf("  %s busy %d:", b ? b->name : "?", m->busy); for (int i = 0; i < m->n; i++) if (m->d[i].on) printf(" %d(kind %d)", i, m->t[i].kind); Actor *a = ACTOR(m->who); for (int i = 0; i < a->nparts; i++) if (a->part[i]->dims[0] > 0) printf(" sight %.0f wide %.0f sees %d", (double)a->part[i]->dims[0], (double)a->part[i]->dims[2], a->part[i]->calm); if (b) printf(" turned %.0f", (double)ACTOR(b)->root->turn[1]); puts(""); }
            for (int i = 0; i < nnotes; i++) { printf("  %s remembers %s: ", notes_[i].of->name, pr_name(notes_[i].name)); print(&notes_[i].v); puts(""); } continue; }
        if (sscanf(w, "way %f %f %f", p, p + 1, p + 2) == 3) {      /* from the player to there */
            float a[3], o[TURNS][3]; feetof(ACTOR(player), a); int was = effort, k = seek(a, p) ? seekon(1 << 30, 1 << 30) : -1, m = k < 0 ? 0 : route(o, TURNS, 0); printf("way from %g %g %g: %s, %d squares felt, %d looked at, effort %d:", (double)a[0], (double)a[1], (double)a[2], k == 1 ? "found" : k == 2 ? "part" : "none", nspots, quest.count, effort - was); for (int i = 0; i < m; i++) printf(" (%.0f %.0f %.0f)", (double)o[i][0], (double)o[i][1], (double)o[i][2]); printf("\n"); continue; }
        if (!strncmp(w, "walks", 5)) { printf("%d walks, %d squares\n", nwalks, nspots); for (int i = 0; i < nwalks; i++) { Walk *q = &walks[i]; float a[3]; feetof(ACTOR(q->pawn), a); printf("  %s at %.0f %.0f %.0f to %s %.0f %.0f %.0f state %d corner %d of %d how %d time %.1f\n", q->pawn->name, (double)a[0], (double)a[1], (double)a[2], q->target ? q->target->name : "", (double)q->goal[0], (double)q->goal[1], (double)q->goal[2], q->state, q->at, q->nway, q->how, (double)q->time); } continue; }
        if (!strncmp(w, "marks", 5)) { printf("%d particles\n", nflies); for (int i = 0; i < nmarks; i++) { const Mark *m = &marks_[i]; printf("  mark %d material %d dark %d at %.0f %.0f %.0f reach %.0f of %s\n", i, m->material, m->dark, (double)m->mid[0], (double)m->mid[1], (double)m->mid[2], (double)m->reach, markof[i] ? markof[i]->a->o->name : "-"); } continue; }
        if (!strncmp(w, "look", 4)) {                              /* what the player looks at */
            float q[3], u[3]; for (int k = 0; k < 3; k++) { u[k] = game.at[k] - game.eye[k]; } float l = sqrtf(dot3(u, u)); for (int k = 0; k < 3; k++) q[k] = game.eye[k] + u[k] / l * 600; Hit h; ray(game.eye, q, 2, ~0u, ACTOR(player), &h);
            printf("looks along %.2f %.2f %.2f: hit %d at %.0f %.0f %.0f %s\n", (double)(u[0] / l), (double)(u[1] / l), (double)(u[2] / l), h.hit, (double)h.at[0], (double)h.at[1], (double)h.at[2], h.part ? h.part->a->o->name : "-"); continue; }
        if (!strncmp(w, "panes", 5)) { live_panes(); continue; } if (sscanf(w, "at %f %f %f", p, p + 1, p + 2) == 3) { worldpart(ACTOR(player)->root, p, NULL, NULL); continue; }
        if (sscanf(w, "part %63[^\n]", q) == 1) { for (int i = 0; i < nparts; i++) if (parts_[i] && !strcmp(parts_[i]->o->name, q)) { Piece *u = parts_[i]; Obj *o = u->o; printf("%s of %s, dark %d, figure %d\n", q, u->a->o->name, u->dark, u->figure); for (int k = 0; k < pr.cls[o->cls].nvar; k++) { printf("   %s ", pr_name(pr.cls[o->cls].vname[k])); print(&o->var[pr.cls[o->cls].vsorted[k]]); puts(""); } } continue; }
        if (sscanf(w, "see %63s", q) == 1) { for (int i = 0; i < pr.nactor; i++) if (!strncmp(pr.actor[i]->name, q, strlen(q))) { Obj *o = pr.actor[i]; printf("%s at %g %g %g\n", o->name, (double)o->pos[0], (double)o->pos[1], (double)o->pos[2]); for (int k = 0; k < pr.cls[o->cls].nvar; k++) { printf("   %s ", pr_name(pr.cls[o->cls].vname[k])); print(&o->var[pr.cls[o->cls].vsorted[k]]); puts(""); } } continue; }
        if (sscanf(w, "%f %f %f %f %f %d", &t, p, p + 1, p + 2, p + 3, &b) != 6) continue; Pad d = { b, { p[0], p[1], p[2], p[3], 0, 0 } };
        for (int i = 0, k = (int)(t * 30 + .5f); i < k; i++) { clock_t c = clock(); game_step(1 / 30.f, &d); busy += clock() - c; frames++; }
        Actor *k = player ? ACTOR(player) : NULL; if (k) { Val *v = k->walk ? var(k->walk->o, ID("Velocity")) : NULL; printf("%.1f player %.0f %.0f %.0f turn %.0f mode %d speed %.0f %.0f %.0f eye %.0f %.0f %.0f", pr.time, (double)k->root->at[0], (double)k->root->at[1], (double)k->root->at[2], (double)k->root->turn[1], k->mode, v ? (double)v->v[0] : 0, v ? (double)v->v[1] : 0, v ? (double)v->v[2] : 0, (double)game.eye[0], (double)game.eye[1], (double)game.eye[2]); for (int i = 0; i < k->nparts; i++) if (k->part[i]->play) printf(" state %d %.2f", k->part[i]->play->state, (double)k->part[i]->play->time); puts(""); }
    }
    printf("%.3f ms a step, warnings %d missing %d, %d actors, next '%s'\n", busy / CLOCKS_PER_SEC * 1000 / (frames ? frames : 1), pr.warnings, pr.missing, pr.nactor, game.next); return 0;
}
