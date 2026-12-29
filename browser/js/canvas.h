/*
 * The pictures of <canvas>: areas with soft edges, pictures and masks onto
 * pixels in memory. Knows nothing of NetSurf and JavaScript.
 * (c) 2026 Pascal Papara, GPL v2 (as NetSurf)
 *
 * A pixel is R, G, B, A in memory, colours are not multiplied by A.
 */
#ifndef CANVAS_H
#define CANVAS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum cv_op {
	CV_OVER, CV_IN, CV_OUT, CV_ATOP, CV_DEST_OVER, CV_DEST_IN, CV_DEST_OUT, CV_DEST_ATOP, CV_LIGHTER, CV_COPY, CV_XOR,
	CV_MULTIPLY, CV_SCREEN, CV_OVERLAY, CV_DARKEN, CV_LIGHTEN, CV_DODGE, CV_BURN, CV_HARD, CV_SOFT, CV_DIFFERENCE, CV_EXCLUSION,
	CV_OPS
};

struct cv_image {
	const uint32_t *px;
	int w, h, stride;               /* pixels */
	bool opaque;                    /* A means nothing */
};

/* what an area is filled with */
struct cv_paint {
	enum { CV_COLOUR, CV_LINEAR, CV_RADIAL, CV_IMAGE } kind;
	uint32_t colour;
	float m[6];                     /* from the canvas to the paint */
	const uint32_t *ramp;           /* gradients: 256 colours */
	float r0, dr, cx, cy, a;        /* radial, see cv_radial() */
	struct cv_image image;
	int x0, y0, x1, y1;             /* the part of the image */
	bool repeat_x, repeat_y;
};

struct cv {
	uint32_t *px;
	int w, h, stride;
	int x0, y0, x1, y1;             /* clip */
	const uint8_t *mask;            /* w * h, or NULL */
	enum cv_op op;
	int alpha;                      /* 0 - 255 */
	int dx0, dy0, dx1, dy1;         /* what has changed */
};

struct cv_path {
	float *p;                       /* x, y */
	int n, room;
	int *starts;                    /* first point of each line */
	bool *closed;
	int lines, lines_room;
	bool failed;
};

struct cv_pen {
	float width, miter;
	enum { CV_BUTT, CV_ROUND, CV_SQUARE } cap;
	enum { CV_JOIN_MITER, CV_JOIN_ROUND, CV_JOIN_BEVEL } join;
	const float *dash;
	int dashes;
	float dash_at;
};

void cv_path_clear(struct cv_path *p);
void cv_path_free(struct cv_path *p);
void cv_move(struct cv_path *p, float x, float y);
void cv_line(struct cv_path *p, float x, float y);
void cv_close(struct cv_path *p);
bool cv_path_add(struct cv_path *to, const struct cv_path *from, const float m[6]);

/* from the canvas to the user for M the other way; false: M is flat */
bool cv_invert(const float m[6], float r[6]);

void cv_fill(struct cv *c, const struct cv_path *p, bool evenodd, const struct cv_paint *paint);
/* the outline of P (in user space) for cv_fill() */
void cv_stroke(const struct cv_path *p, const struct cv_pen *pen, const float m[6], struct cv_path *out);
bool cv_inside(const struct cv_path *p, bool evenodd, float x, float y);
/* MASK (c->w * c->h bytes) becomes the part of the clip that is in P */
void cv_clip(struct cv *c, const struct cv_path *p, bool evenodd, uint8_t *mask);
/* a rectangle of whole pixels */
void cv_rect(struct cv *c, int x0, int y0, int x1, int y1, const struct cv_paint *paint);
void cv_clear(struct cv *c, int x0, int y0, int x1, int y1);
/* the part sx, sy, sw, sh of an image to 0, 0 - 1, 1 of M */
void cv_draw(struct cv *c, const struct cv_image *im, float sx, float sy, float sw, float sh, const float m[6]);
/* COV (w * h bytes): how much of the paint each pixel gets */
void cv_cover(struct cv *c, int x, int y, int w, int h, const uint8_t *cov, int stride, const struct cv_paint *paint);

/* colours for a gradient: N places 0 - 1, going up */
void cv_ramp(uint32_t ramp[256], const float *at, const uint32_t *colour, int n);

/* the inner loops; in assembler for the SH-4 */
void cv_fill32(uint32_t *d, uint32_t v, int n);
void cv_opaque32(uint32_t *d, const uint32_t *s, int n);
void cv_scale32(uint32_t *d, const uint32_t *s, int at, int step, int n, uint32_t set);
void cv_blend32(uint32_t *d, uint32_t colour, int n, int a);    /* onto opaque pixels, a 1 - 255 */
#endif
