/* Loads programs: EBOOT.PBP, ELF and PRX files that are not encrypted. Encrypted ones are refused.
 * (c) 2026 Pascal Papara. GPL v3 or later. */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "psp.h"
#include "file.h"
#include "native.h"
Module module; const char *load_error = "";
typedef struct { u32 type, off, va, pa, filesz, memsz, flags, align; } Ph;
typedef struct { u32 name, type, flags, addr, off, size, link, info, align, entsize; } Sh;
static int fail(const char *t) { load_error = t; return -1; }

/* Relocations of a PRX. n: pairs of place and kind; a HI16 needs the LO16 that comes behind it: when that is not in this piece yet, it says
 * from where on it has to be read once more */
static int relocate(u32 *r, int n, const Ph *ph, int nph, u32 base, int last) {
	for (int i = 0; i < n; i++) {
		u32 kind = r[i * 2 + 1] & 255, o = r[i * 2 + 1] >> 8 & 255, a = r[i * 2 + 1] >> 16 & 255; if (o >= (u32)nph || a >= (u32)nph) continue;
		u32 at = r[i * 2] + ph[o].va + base, add = ph[a].va + base; if (!good(at)) continue; u32 *w = AT(at & ~3u);
		switch (kind) {
		case 2: *w += add; break;
		case 4: *w = (*w & 0xFC000000) | ((*w + (add >> 2)) & 0x3FFFFFF); break;
		case 5: {
			s16 lo = 0; int k = i + 1; for (; k < n; k++) if ((r[k * 2 + 1] & 255) == 6) { u32 o2 = r[k * 2 + 1] >> 8 & 255; u32 at2 = r[k * 2] + ph[o2].va + base; if (good(at2)) lo = M32(at2); break; }
			if (k == n && !last && i) return i;
			u32 v = (*w << 16) + lo + add; *w = (*w & 0xFFFF0000) | ((v - (s16)v) >> 16 & 0xFFFF); break; }
		case 6: case 1: *w = (*w & 0xFFFF0000) | ((*w + add) & 0xFFFF); break;
		}
	}
	return n;
}
#define PIECE 4096
static int relocations(File *f, u32 off, u32 size, const Ph *ph, int nph, u32 base) {
	u32 *r = malloc(PIECE * 8); if (!r) return 0;
	for (u32 at = 0, all = size / 8; at < all; ) { int n = all - at < PIECE ? all - at : PIECE; file_seek(f, off + at * 8); if (file_read(f, r, n * 8) < n * 8) break; at += relocate(r, n, ph, nph, base, at + n == all); }
	free(r); return 1;
}
int plat_touched(u32 at);
/* memory nobody has used yet is empty, and on the Dreamcast it does not even exist: that is how it should stay */
static void empty(u32 at, u32 n) { while (n) { u32 k = 0x10000 - (at & 0xFFFF); if (k > n) k = n; if (plat_touched(at)) memset(AT(at), 0, k); at += k; n -= k; } }
int load_program(const char *path, Module *m) {
	File *f = file_open(path); if (!f) return fail("The program is not there"); u32 start = 0, h[13]; int r = -1; Ph *ph = NULL; Sh *sh = NULL;
	if (file_read(f, h, 52) < 40) { fail("The program is too short"); goto out; }
	if (h[0] == 0x50425000) { start = h[8]; file_seek(f, start); if (file_read(f, h, 52) < 40) { fail("The program is too short"); goto out; } }
	if (h[0] == 0x5053507E) { fail("The program is encrypted"); goto out; }
	if (h[0] != 0x464C457F || (h[4] >> 16) != 8) { fail("This is no program of the PSP"); goto out; }
	int nph = h[11] & 0xFFFF, nsh = h[12] & 0xFFFF, prx = (h[4] & 0xFFFF) != 2; if (nph < 1 || nph > 16 || nsh > 200) { fail("The program is damaged"); goto out; }
	ph = calloc(nph, sizeof *ph); sh = calloc(nsh + 1, sizeof *sh); file_seek(f, start + h[7]); file_read(f, ph, nph * 32); if (nsh && h[8]) { file_seek(f, start + h[8]); if (file_read(f, sh, nsh * 40) < nsh * 40) nsh = 0; }
	u32 low = ~0u, top = 0; for (int i = 0; i < nph; i++) if (ph[i].type == 1 && ph[i].memsz) { if (ph[i].va < low) low = ph[i].va; if (ph[i].va + ph[i].memsz > top) top = ph[i].va + ph[i].memsz; }
	if (top <= low) { fail("The program is empty"); goto out; }
	u32 base = 0, uid = 0; if (prx) { u32 at = mem_alloc("program", 3, top, 0x1000, &uid); if (!at) { fail("There is no room for the program"); goto out; } base = at; }
	else if (!good(low) || !good(top - 1) || !mem_alloc("program", 2, top - (low & ~255u), low & ~255u, &uid)) { fail("The program lies where there is no memory"); goto out; }
	memset(m, 0, sizeof *m); m->uid = uid; m->base = base + low; m->end = base + top; m->entry = h[6] + base;
	for (int i = 0; i < nph; i++) if (ph[i].type == 1 && ph[i].memsz) { file_seek(f, start + ph[i].off); u32 n = ph[i].filesz < ph[i].memsz ? ph[i].filesz : ph[i].memsz; if (n && file_read(f, AT(base + ph[i].va), n) != (int)n) { fail("The program is cut off"); goto out; } empty(base + ph[i].va + n, ph[i].memsz - n); }
	if (prx) {
		int found = 0;
		for (int i = 0; i < nsh; i++) if (sh[i].type == 0x700000A0 && sh[i].size >= 8) { found = 1; if (!relocations(f, start + sh[i].off, sh[i].size, ph, nph, base)) { fail("There is no room for the program"); goto out; } }
		if (!found) for (int i = 0; i < nph; i++) if (ph[i].type == 0x700000A0) found = relocations(f, start + ph[i].off, ph[i].filesz, ph, nph, base); else if (ph[i].type == 0x700000A1) { fail("This kind of PRX is not known"); goto out; }
	}
	u32 mi = 0; if (nsh) { char *names = NULL; u32 k = h[12] >> 16; if (k < (u32)nsh && (names = calloc(1, sh[k].size + 1))) { file_seek(f, start + sh[k].off); file_read(f, names, sh[k].size); for (int i = 0; i < nsh; i++) if (sh[i].name < sh[k].size && !strcmp(names + sh[i].name, ".rodata.sceModuleInfo")) mi = base + sh[i].addr; free(names); } }
	if (!mi) mi = base + ph[0].va + ((ph[0].pa & 0x7FFFFFFF) - ph[0].off);
	if (!good(mi) || !good(mi + 52)) { fail("The program has no description"); goto out; }
	m->attr = M16(mi); memcpy(m->name, AT(mi + 4), 27); m->gp = M32(mi + 32);
	for (u32 e = M32(mi + 36), end = M32(mi + 40); e < end && good(e) && M8(e + 8); e += M8(e + 8) * 4) {       /* what it offers: start, stop */
		int vars = M8(e + 9), funcs = M16(e + 10); u32 t = M32(e + 12); if (M32(e) || !good(t)) continue;
		for (int i = 0; i < funcs; i++) { u32 nid = M32(t + i * 4), at = M32(t + (funcs + vars + i) * 4); if (nid == 0xD632ACDB) m->start = at; if (nid == 0xCEE8593C) m->stop = at; }
	}
	if (!m->entry || h[6] == ~0u) m->entry = m->start;
	for (u32 s = M32(mi + 44), end = M32(mi + 48); s < end && good(s); ) {     /* what it wants */
		int words = M8(s + 8), funcs = M16(s + 10); u32 nids = M32(s + 12), at = M32(s + 16); const char *lib = str(M32(s)); if (words < 5) break;
		for (int i = 0; i < funcs; i++) { u32 p = at + i * 8; M32(p) = 0x03E00008; M32(p + 4) = OP_SYSCALL(hle_find(M32(nids + i * 4), lib)); }
		s += words * 4;
	}
	native_look(m->base, m->end); quake_look(m->base, m->end); own_look(m->base, m->end); cpu_forget(m->base, m->end); say("program %s: %08x to %08x, entry %08x, gp %08x", m->name, m->base, m->end, m->entry, m->gp); r = 0;
out:
	free(ph); free(sh); file_close(f); return r;
}
