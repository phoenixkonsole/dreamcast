/* Letters of web pages, see font_dc.c. (c) 2026 Pascal Papara, GPL v2. False: use the old font. */
#ifndef FONT_DC_H
#define FONT_DC_H

#include <stdbool.h>
#include <stddef.h>

struct plot_font_style;
struct nsfb_s;

bool dc_font_init(void);
int dc_font_mask(bool bold, bool slanted, bool mono, int px, int *got, const char *s, size_t length,
		uint8_t *mask, int w, int h, int x, int y);
bool dc_font_width(const struct plot_font_style *style, const char *s, size_t length, int *width);
bool dc_font_position(const struct plot_font_style *style, const char *s, size_t length, int x, size_t *offset, int *actual);
bool dc_font_split(const struct plot_font_style *style, const char *s, size_t length, int x, size_t *offset, int *actual);
bool dc_font_plot(struct nsfb_s *nsfb, const struct plot_font_style *style, int x, int y, const char *s, size_t length);

#endif
