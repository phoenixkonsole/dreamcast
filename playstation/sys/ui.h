/* Text and boxes over the picture. Part of the PlayStation emulator, GPL v2 or later. */
#pragma once
#include <stdint.h>
int  ui_init(void);
int  ui_width(const char *t);
void ui_text(float x, float y, uint32_t color, const char *t);
void ui_box(float x, float y, float w, float h, uint32_t color);
int  ui_waiting(void);                         /* is there something to draw? */
void ui_draw(float z);                         /* into the list of translucent polygons that is open */
void ui_picture(void);                         /* a picture of its own with it, for the menu */
