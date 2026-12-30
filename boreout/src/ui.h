/* Boreout DC: pictures, letters and everything flat: menus, dials, loading. GPL v3 */
#ifndef BD_UI_H
#define BD_UI_H
#include "render.h"
/* the order of tools/bdata/front.py */
enum { P_TITLE, P_LOGO, P_MENU, P_CARBG, P_WIN, P_LEGAL, P_ACCLAIM, P_CRIT, P_RENDER, P_DOLBY, P_TYRE, P_BUTTONS, P_SPEEDO, P_BOOST, P_POS, P_CHECK, P_START, P_FINISH, P_ARROW, P_BEND, P_SIGN, P_WARN = P_SIGN + 12, P_SHADOW, P_CORONA, P_STAR,
       P_GLASS, P_SPARK, P_PUFF, P_DUST, P_FLASH, P_SKID, P_METAL, P_FIRE, P_BLACK, P_CRACK, P_MAP, P_ROAD = P_MAP + 7, NPIC = P_ROAD + 16 };
enum { F_HEAD, F_BIG, F_EDGE, NFONT };                   /* menus; countdown; small with a shadow */
int   ui_load(const void *file, uint32_t size);          /* 0: read. The file may go afterwards */
int   ui_has(int pic);
int   ui_head(int pic, int tile);                        /* sends the head of a picture; 0: there is none */
int   ui_pic(int pic, float x0, float y0, float x1, float y1, uint32_t c);       /* 0: not there */
int   ui_part(int pic, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t c);      /* in points of the picture on the disc */
float ui_text(int font, float x, float y, float size, uint32_t c, const char *s, float slant);
float ui_width(int font, float size, const char *s);
void  ui_centre(int font, float x, float y, float size, uint32_t c, const char *s, float slant);
void  ui_right(int font, float x, float y, float size, uint32_t c, const char *s, float slant);
void  ui_frame(const char *title, int back);             /* picture behind, tyre on top, title */
void  ui_title(const char *title);                      /* the title alone, over a race */
void  ui_fly(float open);                                /* so long ago the screen was opened: its title and rows come in from the left, one after the other */
void  ui_buttons(const char *b, const char *a);
void  ui_item(float x, float y, const char *s, int on, int open);
void  ui_dial(float x, float y, int mph, float rpm, int gear);
#endif
