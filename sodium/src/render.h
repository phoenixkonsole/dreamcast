/* Sodium Nights: drawing. (c) 2026 Pascal Papara, GPL v3 */
#ifndef SN_RENDER_H
#define SN_RENDER_H
#include "game.h"
enum { V_CHASE, V_FAR, V_BUMPER, NVIEW, V_SHOW };          /* V_SHOW: round the parked car */
typedef struct { uint16_t first, n, nvert, part; uint32_t vert; } Piece;         /* batches first .. n of a model */
typedef struct {
    Piece piece[4][12]; int npiece[4], lods; BatchRec *batch; uint16_t *index; CarVert *vert; int *tex; int ntex, rim, isrim;      /* near, less, far */
    void *skin; uint8_t *book; float lights[2][3], wr, wx[2]; int ok;      /* wheel: radius, inner and outer side */
} Model;
extern Model models[NCAR], rims[NRACER]; extern int stat_tris, stat_corners; extern const Catalog *catalog; extern float showyaw, showfar;
static inline const TownEntry *town_entry(int i) { return (const TownEntry *)(catalog + 1) + i; }
static inline const CarEntry *car_entry(int i) { return (const CarEntry *)town_entry(catalog->ntown) + i; }
static inline const CarEntry *civil_entry(int i) { return car_entry(catalog->ncar) + i; }
static inline const FileEntry *song_entry(int i) { return (const FileEntry *)civil_entry(catalog->ncivil) + i; }
int  render_init(const uint8_t *ui);
int  render_fx(const uint8_t *file, uint32_t size);     /* smoke, sparks, fire, light, leaves */
void render_smear(int on);                               /* room for the picture before the picture: only while there is one to spare */
int  render_town(uint8_t *file, int (*more)(void *to, uint32_t n));        /* file: what stands before the pictures, it has to stay; more: brings the pictures */
void render_drop_town(void);
int  render_room(uint32_t bytes);                       /* for the pictures of a city, once */
int  render_car(int slot, const uint8_t *file, uint32_t size, const Build *b);        /* takes what it needs from the file; b NULL: other traffic, colour: which skin */
int  render_civil(int slot, const uint8_t *file, uint32_t size, int skin);
int  render_rim(int slot, const uint8_t *file, uint32_t size);
void render_paint(int slot, const uint8_t *file, const Build *b);          /* only other colours */
void render_drop_cars(void);
void render_reset(void);
void render_frame(void (*overlay)(void), float dt, int scene);             /* scene 0: nothing, 1: the city, 2: the garage */
void render_time(uint32_t us);                           /* how long the last picture took to make: the next shows more or less */
/* overlay */
float text(float x, float y, float size, uint32_t c, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
float text_width(float size, const char *s);
void  center(float x, float y, float size, uint32_t c, const char *s);
void  box(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom);
void  slab(float x0, float y0, float x1, float y1, float lean, uint32_t left, uint32_t right);
void  line(float x0, float y0, float x1, float y1, float w, uint32_t c);
void  dot(float x, float y, float r, uint32_t c);
void  hud(void);
void  minimap(const TownEntry *t, float x, float y, float size, int cars);
void  clock_text(char *b, float t);
uint32_t shade_of(uint32_t c, float k);
#endif
