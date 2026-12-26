/* Redline Atlas: drawing. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RA_RENDER_H
#define RA_RENDER_H
#include "game.h"
typedef struct { CarHead *h; pvr_ptr_t tex; int skin; float lift; } Model;
enum { V_CHASE, V_BUMPER, V_FAR, NVIEW, V_SHOW };        /* V_SHOW: round the parked car */
extern Model models[NCAR]; extern int stat_quads; extern const Catalog *catalog; extern float showyaw;
static inline const TrackEntry *track_entry(int i) { return (const TrackEntry *)(catalog + 1) + i; }
static inline const CarEntry *car_entry(int i) { return (const CarEntry *)(track_entry(catalog->ntrack)) + i; }
static inline const CarEntry *civil_entry(int i) { return car_entry(catalog->ncar) + i; }
static inline const CarEntry *police_entry(int i) { return civil_entry(catalog->ncivil) + i; }
static inline const SongEntry *song_entry(int i) { return (const SongEntry *)police_entry(catalog->npolice) + i; }
int  render_init(const uint8_t *ui);
int  render_track(uint8_t *file);                         /* loads the pictures; the file has to stay */
void render_drop_track(void);
int  render_car(int slot, CarHead *h, int skin);          /* the slot takes the file */
void render_reset(void);
void render_frame(void (*overlay)(void), float dt, int scene);
/* overlay */
float text(float x, float y, float size, uint32_t c, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
float text_width(float size, const char *s);
void  center(float x, float y, float size, uint32_t c, const char *s);
void  box(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom);
void  line(float x0, float y0, float x1, float y1, float w, uint32_t c);
void  dot(float x, float y, float r, uint32_t c);
void  hud(void);
void  minimap(const TrackEntry *t, float x, float y, float size, int cars);
void  clock_text(char *b, float t);
#endif
