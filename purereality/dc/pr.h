/* PureReality: runs the bytecode of Blueprints. Plain C, for the Dreamcast and for tests on a PC.
   The files come from vm/bundle.py. (c) 2026 Pascal Papara, GPL v3 */
#ifndef PR_H
#define PR_H
#include <stdint.h>
enum { T_NONE, T_OBJ, T_BOOL, T_INT, T_FLOAT, T_NAME, T_STR, T_VEC, T_ROT, T_ARR, T_DELEGATE, T_OTHER, T_CLASS, T_LATENT, T_STRUCT };
typedef struct Obj Obj; typedef struct Val Val;
typedef struct { int ref, n; char c[]; } Str;
typedef struct { int n, room; Val *v; } Arr;
struct Val { uint8_t t; uint16_t h; union { int i; float f, v[3]; Obj *o; Str *s; Arr *a; struct { Obj *o; int link, uuid; } l; }; };       /* h: the name in delegates and Delay, which kind of structure; a structure without parts is as at its start */
typedef struct { uint16_t name; uint8_t persistent, nparam; int16_t result; uint16_t nvar; const uint8_t *vars; uint16_t njump; const uint8_t *jumps, *code; uint32_t size; } Func;
typedef struct { uint16_t name, nis, nvar, nfunc; uint16_t *is, *vname, *vsorted, *fname, *func; Val *start; } Cls;
struct Obj { const char *name; int cls; Val *var; float pos[3], rot[3], push[2], radius, speed; uint8_t gone, begun, kind; struct Graph *graph; void *thing; };        /* kind and thing: for whole games, see game.c */
typedef struct { float x0, y0, x1, y1; } Wall;
typedef struct { float x0, y0, x1, y1; uint32_t wall, roof; const char *name; } House;
#ifndef MAXACTOR
#define MAXACTOR 128
#endif
#define PR_NOWHERE -32767
typedef struct {
    int nactor, nwall, nhouse, ncls, player; Obj *actor[MAXACTOR]; Wall *wall; House *house; Cls *cls;
    double time; float dt; uint32_t steps, all, bytes; char err[160]; int warnings, missing;
    void (*output)(Obj *who, const char *text);
    void (*sound)(const char *name);                    /* optional: what a Blueprint wants to be heard */
    int (*ground)(float x, float y);                    /* optional: how high it is there, or PR_NOWHERE and less */
} World;
extern World pr;
int   pr_load(const uint8_t *file, uint32_t size);      /* the file has to stay. 0: see pr.err */
void  pr_begin(void);                                   /* ReceiveBeginPlay for all */
void  pr_step(float dt, float forward, float right);
void  pr_press(const char *action);
void  pr_axis(const char *name, float value);          /* any other axis than those of pr_step, before it */
void  pr_advance(double seconds);
int   pr_call(Obj *me, const char *name, Val *args, int n, Val *result);
Val  *pr_var(Obj *o, const char *name);                 /* NULL: has none */
Obj  *pr_find(const char *name);
Obj  *pr_new(int cls);
const char *pr_name(int id);
#endif
