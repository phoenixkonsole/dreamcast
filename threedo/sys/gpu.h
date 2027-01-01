/* Cels drawn by the PowerVR: sys/gpu.c has the pictures, textures and polygons, sys/cel_gpu.h (part of opera_madam.c) makes them from cels. */
#ifndef GPU_H
#define GPU_H
#include <stdint.h>
#ifdef _arch_dreamcast
/* GPUCHECK=n (Makefile): all is drawn in both ways, and the pictures are compared; number n is written out. tests/gpucheck.py reads it */
#ifdef GPUCHECK
#define GPU_ALONE 0
#else
#define GPU_ALONE 1
#endif
extern int gpu_mode;                                     /* 0: all in the memory of the 3DO, pixel by pixel; 1: with the PowerVR where it can */
struct gpu_tex { struct gpu_tex *next, *newer, *older; uint32_t key[6], hash, bytes, checked, last, used, restless, lows, turn; int w, h, opaque, all, parts; float iu, iv, du, dv; void *mem; uint32_t hdr[8] __attribute__((aligned(32))); };
int gpu_init(void);
int gpu_rows(uint32_t base);                             /* how many lines of it the PowerVR has */
int gpu_begin(uint32_t to, int width, int clipx, int clipy, int *dx, int *dy); /* cels go to this place now: 1 if the PowerVR draws there, and where its corner is */
void gpu_cannot(uint32_t to);                            /* a cel it cannot draw: the picture goes back into the memory */
int gpu_reads(uint32_t at, uint32_t bytes);              /* something wants what is here: back into the memory if it is a picture */
struct gpu_tex *gpu_tex_find(const uint32_t *key);
/* A picture is copied again and again, and no level of its colours may grow or fade by that. How the 8 bits that the PowerVR counts with come from 5
 * and go back (cut off or rounded) differs between emulators and the console, so gpu_init() tries: times gpu_even / 255 all levels stay. */
extern int gpu_even; extern uint32_t gpu_white;
enum { OVER, TIMES, TWICE, INVERSE };                     /* picture = cel + (1 - alpha) * picture; picture * cel; picture + picture * cel; inverse picture where the cel is */
struct gpu_tex *gpu_tex_make(const uint32_t *key, int w, int h, int mode);       /* NULL: no room */
int gpu_tex_wide(const struct gpu_tex *t);               /* pixels of a row in memory */
void gpu_row(struct gpu_tex *t, int y, const uint16_t *pixels);        /* gpu_tex_wide() of them, 32 bytes aligned; bit 15: to be seen */
void gpu_row_done(void); void gpu_row_start(void); void gpu_tex_empty(struct gpu_tex *t);      /* nothing is to be seen: no need for memory */
struct gpu_v { float x, y, u, v; };
extern uint32_t gpu_add;                                 /* this is added to each pixel that gpu_strip() draws */
void gpu_strip(struct gpu_tex *t, const struct gpu_v *v, int n, uint32_t argb); void gpu_flat(const struct gpu_v *v, int n, uint32_t argb, int mode); int gpu_height(void);
int gpu_page(uint32_t to, int from, uint32_t mask, uint32_t color);    /* SPORT: 2 KB at once. 1: done */
void gpu_written(uint32_t addr);                         /* the program stored into a watched page */
void gpu_field(void);                                    /* once per field */
int video_holds(const void *pic);
void gpu_back(void);                                     /* all pictures back into the memory */
void gpu_forget(void);                                   /* the memory is a new one */
struct gpu_tex *gpu_tex_picture(uint32_t at, int width, int w, int h);                 /* a picture that the PowerVR has, from there on, as a texture; after gpu_begin() */
/* A colour table may have colours of its own for values below 9 of pixels without bit 15: these are seen to when a pixel is made. */
extern int gpu_low; extern uint32_t gpu_low_turn, gpu_low_used; extern uint8_t gpu_lows[3][9]; int gpu_low_stale(uint32_t used, uint32_t turn);      /* used: which of the 3 * 9 a texture has in it, made at that turn */ void gpu_low_set(const uint8_t *r, const uint8_t *g, const uint8_t *b);
static inline uint16_t gpu_color(uint16_t c) {
    if(!gpu_low || c & 0x8000) return c;
    int r = c >> 10 & 31, g = c >> 5 & 31, b = c & 31; if(r < 9) r = gpu_lows[0][r]; if(g < 9) g = gpu_lows[1][g]; if(b < 9) b = gpu_lows[2][b]; return r << 10 | g << 5 | b;
}
/* the screen */
int gpu_shows(uint32_t at, int width, int high, int top, uint32_t *base, int *row);      /* lines from here on are shown: 1 if the PowerVR has them; which buffer, which row of it */
void gpu_lost(void);                                     /* this program shows its pictures in a way that the PowerVR cannot */
void *gpu_picture(uint32_t base); void gpu_shown(void *picture, int first); void gpu_scene(void);
enum { WHY_BUFFER, WHY_WIDTH, WHY_LOCKED, WHY_WAY, WHY_FRAME, WHY_MARIA, WHY_TEXTURE, WHY_READ, WHY_MASK, WHY_STORES, WHY_COLORS, WHY_COPY, WHY_N };        /* what the PowerVR was of no use for */
extern uint32_t gpu_why[WHY_N], gpu_what;
extern struct gpu_stats { uint32_t cels, other, verts, made, back, scenes, pixels, stores; } gpu_stats;
void machine_watch(uint32_t at, uint32_t bytes, int on); /* arm_jit.c: gpu_written() for stores there */
#endif
#endif
