#ifndef CHIP_H
#define CHIP_H
typedef struct {
    uint32_t pt;
    uint16_t pos, ctl;
    int vstart, vstop;
    uint8_t a[8], b[8], w, armed, dma;                          /* w: bytes of a line of each plane */
} sprite;
static inline void sprite_pos(sprite *s, unsigned v) { s->pos = (uint16_t)v; s->vstart = (s->vstart & 0x300) | v >> 8; }
static inline void sprite_ctl(sprite *s, unsigned v)
{
    s->ctl = (uint16_t)v; s->armed = 0;
    s->vstart = s->pos >> 8 | (int)(v & 4) << 6 | (int)(v & 0x40) << 3;
    s->vstop = (int)(v >> 8) | (int)(v & 2) << 7 | (int)(v & 0x20) << 4;
}
typedef struct {
    uint32_t cop1lc, cop2lc, bplpt[8], bltpt[4];                /* bltpt: A B C D */
    int16_t bltmod[4], bpl1mod, bpl2mod;
    uint16_t bltdat[4], bltbhold, bltcon0, bltcon1, bltafwm, bltalwm, bltsizv;
    uint16_t bplcon0, diwstrt, diwstop, diwhigh, fmode;
    int ddfstrt, ddfstop;
    uint8_t diwhigh_set, bltzero;
    sprite spr[8];
} chip_regs;
extern chip_regs C;
#define LOG_MAX 128
typedef struct {
    struct { int16_t h; uint16_t r, v; } e[LOG_MAX];            /* writes of this line that the picture sees, by their time */
    int n, bytes, ddf, end, unit;
    uint32_t pt[8];
    uint8_t bpl, spr_done, planes, res, window;                 /* bpl: 0 not fetched, 1 begun, 2 done */
} line_log;
extern line_log L;
void chip_write(unsigned r, unsigned v, int h);
#define ONLY_SEEN(w) (((w) & 0x1C1) == 0x180 || ((w) & 0x1FB) == 0x102 || ((w) & 0x1FF) == 0x1FE)    /* colours, BPLCON1, BPLCON3, and nothing */
int lisa_colours(const uint16_t *p, const uint16_t *e);
void lisa_reset(void);
void lisa_line(void);
void lisa_frame(void);
void lisa_catch_up(int h); void lisa_now(int h, unsigned r, unsigned v);
uint32_t lisa_clxdat(void);
uint32_t lisa_color(unsigned r);
#endif
