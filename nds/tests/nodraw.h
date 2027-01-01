/* A picture that nobody sees, for jittest.c. (c) 2026 Pascal Papara. GPL v3 or later. */
struct Place place[2]; int smooth_all; static Corner nowhere[64];
void draw_look(const Look *l) { } Corner *draw_room(int n) { return nowhere; } void draw_done(int n) { } int tex_new(int w, int h, int f) { return -1; } void tex_free(int t) { }
void tex_tile8(int t, int x, int y, const u8 *p) { } void tex_tile16(int t, int x, int y, const u16 *p) { } void tex_done(void) { } int tex_target(int o) { return -1; }
void draw_palette(int f, int n, const u16 *p) { } void draw_show(int s) { } int draw_capture(int t) { return 0; } int draw_late(void) { return 0; } void draw_fog(const u8 *d, u32 c, float f, float t) { }
void sound_out(const s16 *p, int n) { }
