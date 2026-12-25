/* What media.c finds in a file must be what ffmpeg finds: media FILE|URL OUT [SEEK_MS] */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "media.h"
static uint64_t now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
int main(int n, char **a)
{
	struct media m = { 0 };
	uint8_t *whole = NULL;
	struct media_sample s;
	FILE *o[2];
	char name[200];
	int r, k, idle = 0;
	yt_ca = yt_ca_all = getenv("CURL_CA_BUNDLE");
	if (a[1][0] == '=') {
		FILE *f = fopen(a[1] + 1, "rb"); fseek(f, 0, SEEK_END); long z = ftell(f); rewind(f);
		uint8_t *d = malloc(z); if (fread(d, 1, z, f) != (size_t)z) return 2; fclose(f);
		r = media_open_memory(&m, whole = d, z) ? 1 : -1;
	} else {
		if (a[1][0] != 'h') yt_test = ".";
		m.url = a[1];
		while ((r = media_open(&m, now())) == 0) { yt_poll(); usleep(200); }
	}
	if (r < 0) { printf("%s: refused: %s\n", a[1], m.error); media_free(&m); return 1; }
	for (k = 0; k < 2; k++) { sprintf(name, "%s.%c", a[2], "va"[k]); o[k] = fopen(name, "wb"); }
	if (n > 3) for (k = 0; k < 2; k++) {
		struct media_track *t = k ? &m.a : &m.v; int i = 0;
		if (!t->there) continue;
		while (i + 1 < t->t.count && (int64_t)t->t.parts[i + 1].start * 1000 / t->t.scale <= atoi(a[3])) i++;
		media_to(t, i);
	}
	if (n > 3) media_seek(&m);
	int count[2] = { 0 }; int64_t last[2] = { 0 }, first[2] = { -1, -1 };
	for (;;) {
		int ends = 0, did = 0;
		if (!media_feed(&m, now())) { printf("%s: broken: %s\n", a[1], m.error); break; }
		yt_poll();
		for (k = 0; k < 2; k++) {       /* both keep pace, as in the player */
			struct media_track *t = k ? &m.a : &m.v, *u = k ? &m.v : &m.a;
			if (t->there && u->there && last[k] * 1000 / t->t.scale > last[!k] * 1000 / u->t.scale + 500 && media_peek(&m, u, &s) >= 0) continue;
			r = media_peek(&m, t, &s);
			ends += r < 0;
			if (r != 1) continue;
			fwrite(media_bytes(&m, &s), 1, s.size, o[k]);
			if (first[k] < 0) first[k] = s.time;
			last[k] = s.time; count[k]++; did = 1;
			media_next(&m, t);
		}
		media_loaded(&m, &m.v); media_loaded(&m, &m.a);
		if (ends == 2) break;
		if (!did) { if (++idle > 200000) { printf("%s: hangs\n", a[1]); break; } usleep(100); } else idle = 0;
	}
	printf("%s: video %d (%.2f - %.2f s, %d points), sound %d (%.2f - %.2f s, %d points)\n", a[1], count[0], m.v.there ? (double)first[0] / m.v.t.scale : 0,
	       m.v.there ? (double)last[0] / m.v.t.scale : 0, m.v.t.count, count[1], m.a.there ? (double)first[1] / m.a.t.scale : 0, m.a.there ? (double)last[1] / m.a.t.scale : 0, m.a.t.count);
	fclose(o[0]); fclose(o[1]);
	media_free(&m);
	free(whole);
	return 0;
}
