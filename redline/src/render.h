/* Redline Atlas: drawing. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RA_RENDER_H
#define RA_RENDER_H
#include "game.h"
typedef struct { CarHead *h; pvr_ptr_t tex; int skin; float lift; } Model;
enum { V_CHASE, V_BUMPER, V_FAR, V_COCKPIT, NVIEW, V_SHOW, V_FLIGHT };        /* V_SHOW: round the parked car; V_FLIGHT: before the start */
typedef struct { pvr_ptr_t mem; pvr_poly_hdr_t h; int side, kind; } Pic;
enum { P_PHOTO, P_DASH, P_WHEEL, P_REVS, P_REVS_NIGHT, NCARPIC };          /* SHOWnn.BIN */
enum { P_250, P_250_NIGHT, P_400, P_400_NIGHT, P_7000, P_7000_NIGHT, NDIAL };     /* DIALS.BIN */
enum { SKY_DAY, SKY_NIGHT, SKY_RAIN, SKY_RAIN_NIGHT, SKY_MOON, NSKY };           /* SKYnn.BIN: what a car reflects, and the moon */
extern Pic fxpic, spikepic, skypic[NSKY]; extern int mirror_mode;    /* FX.BIN: star, lamp, ring, four rings on water; mirror: 0 from inside, 1 always, 2 never */
extern Pic carpic[NCARPIC], dialpic[NDIAL]; extern int highest, game_dials;      /* highest: revs where carpic[P_REVS] ends */
#define HELI NCAR                                         /* its place among the models: mesh 2 and 3 are the rotors, 4 a barrel */
extern Model models[NCAR + 1]; extern int stat_quads, stat_corners; extern const Catalog *catalog; extern float showyaw;
static inline const TrackEntry *track_entry(int i) { return (const TrackEntry *)(catalog + 1) + i; }
static inline const CarEntry *car_entry(int i) { return (const CarEntry *)(track_entry(catalog->ntrack)) + i; }
static inline const CarEntry *civil_entry(int i) { return car_entry(catalog->ncar) + i; }
static inline const CarEntry *police_entry(int i) { return civil_entry(catalog->ncivil) + i; }
static inline const SongEntry *song_entry(int i) { return (const SongEntry *)police_entry(catalog->npolice) + i; }
static inline const SongEntry *film_entry(int i) { return song_entry(catalog->nsong) + i; }
int  render_init(const uint8_t *ui);
int  render_track(uint8_t *file);                         /* loads the pictures; the file has to stay */
void render_drop_track(void);
int  render_car(int slot, CarHead *h, int skin);          /* the slot takes the file */
void render_reset(void);
void render_frame(void (*overlay)(void), float dt, int scene);
void render_font(const uint8_t *sheet);                   /* RLG1: other letters for what is large */
void render_flight(const float *points, int n, float t);  /* t: 0..1; n 0: no more */
int  pic_load(Pic *p, const void *data, int side, int kind);
void pic_free(Pic *p);
int  in_cockpit(void);
int  mirror_on(void);
/* overlay */
void  picture(const Pic *p, float x0, float y0, float x1, float y1, uint32_t c);
void  turned_picture(const Pic *p, float x, float y, float half, float angle, uint32_t c);
float text(float x, float y, float size, uint32_t c, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
float text_width(float size, const char *s);
void  center(float x, float y, float size, uint32_t c, const char *s);
void  box(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom);
void  line(float x0, float y0, float x1, float y1, float w, uint32_t c);
void  dot(float x, float y, float r, uint32_t c);
void  hud(void);
void  hud_party(void);                                /* for all players of g.party */
uint32_t player_colour(int h);
void  minimap(const TrackEntry *t, float x, float y, float size, int cars);
void  clock_text(char *b, float t);
#endif
