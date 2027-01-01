/* What a world of Blueprints says about itself, by the names of its variables, and how it is shown. (c) 2026 Pascal Papara, GPL v3 */
#ifndef HUD_H
#define HUD_H
#include "pr.h"
extern char said[256]; extern float said_for; extern Obj *speaker;
/* safe for variables that are not there: 0, "None", NULL */
int   v_int(Obj *o, const char *n);                     /* also whether a switch is on */
float v_num(Obj *o, const char *n);
const char *v_name(Obj *o, const char *n);
Obj  *v_obj(Obj *o, const char *n);
Arr  *v_list(Obj *o, const char *n);
int   v_is(Obj *o, const char *n, const char *what);
int   hud_boxes(void *box, int most);                   /* chests and crates of the world. How many */
void  hud(Obj *me);
#endif
