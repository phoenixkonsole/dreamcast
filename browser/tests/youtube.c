/* Checks yt_net.c on a PC, see youtube.sh. (c) 2026 Pascal Papara, GPL v2. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "yt_net.h"

static void wait_for(struct yt_get *g)
{
	while (g->busy) {
		yt_poll();
		if (yt_test == NULL)
			usleep(2000);
	}
}

static int search(const char *words, bool print)
{
	static struct yt_video v[YT_RESULTS];
	struct yt_search s = { .videos = v };
	struct yt_get g = { .sink = yt_search_data, .ud = &s };
	char *post = yt_search_post(words, false);
	yt_start(&g, YT_SEARCH, post, -1, 0);
	free(post);
	wait_for(&g);
	yt_search_end(&s);
	if (g.failed)
		printf("search: %s\n", g.error);
	for (int i = 0; print && i < s.count; i++)
		printf("  %s %-8s %s | %s | %s\n", v[i].id, v[i].live ? "live" : v[i].length, v[i].title, v[i].channel, v[i].info);
	yt_end(&g);
	return s.count;
}

static void link_is(const char *url, int kind, const char *what)
{
	char out[64];
	int k = yt_link(url, out, sizeof(out));
	if (k != kind || (k < 3 && strcmp(out, what)))
		printf("LINK %s: %d %s\n", url, k, out), exit(1);
}

/* counts the samples and writes them one after the other */
static void film(const char *name, uint32_t from, uint32_t to, const char *out)
{
	struct yt_get g = { 0 };
	struct yt_track t;
	int count = 0;
	int64_t last = -1;
	FILE *f = fopen(out, "wb");
	yt_start(&g, name, NULL, 0, to);
	wait_for(&g);
	assert(!g.failed && yt_track_parse(&t, g.data, g.len, from));
	for (size_t cut = 0; cut < g.len; cut += 7) {             /* a broken file must not crash */
		struct yt_track b;
		uint8_t *copy = malloc(cut ? cut : 1);
		memcpy(copy, g.data, cut);
		yt_track_parse(&b, copy, cut, from);
		yt_track_free(&b);
		free(copy);
	}
	fwrite(t.extra, 1, t.extra_size, f);
	for (int i = 0; i < t.count; i++) {
		struct yt_piece p = { .size = t.parts[i].size };
		struct yt_get h = { .fixed = true, .room = p.size };
		h.data = p.data = malloc(p.size);
		yt_start(&h, name, NULL, t.parts[i].offset, t.parts[i].offset + p.size - 1);
		while (h.busy) {
			yt_poll();
			p.got = h.len;
			assert(yt_piece_parse(&t, &p));
		}
		assert(p.got == p.size && p.count > 0);
		for (int s = 0; s < p.count; s++) {
			fwrite(p.data + p.samples[s].offset, 1, p.samples[s].size, f);
			if (p.samples[s].time > last)
				last = p.samples[s].time;
		}
		count += p.count;
		srand(i);
		for (int k = 0; k < 3000; k++) {                /* neither a broken part */
			struct yt_piece b = { .size = p.size, .got = p.size, .data = malloc(p.size) };
			memcpy(b.data, p.data, p.size);
			for (int j = 0; j < 4; j++)
				b.data[rand() % 400] = rand();
			yt_piece_parse(&t, &b);
			yt_piece_free(&b);
		}
		yt_piece_free(&p);
		yt_end(&h);
	}
	printf("%s: %d parts, %d samples, last at %.2f s, extra %d bytes\n", name, t.count, count,
	       (double)last / t.scale, t.extra_size);
	yt_track_free(&t);
	yt_end(&g);
	fclose(f);
}

int main(int argc, char **argv)
{
	char b[8];
	struct yt_player p;

	yt_ca = "none.pem";             /* the second one has to help */
	yt_ca_all = getenv("CURL_CA_BUNDLE");
	assert(yt_ca_all != NULL);
	link_is("https://www.youtube.com/watch?v=jNQXAC9IVRw&t=3", 1, "jNQXAC9IVRw");
	link_is("https://m.youtube.com/shorts/jNQXAC9IVRw?x=1", 1, "jNQXAC9IVRw");
	link_is("https://youtu.be/jNQXAC9IVRw", 1, "jNQXAC9IVRw");
	link_is("https://duckduckgo.com/l/?uddg=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3DjNQXAC9IVRw&rut=1", 1, "jNQXAC9IVRw");
	link_is("https://www.youtube.com/results?search_query=sega+dreamcast", 2, "sega dreamcast");
	link_is("https://www.youtube.com/", 3, "");
	link_is("https://example.com/?u=https://www.youtube.com/", 0, "");
	link_is("https://notyoutube.com/watch?v=jNQXAC9IVRw", 0, "");
	yt_unescape(b, sizeof(b), "a\\u00e4\\ud83d\\ude00x", 21);
	assert(strcmp(b, "aä😀") == 0);
	yt_unescape(b, sizeof(b), "abcdeää", 9);
	assert(strcmp(b, "abcdeä") == 0);
	assert(!yt_player_parse(&p, "{\"playabilityStatus\":{\"status\":\"LOGIN_REQUIRED\",\"reason\":\"Sign in\"}}") &&
	       strcmp(p.reason, "Sign in") == 0);
	yt_test = argv[1];
	printf("stored answer: %d videos\n", search("x", true));
	struct yt_get g = { 0 };
	yt_start(&g, YT_PLAYER, "", -1, 0);
	wait_for(&g);
	assert(yt_player_parse(&p, (char *)g.data));
	film(p.video.url, p.video.index_from, p.video.index_to, argv[2]);
	film(p.audio.url, p.audio.index_from, p.audio.index_to, argv[3]);
	yt_player_free(&p);
	yt_end(&g);
	if (argc > 4) {
		yt_test = NULL;
		int n = search(argv[4], false);
		printf("YouTube itself: %d videos\n", n);
		if (n == 0)
			return 1;
	}
	return 0;
}
