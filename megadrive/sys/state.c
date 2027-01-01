/* Saved states, see state.h. In front of the packed parts is which game and which build of this program they belong to. Between two
 * pictures no processor is running, so nothing of the recompilers has to be kept: they start anew. (c) 2026 Pascal Papara, GPL v2 or later */
#include <string.h>
#include "cd.h"
#include "state.h"
typedef struct { char id[4]; u32 game, shape, size; } Head;
void state(State *s, void *p, u32 n) {
	s->shape = (s->shape ^ n) * 16777619u; s->size += n; if (s->bad || s->mode == STATE_LOOK) return;
	if (s->mode == STATE_SAVE ? pack_flow(p, n, &s->f) : unpack_flow(&s->f, p, n)) s->bad = 1;
}
static u32 fold(const void *p, u32 n) { u32 h = 2166136261u; for (u32 i = 0; i < n; i++) h = (h ^ ((const u8 *)p)[i]) * 16777619u; return h; }
static void head(Head *h) {
	State s; memset(&s, 0, sizeof s); md_state(&s); memcpy(h->id, "MDQ1", 4); h->shape = s.shape; h->size = s.size;
	if (!(md.kind & MD_CD)) { h->game = fold(md.rom, 0x200) ^ md.rom_size; return; }
	h->game = cddisc.leadout * 16777619u ^ cddisc.tracks; for (int i = 0; i < cddisc.tracks; i++) h->game = (h->game ^ cddisc.track[i].lba) * 16777619u;
	h->game ^= md.kind;
}
u32 state_game(u32 *size) { Head h; head(&h); *size = h.size; return h.game; }
u32 state_save(u8 *to, u32 room) {
	Head h; head(&h); if (room < sizeof h) return 0; memcpy(to, &h, sizeof h);
	State s; memset(&s, 0, sizeof s); s.mode = STATE_SAVE; s.f.p = to + sizeof h; s.f.end = to + room; md_state(&s); return s.bad ? 0 : s.f.p - to;
}
int state_load(const u8 *from, u32 n) {
	Head h, g; head(&h); if (n < sizeof h) return 0; memcpy(&g, from, sizeof g); if (memcmp(&h, &g, sizeof h)) return 0;
	State s; memset(&s, 0, sizeof s); s.mode = STATE_LOAD; s.f.p = (u8 *)from + sizeof h; s.f.end = (u8 *)from + n; md_state(&s); return !s.bad;
}
