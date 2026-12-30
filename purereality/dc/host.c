/* The runtime on a PC, for tests.
     host FILE play SCRIPT [GROUND]   lines "dt forward right hold keys", keys as in Use,Down or - for none, hold less than 0: not said; prints what is said and where everybody is
                                  GROUND: width, height, x, y and size of a square, then heights of 16 bits
     host FILE run SCRIPT         lines "FUNCTION NUMBER INT ..." or "wait SECONDS", for a new object of the last class */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pr.h"
static int step, wide, high; static float low[3]; static int16_t *heights;
static int ground(float x, float y) { int i = (int)floorf((x - low[0]) / low[2]), j = (int)floorf((y - low[1]) / low[2]); return i < 0 || j < 0 || i >= wide || j >= high ? PR_NOWHERE : heights[j * wide + i]; }
static void say(Obj *who, const char *s) { printf("say %d %s: %s\n", step, who ? who->name : "?", s); }
static void show(const Val *v) {
    switch (v->t) {
    case T_BOOL: case T_INT: printf("%d", v->i); break;
    case T_FLOAT: printf("%.6g", (double)v->f); break;
    case T_NAME: printf("%s", pr_name(v->i)); break;
    case T_STR: printf("%s", v->s ? v->s->c : ""); break;
    case T_VEC: case T_ROT: printf("(%g %g %g)", (double)v->v[0], (double)v->v[1], (double)v->v[2]); break;
    case T_OBJ: printf("<%s>", v->o ? v->o->name : ""); break;
    case T_ARR: printf("["); for (int i = 0; v->a && i < v->a->n; i++) { if (i) printf(" "); show(&v->a->v[i]); } printf("]"); break;
    default: printf("-");
    }
}
int main(int n, char **a) {
    FILE *f = n >= 4 ? fopen(a[1], "rb") : NULL; if (!f) return 2;
    fseek(f, 0, SEEK_END); long l = ftell(f); rewind(f); uint8_t *b = malloc(l ? l : 1); if (fread(b, 1, l, f) != (size_t)l) return 2; fclose(f);
    if (n > 4) { int size[2]; if (!(f = fopen(a[4], "rb")) || fread(size, 4, 2, f) != 2 || fread(low, 4, 3, f) != 3) return 2; wide = size[0]; high = size[1]; heights = malloc(wide * high * 2); if (fread(heights, 2, wide * high, f) != (size_t)(wide * high)) return 2; fclose(f); pr.ground = ground; }
    pr.output = say; if (!pr_load(b, l)) { printf("error %s\n", pr.err); return 1; }
    if (!strcmp(a[2], "play")) {
        pr_begin(); f = fopen(a[3], "r"); float dt, x, y, h; char p[256]; if (!f) return 2;
        while (fscanf(f, "%f %f %f %f %255s", &dt, &x, &y, &h, p) == 5 && !pr.err[0]) {
            if (*p != '-') for (char *k = strtok(p, ","); k; k = strtok(NULL, ",")) pr_press(k);
            if (h >= 0) pr_axis("Hold", h);
            pr_step(dt, x, y);
            if (++step % 30 == 0) { printf("at %d", step); for (int i = 0; i < pr.nactor; i++) printf(" %.2f %.2f %.2f", (double)pr.actor[i]->pos[0], (double)pr.actor[i]->pos[1], (double)pr.actor[i]->rot[1]); puts(""); }
        }
    } else {
        Obj *o = pr_new(pr.ncls - 1); f = fopen(a[3], "r"); char w[128]; if (!f || !o) return 2;
        while (fscanf(f, "%127s", w) == 1 && !pr.err[0]) {
            float t; int c = 0; if (!strcmp(w, "wait")) { if (fscanf(f, "%f", &t) == 1) pr_advance(t); continue; }
            Val v[8], r; memset(v, 0, sizeof v); memset(&r, 0, sizeof r); if (fscanf(f, "%d", &c) != 1 || c > 8) return 2;
            for (int i = 0; i < c; i++) { v[i].t = T_INT; if (fscanf(f, "%d", &v[i].i) != 1) return 2; }
            if (!pr_call(o, w, v, c, &r)) puts("error no such function");
            printf("result "); show(&r); puts("");
        }
        for (int i = 0; i < pr.cls[o->cls].nvar; i++) { printf("var %s ", pr_name(pr.cls[o->cls].vname[i])); show(&o->var[pr.cls[o->cls].vsorted[i]]); puts(""); }
    }
    printf("warnings %d missing %d\n", pr.warnings, pr.missing); if (pr.err[0]) printf("error %s\n", pr.err);
    return pr.err[0] != 0;
}
