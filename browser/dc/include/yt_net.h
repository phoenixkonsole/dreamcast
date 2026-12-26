/*
 * YouTube without the screen: requests, answers, films in pieces (MP4).
 * (c) 2026 Pascal Papara, GPL v2. Also builds on a PC, see browser/tests/youtube.sh.
 */
#ifndef YT_NET_H
#define YT_NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <curl/curl.h>

/* ---- requests. All of them run side by side in yt_poll(), in one thread. */
struct yt_get {
	CURL *curl;                     /* kept, with its connection */
	FILE *file;                     /* test discs: the answer comes from the disc */
	struct curl_slist *head;
	char *url, *post;
	uint8_t *data;                  /* grows, unless fixed */
	size_t len, room, limit;
	bool fixed, busy, failed;
	void (*sink)(void *ud, const char *data, size_t size);  /* instead of data */
	void *ud;
	int64_t left;                   /* of the file */
	char error[96];
	bool ranged;
	bool any;                       /* any server: also http, by the name of a browser */
	bool final;                     /* to ask again would not help */
	int64_t total;                  /* of the file, 0: not known */
};

extern const char *yt_test;             /* folder with search.json, player.json, thumb.jpg; or NULL */
extern const char *yt_ca, *yt_ca_all;  /* authorities: Google's, and all */

/* from < 0: the whole answer */
bool yt_start(struct yt_get *g, const char *url, const char *post, int64_t from, int64_t to);
void yt_poll(void);
void yt_cancel(struct yt_get *g);       /* stops, keeps the connection */
void yt_end(struct yt_get *g);          /* frees everything but fixed data */

/* ---- strings of the answers */
/* the string after key and before end; NULL if there is none. Ends at a quote. */
const char *yt_value(const char *s, const char *end, const char *key, size_t *len);
/* without the escapes of JSON, never cut inside of a letter */
void yt_unescape(char *to, size_t size, const char *s, size_t len);

/* ---- search */
struct yt_video {
	char id[12], title[128], channel[48], info[72], length[12];
	bool live;
};
#define YT_RESULTS 30
struct yt_search {
	struct yt_video *videos;
	int count;
	char *buf;
	size_t len;
};
char *yt_search_post(const char *query, bool german);   /* from malloc */
void yt_search_data(void *search, const char *data, size_t size);       /* a sink */
void yt_search_end(struct yt_search *s);
#define YT_SEARCH "https://www.youtube.com/youtubei/v1/search?prettyPrint=false"

/* ---- address of a film */
struct yt_format {
	char *url;
	uint32_t index_from, index_to;
};
struct yt_player {
	struct yt_format video, audio;
	char reason[160];               /* why there is none */
	char title[128];
};
#define YT_PLAYER "https://www.youtube.com/youtubei/v1/player?prettyPrint=false"
char *yt_player_post(const char *id, bool german);
bool yt_player_parse(struct yt_player *p, const char *answer);
void yt_player_free(struct yt_player *p);
/* a link to YouTube: 1 a film (id), 2 a search (out: words), 3 the site, 0 something else */
int yt_link(const char *url, char *out, size_t size);

/* ---- films */
struct yt_part { uint32_t offset, size, start, duration; };     /* bytes; time in units of index_scale */
struct yt_track {
	uint32_t scale, index_scale;
	uint8_t extra[256];             /* avcC or AudioSpecificConfig */
	int extra_size;
	uint32_t default_duration, default_size, default_flags;
	struct yt_part *parts;
	int count;
};
struct yt_sample { uint32_t offset, size; int64_t time; };      /* time of showing, in units of scale */
struct yt_piece {                                               /* a part while it is loaded */
	uint8_t *data;
	size_t size, got, seen;
	struct yt_sample *samples;
	int count, at, number;
};

/* data: the file up to the end of its index */
bool yt_track_parse(struct yt_track *t, const uint8_t *data, size_t size, uint32_t index_from);
void yt_track_free(struct yt_track *t);
bool yt_piece_parse(const struct yt_track *t, struct yt_piece *p);      /* false: broken */
void yt_piece_free(struct yt_piece *p);

/* the content of the first box of a type; NULL if it is missing or cut */
const uint8_t *yt_box(const uint8_t *p, const uint8_t *end, const char *type, const uint8_t **stop);
bool yt_codec(struct yt_track *t, const uint8_t *p, const uint8_t *end);      /* from an stsd: t->extra */

#endif
