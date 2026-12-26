/*
 * YouTube without the screen: requests, answers, films in pieces (MP4).
 * (c) 2026 Pascal Papara, GPL v2.
 *
 * The interface of YouTube is not official and can change. If it refuses a film,
 * the reason is shown; nothing here tries to get around a refusal.
 */
#include <stdlib.h>
#include <string.h>

#include "yt_net.h"

const char *yt_test, *yt_ca = "/cd/res/ca-google.pem", *yt_ca_all = "/cd/res/ca.pem";
static CURLM *multi;
static struct yt_get *files[4];         /* requests answered from the disc */

/* --------------------------------------------------------------- requests */

static bool store(struct yt_get *g, const void *p, size_t n)
{
	if (g->sink != NULL) {
		g->sink(g->ud, p, n);
		return true;
	}
	if (g->len + n + 1 > g->room) {
		size_t room = g->len + n + 1 + g->room / 2;
		if (g->fixed) {
			if (g->len + n > g->room)
				return false;
		} else {
			uint8_t *d = room > g->limit ? NULL : realloc(g->data, room);
			if (d == NULL)
				return false;
			g->data = d;
			g->room = room;
		}
	}
	memcpy(g->data + g->len, p, n);
	g->len += n;
	if (!g->fixed)
		g->data[g->len] = 0;
	return true;
}

static size_t on_data(char *p, size_t size, size_t n, void *ud)
{
	struct yt_get *g = ud;
	long code = 0;

	curl_easy_getinfo(g->curl, CURLINFO_RESPONSE_CODE, &code);
	if (code < 200 || code > 299)
		return size * n;                /* the page of an error, not the answer */
	if (g->any && g->ranged && code != 206) {
		g->final = true;
		return 0;                       /* the start of the file again */
	}
	return store(g, p, size * n) ? size * n : 0;
}

static void finish(struct yt_get *g, const char *error)
{
	g->busy = false;
	g->failed = error != NULL;
	snprintf(g->error, sizeof(g->error), "%s", error != NULL ? error : "");
}

static bool start_file(struct yt_get *g, const char *url, int64_t from, int64_t to)
{
	char name[96];
	const char *n = strstr(url, "/v1/search") ? "/search.json" : strstr(url, "/v1/player") ? "/player.json" :
			strstr(url, "ytimg.com") ? "/thumb.jpg" : NULL;
	unsigned i = 0;

	if (n != NULL)
		snprintf(name, sizeof(name), "%s%s", yt_test, n);
	else
		snprintf(name, sizeof(name), "%s", url);
	while (i < 4 && files[i] != NULL)
		i++;
	g->file = i < 4 ? fopen(name, "rb") : NULL;
	if (g->file != NULL)
		setvbuf(g->file, NULL, _IONBF, 0);
	if (g->file == NULL) {
		finish(g, "no such file");
		return false;
	}
	fseek(g->file, 0, SEEK_END);
	g->total = ftell(g->file);
	fseek(g->file, 0, SEEK_SET);
	if (from > 0)
		fseek(g->file, from, SEEK_SET);
	g->left = from < 0 ? INT64_MAX : to - from + 1;
	files[i] = g;
	return true;
}

bool yt_start(struct yt_get *g, const char *url, const char *post, int64_t from, int64_t to)
{
	char range[48];

	yt_cancel(g);
	if (!g->fixed && g->sink == NULL) {
		free(g->data);
		g->data = NULL;
		g->room = 0;
	}
	if (g->limit == 0)
		g->limit = 2 * 1024 * 1024;
	g->len = 0;
	g->failed = g->final = false;
	g->ranged = from > 0;
	g->busy = true;
	if (yt_test != NULL || strncmp(url, "file://", 7) == 0)
		return start_file(g, strncmp(url, "file://", 7) == 0 ? url + 7 : url, from, to);
	if (multi == NULL) {
		multi = curl_multi_init();
		curl_multi_setopt(multi, CURLMOPT_MAXCONNECTS, 4L);
	}
	if (g->curl == NULL)
		g->curl = curl_easy_init();
	free(g->url);
	free(g->post);
	g->url = strdup(url);
	g->post = post != NULL ? strdup(post) : NULL;
	if (multi == NULL || g->curl == NULL || g->url == NULL || (post != NULL && g->post == NULL)) {
		finish(g, "out of memory");
		return false;
	}
	CURL *c = g->curl;
	curl_easy_reset(c);                     /* the connection stays */
	curl_easy_setopt(c, CURLOPT_URL, g->url);
	curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
	if (g->any) {
		curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
		curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
		curl_easy_setopt(c, CURLOPT_USERAGENT, "Mozilla/5.0 (Dreamcast) NetSurf/3.11");
		if (yt_ca_all != NULL)
			curl_easy_setopt(c, CURLOPT_CAINFO, yt_ca_all);
	} else if (yt_ca != NULL)
		curl_easy_setopt(c, CURLOPT_CAINFO, yt_ca);
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 100L);     /* a dead connection */
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 20L);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, g);
	curl_easy_setopt(c, CURLOPT_PRIVATE, g);
	if (from >= 0) {
		snprintf(range, sizeof(range), "%lld-%lld", (long long)from, (long long)to);
		curl_easy_setopt(c, CURLOPT_RANGE, range);
	} else
		curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "gzip");
	if (post != NULL) {
		if (g->head == NULL)
			g->head = curl_slist_append(NULL, "Content-Type: application/json");
		curl_easy_setopt(c, CURLOPT_HTTPHEADER, g->head);
		curl_easy_setopt(c, CURLOPT_POSTFIELDS, g->post);
	}
	if (curl_multi_add_handle(multi, c) != CURLM_OK) {
		finish(g, "curl");
		return false;
	}
	return true;
}

static void poll_file(int i)
{
	struct yt_get *g = files[i];
	char *part = malloc(16384);
	size_t want = g->left < 16384 ? (size_t)g->left : 16384, n = part ? fread(part, 1, want, g->file) : 0;

	if (n > 0 && !store(g, part, n))
		n = 0;
	free(part);
	g->left -= n;
	if (n == 0 || g->left == 0) {
		fclose(g->file);
		g->file = NULL;
		files[i] = NULL;
		finish(g, NULL);
	}
}

void yt_poll(void)
{
	CURLMsg *m;
	int n;

	for (int i = 0; i < 4; i++)
		if (files[i] != NULL)
			poll_file(i);
	if (multi == NULL)
		return;
	curl_multi_perform(multi, &n);
	while ((m = curl_multi_info_read(multi, &n)) != NULL) {
		struct yt_get *g = NULL;
		CURLcode r = m->data.result;
		CURL *c = m->easy_handle;
		long code = 0;
		char text[32];

		if (m->msg != CURLMSG_DONE)
			continue;
		curl_easy_getinfo(c, CURLINFO_PRIVATE, (char **)&g);
		curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
		curl_multi_remove_handle(multi, c);
		/* Every connection keeps its list of authorities in memory. The short one is
		 * tried first; if YouTube changes its authority, the whole list decides. */
		if (r == CURLE_PEER_FAILED_VERIFICATION && yt_ca != yt_ca_all && !g->any) {
			yt_ca = yt_ca_all;
			curl_easy_setopt(c, CURLOPT_CAINFO, yt_ca);
			if (curl_multi_add_handle(multi, c) == CURLM_OK)
				continue;
		}
		snprintf(text, sizeof(text), "HTTP %ld", code);
		if (code >= 400 && code < 500)
			g->final = true;
		if (code == 206) {
			struct curl_header *h;
			const char *slash;
			if (curl_easy_header(c, "Content-Range", 0, CURLH_HEADER, -1, &h) == CURLHE_OK &&
			    (slash = strchr(h->value, '/')) != NULL && slash[1] != '*')
				g->total = strtoll(slash + 1, NULL, 10);
		} else if (code == 200 && r == CURLE_OK) {
			g->total = g->len;
		}
		finish(g, r != CURLE_OK ? curl_easy_strerror(r) : code < 200 || code > 299 ? text : NULL);
	}
}

void yt_cancel(struct yt_get *g)
{
	if (!g->busy)
		return;
	for (int i = 0; i < 4; i++)
		if (files[i] == g) {
			fclose(g->file);
			g->file = NULL;
			files[i] = NULL;
		}
	if (g->curl != NULL && multi != NULL)
		curl_multi_remove_handle(multi, g->curl);
	g->busy = false;
}

void yt_end(struct yt_get *g)
{
	yt_cancel(g);
	if (g->curl != NULL)
		curl_easy_cleanup(g->curl);
	curl_slist_free_all(g->head);
	free(g->url);
	free(g->post);
	if (!g->fixed)
		free(g->data);
	memset(g, 0, sizeof(*g));
}

/* ---------------------------------------------------------------- strings */

const char *yt_value(const char *s, const char *end, const char *key, size_t *len)
{
	const char *p = strstr(s, key), *q;

	if (p == NULL || (end != NULL && p >= end))
		return NULL;
	p += strlen(key);
	for (q = p; *q != 0 && *q != '"'; q++)
		if (*q == '\\' && q[1] != 0)
			q++;
	*len = q - p;
	return p;
}

static int hex4(const char *s)
{
	int v = 0;
	for (int i = 0; i < 4; i++) {
		int c = s[i] | 0x20;
		if (c >= '0' && c <= '9')
			v = v << 4 | (c - '0');
		else if (c >= 'a' && c <= 'f')
			v = v << 4 | (c - 'a' + 10);
		else
			return -1;
	}
	return v;
}

void yt_unescape(char *to, size_t size, const char *s, size_t len)
{
	const char *end = s + len;
	char *o = to, *last = to + size - 1;

	while (s < end) {
		unsigned c = (unsigned char)*s++;
		int n = 0;
		if (c == '\\' && s < end) {
			int v;
			c = (unsigned char)*s++;
			if (c == 'u' && end - s >= 4 && (v = hex4(s)) >= 0) {
				s += 4;
				if (v >= 0xd800 && v < 0xdc00 && end - s >= 6 && s[0] == '\\' && s[1] == 'u' && hex4(s + 2) >= 0xdc00) {
					v = 0x10000 + ((v - 0xd800) << 10) + (hex4(s + 2) - 0xdc00);
					s += 6;
				}
				char b[4];
				if (v < 0x80) {
					b[n++] = v < 32 ? ' ' : v;
				} else if (v < 0x800) {
					b[n++] = 0xc0 | v >> 6;
				} else if (v < 0x10000) {
					b[n++] = 0xe0 | v >> 12;
					b[n++] = 0x80 | (v >> 6 & 63);
				} else {
					b[n++] = 0xf0 | v >> 18;
					b[n++] = 0x80 | (v >> 12 & 63);
					b[n++] = 0x80 | (v >> 6 & 63);
				}
				if (v >= 0x80)
					b[n++] = 0x80 | (v & 63);
				if (o + n > last)
					break;
				memcpy(o, b, n);
				o += n;
				continue;
			}
			if (c == 'n' || c == 't' || c == 'r')
				c = ' ';
		}
		n = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
		if (o + n > last)
			break;
		*o++ = c;
		while (--n > 0 && s < end)
			*o++ = *s++;
	}
	*o = 0;
}

static bool take(char *to, size_t size, const char *s, const char *end, const char *group, const char *key)
{
	size_t len;
	const char *p = group != NULL ? strstr(s, group) : s, *v;

	to[0] = 0;
	if (p == NULL || p >= end)
		return false;
	v = yt_value(p, group != NULL && p + 700 < end ? p + 700 : end, key, &len);
	if (v == NULL)
		return false;
	yt_unescape(to, size, v, len);
	return true;
}

/* words into a string of JSON */
static char *quote(char *o, const char *s)
{
	for (; *s; s++) {
		if (*s == '"' || *s == '\\')
			*o++ = '\\';
		*o++ = (unsigned char)*s < 32 ? ' ' : *s;
	}
	*o = 0;
	return o;
}

/* ----------------------------------------------------------------- search */

#define ROOM 24576                      /* the wanted fields are in the first 12 KB of a result */
#define NEED 12288
static const char MARK[] = "\"videoRenderer\":{\"videoId\":\"";

char *yt_search_post(const char *query, bool german)
{
	char *p = malloc(strlen(query) * 2 + 256), *o = p;

	if (p == NULL)
		return NULL;
	o += sprintf(o, "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"2.20261201.00.00\",\"hl\":\"%s\"}},"
		     "\"query\":\"", german ? "de" : "en");
	strcpy(quote(o, query), "\"}");
	return p;
}

static void result(struct yt_search *s, char *from, char *end)
{
	struct yt_video *v = &s->videos[s->count];
	char views[32], age[32];
	const char keep = *end;

	*end = 0;
	memset(v, 0, sizeof(*v));
	take(v->id, sizeof(v->id), from, end, NULL, "\"videoId\":\"");
	take(v->title, sizeof(v->title), from, end, "\"title\":{", "\"text\":\"");
	if (!take(v->channel, sizeof(v->channel), from, end, "\"longBylineText\":{", "\"text\":\""))
		take(v->channel, sizeof(v->channel), from, end, "\"ownerText\":{", "\"text\":\"");
	take(v->length, sizeof(v->length), from, end, "\"lengthText\":{", "\"simpleText\":\"");
	if (!take(views, sizeof(views), from, end, "\"shortViewCountText\":{", "\"simpleText\":\""))
		take(views, sizeof(views), from, end, "\"viewCountText\":{", "\"simpleText\":\"");
	take(age, sizeof(age), from, end, "\"publishedTimeText\":{", "\"simpleText\":\"");
	snprintf(v->info, sizeof(v->info), "%s%s%s", views, views[0] && age[0] ? " · " : "", age);
	v->live = v->length[0] == 0;
	for (int i = 0; i < s->count; i++)
		if (strcmp(s->videos[i].id, v->id) == 0)
			v->id[0] = 0;           /* twice */
	if (strlen(v->id) == 11 && v->title[0])
		s->count++;
	*end = keep;
}

static void scan(struct yt_search *s, bool all)
{
	char *p = s->buf, *end = p + s->len;

	*end = 0;
	while (s->count < YT_RESULTS) {
		char *m = strstr(p, MARK);
		if (m == NULL) {
			if ((size_t)(end - p) > sizeof(MARK))
				p = end - sizeof(MARK);         /* it can be split */
			break;
		}
		p = m;
		if (end - p < NEED && !all)
			break;
		char *next = strstr(p + sizeof(MARK), MARK);
		result(s, p, next != NULL ? next : end);
		p += sizeof(MARK) - 1;
	}
	if (s->count == YT_RESULTS)
		p = end;
	s->len = end - p;
	memmove(s->buf, p, s->len);
}

void yt_search_data(void *search, const char *data, size_t size)
{
	struct yt_search *s = search;

	if (s->buf == NULL && (s->buf = malloc(ROOM + 1)) == NULL)
		return;
	while (size > 0) {
		size_t n = ROOM - s->len < size ? ROOM - s->len : size;
		for (size_t i = 0; i < n; i++)          /* strstr() stops at a zero */
			s->buf[s->len + i] = data[i] ? data[i] : ' ';
		s->len += n;
		data += n;
		size -= n;
		scan(s, false);
	}
}

void yt_search_end(struct yt_search *s)
{
	if (s->buf != NULL)
		scan(s, true);
	free(s->buf);
	s->buf = NULL;
	s->len = 0;
}

/* -------------------------------------------------------- address of a film */

char *yt_player_post(const char *id, bool german)
{
	char *p = malloc(512);

	if (p != NULL)
		snprintf(p, 512, "{\"context\":{\"client\":{\"clientName\":\"ANDROID_VR\",\"clientVersion\":\"1.65.10\","
			 "\"deviceMake\":\"Oculus\",\"deviceModel\":\"Quest 3\",\"androidSdkVersion\":32,\"osName\":\"Android\","
			 "\"osVersion\":\"12L\",\"hl\":\"%s\"}},\"videoId\":\"%.11s\"}", german ? "de" : "en", id);
	return p;
}

static uint32_t number(const char *s, const char *end, const char *group, const char *key)
{
	const char *p = strstr(s, group);

	if (p == NULL || p >= end || (p = strstr(p, key)) == NULL || p >= end)
		return 0;
	p += strlen(key);
	return strtoul(*p == '"' ? p + 1 : p, NULL, 10);
}

/* films in several languages have a format more than once: the original is wanted */
static bool format(struct yt_format *f, const char *answer, int itag)
{
	char key[24];
	bool best = false;

	snprintf(key, sizeof(key), "\"itag\":%d,", itag);
	for (const char *p = answer; !best && (p = strstr(p, key)) != NULL; p++) {
		const char *end = strstr(p + 1, "\"itag\":"), *u, *t;
		size_t len;
		if (end == NULL)
			end = p + strlen(p);
		u = yt_value(p, end, "\"url\":\"", &len);
		uint32_t from = number(p, end, "\"indexRange\":{", "\"start\":"), to = number(p, end, "\"indexRange\":{", "\"end\":");
		if (u == NULL || from == 0 || to <= from || to > 1024 * 1024)
			continue;
		t = strstr(p, "\"audioIsDefault\":true");
		best = t != NULL && t < end;
		if (f->url != NULL && !best)
			continue;
		free(f->url);
		f->url = malloc(len + 1);
		if (f->url == NULL)
			return false;
		yt_unescape(f->url, len + 1, u, len);
		f->index_from = from;
		f->index_to = to;
	}
	return f->url != NULL;
}

bool yt_player_parse(struct yt_player *p, const char *answer)
{
	const char *play = strstr(answer, "\"playabilityStatus\":{"), *data = strstr(answer, "\"adaptiveFormats\":");
	const char *details = strstr(answer, "\"videoDetails\":{");
	char status[32] = "";

	memset(p, 0, sizeof(*p));
	if (details != NULL)
		take(p->title, sizeof(p->title), details, details + strlen(details), NULL, "\"title\":\"");
	if (play != NULL) {
		const char *end = play + strlen(play);
		take(status, sizeof(status), play, end, NULL, "\"status\":\"");
		if (strcmp(status, "OK") != 0 && !take(p->reason, sizeof(p->reason), play, end, "\"playabilityStatus\"", "\"reason\":\""))
			snprintf(p->reason, sizeof(p->reason), "%s", status);
	}
	if (strcmp(status, "OK") != 0)
		return false;
	/* 144p, else 240p, both H.264; AAC with 128 kbit/s, else 48 */
	if (data != NULL && (format(&p->video, data, 160) || format(&p->video, data, 133)) &&
	    (format(&p->audio, data, 140) || format(&p->audio, data, 139)))
		return true;
	yt_player_free(p);
	return false;
}

void yt_player_free(struct yt_player *p)
{
	free(p->video.url);
	free(p->audio.url);
	p->video.url = p->audio.url = NULL;
}

/* the value of a parameter, without %xx */
static bool parameter(const char *url, const char *name, char *out, size_t size)
{
	const char *p = strchr(url, '?');
	const size_t n = strlen(name);

	for (; p != NULL; p = strchr(p, '&')) {
		p++;
		if (strncmp(p, name, n) != 0 || p[n] != '=')
			continue;
		size_t o = 0;
		for (p += n + 1; *p && *p != '&' && *p != '#' && o + 1 < size; p++) {
			char h[3] = { p[0], p[1], 0 };
			if (*p == '%' && p[1] && p[2]) {
				h[0] = p[1];
				h[1] = p[2];
				out[o++] = strtol(h, NULL, 16);
				p += 2;
			} else
				out[o++] = *p == '+' ? ' ' : *p;
		}
		out[o] = 0;
		return o > 0;
	}
	return false;
}

static bool is_id(char *s)
{
	size_t n = strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_");
	s[n] = 0;
	return n == 11;
}

int yt_link(const char *url, char *out, size_t size)
{
	const char *host = strstr(url, "://"), *path;
	char inner[256];

	out[0] = 0;
	if (host == NULL || strncmp(url, "http", 4) != 0)
		return 0;
	host += 3;
	path = host + strcspn(host, "/?#");
	const size_t n = path - host;
#define HOST(h) (n == sizeof(h) - 1 && strncasecmp(host, h, n) == 0)
	if ((HOST("duckduckgo.com") || HOST("html.duckduckgo.com")) && strncmp(path, "/l/", 3) == 0)
		return parameter(url, "uddg", inner, sizeof(inner)) && strstr(inner, "duckduckgo.com") == NULL ?
			yt_link(inner, out, size) : 0;
	if (HOST("youtu.be")) {
		snprintf(out, size, "%s", *path ? path + 1 : "");
		return is_id(out) ? 1 : 3;
	}
	if (!HOST("youtube.com") && !HOST("www.youtube.com") && !HOST("m.youtube.com"))
		return 0;
	if (parameter(url, "v", out, size))
		return is_id(out) ? 1 : 3;
	if (strncmp(path, "/shorts/", 8) == 0 || strncmp(path, "/embed/", 7) == 0) {
		snprintf(out, size, "%s", strchr(path + 1, '/') + 1);
		return is_id(out) ? 1 : 3;
	}
	return parameter(url, "search_query", out, size) ? 2 : 3;
}

/* ------------------------------------------------------------------ films */

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static uint64_t be64(const uint8_t *p)
{
	return (uint64_t)be32(p) << 32 | be32(p + 4);
}

const uint8_t *yt_box(const uint8_t *p, const uint8_t *end, const char *type, const uint8_t **stop)
{
	while (end - p >= 8) {
		uint32_t n = be32(p);
		if (n < 8 || n > (size_t)(end - p))
			return NULL;
		if (memcmp(p + 4, type, 4) == 0) {
			*stop = p + n;
			return p + 8;
		}
		p += n;
	}
	return NULL;
}

/* length of a descriptor of MPEG-4, seven bits per byte */
static const uint8_t *descriptor(const uint8_t *p, const uint8_t *end, int tag, uint32_t *len)
{
	if (end - p < 2 || *p++ != tag)
		return NULL;
	*len = 0;
	for (int i = 0; i < 4 && p < end; i++) {
		uint8_t b = *p++;
		*len = *len << 7 | (b & 127);
		if (!(b & 128))
			break;
	}
	return *len <= (size_t)(end - p) ? p : NULL;
}

bool yt_codec(struct yt_track *t, const uint8_t *p, const uint8_t *end)
{
	const uint8_t *e, *q;
	uint32_t len;

	if (end - p < 16)
		return false;
	p += 8;                                 /* stsd: version, count */
	if ((q = yt_box(p, end, "avc1", &e)) != NULL) {
		if (e - q < 78 || (q = yt_box(q + 78, e, "avcC", &e)) == NULL || e - q > (int)sizeof(t->extra))
			return false;
		t->extra_size = e - q;
		memcpy(t->extra, q, t->extra_size);
		return true;
	}
	if ((q = yt_box(p, end, "mp4a", &e)) == NULL || e - q < 28 || (q = yt_box(q + 28, e, "esds", &e)) == NULL || e - q < 4 ||
	    (q = descriptor(q + 4, e, 3, &len)) == NULL || e - q < 3)
		return false;
	q += 3;
	if ((q = descriptor(q, e, 4, &len)) == NULL || e - q < 13 || (q = descriptor(q + 13, e, 5, &len)) == NULL ||
	    len > sizeof(t->extra))
		return false;
	t->extra_size = len;
	memcpy(t->extra, q, len);
	return true;
}

bool yt_track_parse(struct yt_track *t, const uint8_t *data, size_t size, uint32_t index_from)
{
	const uint8_t *end = data + size, *moov, *e, *p, *m, *me, *s, *se;

	memset(t, 0, sizeof(*t));
	if ((moov = yt_box(data, end, "moov", &e)) == NULL || (p = yt_box(moov, e, "trak", &me)) == NULL ||
	    (m = yt_box(p, me, "mdia", &me)) == NULL || (p = yt_box(m, me, "mdhd", &se)) == NULL || se - p < 24)
		return false;
	t->scale = be32(p + (p[0] == 1 ? 20 : 12));
	if ((s = yt_box(m, me, "minf", &se)) == NULL || (s = yt_box(s, se, "stbl", &se)) == NULL ||
	    (s = yt_box(s, se, "stsd", &se)) == NULL || !yt_codec(t, s, se) || t->scale == 0)
		return false;
	if ((p = yt_box(moov, e, "mvex", &me)) != NULL && (p = yt_box(p, me, "trex", &me)) != NULL && me - p >= 24) {
		t->default_duration = be32(p + 12);
		t->default_size = be32(p + 16);
	}
	if (index_from > size || (p = yt_box(data + index_from, end, "sidx", &e)) == NULL || e - p < 32)
		return false;
	uint32_t at = e - data, time;
	t->index_scale = be32(p + 8);
	if (p[0] == 0) {
		time = be32(p + 12);
		at += be32(p + 16);
		p += 20;
	} else {
		time = be64(p + 12);
		at += be64(p + 20);
		p += 28;
	}
	const int n = p[2] << 8 | p[3];
	p += 4;
	if (t->index_scale == 0 || n == 0 || e - p < n * 12 || (t->parts = malloc(n * sizeof(*t->parts))) == NULL)
		return false;
	for (int i = 0; i < n; i++, p += 12) {
		struct yt_part *x = &t->parts[i];
		*x = (struct yt_part){ at, be32(p) & 0x7fffffff, time, be32(p + 4) };
		at += x->size;
		time += x->duration;
		if (x->size < 16 || x->size > 4 * 1024 * 1024) {
			yt_track_free(t);
			return false;
		}
	}
	t->count = n;
	return true;
}

void yt_track_free(struct yt_track *t)
{
	free(t->parts);
	t->parts = NULL;
	t->count = 0;
}

static bool moof(const struct yt_track *t, struct yt_piece *p, const uint8_t *from, const uint8_t *end)
{
	const uint8_t *traf, *e, *q, *qe;
	uint32_t duration = t->default_duration, size = t->default_size, flags;
	int64_t time = 0;

	if ((traf = yt_box(from + 8, end, "traf", &e)) == NULL || (q = yt_box(traf, e, "tfhd", &qe)) == NULL || qe - q < 8)
		return false;
	flags = be32(q) & 0xffffff;
	q += 8;
	if (qe - q < ((flags & 1) ? 8 : 0) + ((flags & 2) ? 4 : 0) + ((flags & 8) ? 4 : 0) + ((flags & 16) ? 4 : 0))
		return false;
	q += (flags & 1 ? 8 : 0) + (flags & 2 ? 4 : 0);
	if (flags & 8) {
		duration = be32(q);
		q += 4;
	}
	if (flags & 16)
		size = be32(q);
	if ((q = yt_box(traf, e, "tfdt", &qe)) != NULL && qe - q >= (q[0] == 1 ? 12 : 8))
		time = q[0] == 1 ? (int64_t)be64(q + 4) : be32(q + 4);
	for (; (q = yt_box(traf, e, "trun", &qe)) != NULL; traf = qe) {
		if (qe - q < 16)
			return false;
		flags = be32(q) & 0xffffff;
		const uint32_t n = be32(q + 4);
		const uint8_t *s = q + 8;
		const int each = 4 * (!!(flags & 0x100) + !!(flags & 0x200) + !!(flags & 0x400) + !!(flags & 0x800));
		uint32_t at = from - p->data + 8 + (end - from);
		if (flags & 1) {
			at = from - p->data + be32(s);
			s += 4;
		}
		if (flags & 4)
			s += 4;
		if (n > 20000 || s > qe || (size_t)(qe - s) < (size_t)n * each)
			return false;
		struct yt_sample *more = realloc(p->samples, (p->count + n) * sizeof(*more));
		if (more == NULL)
			return false;
		p->samples = more;
		for (uint32_t i = 0; i < n; i++) {
			struct yt_sample *x = &p->samples[p->count];
			uint32_t d = duration, z = size;
			int32_t shift = 0;
			if (flags & 0x100) { d = be32(s); s += 4; }
			if (flags & 0x200) { z = be32(s); s += 4; }
			if (flags & 0x400) s += 4;
			if (flags & 0x800) { shift = (int32_t)be32(s); s += 4; }
			if (at > p->size || z > p->size - at)
				return false;
			*x = (struct yt_sample){ at, z, time + shift };
			at += z;
			time += d;
			p->count++;
		}
	}
	return true;
}

bool yt_piece_parse(const struct yt_track *t, struct yt_piece *p)
{
	while (p->got >= p->seen + 8) {
		const uint8_t *b = p->data + p->seen;
		const uint32_t n = be32(b);
		if (n < 8 || n > p->size - p->seen)
			return false;
		if (memcmp(b + 4, "moof", 4) == 0) {
			if (p->got < p->seen + n)
				break;
			if (!moof(t, p, b, b + n))
				return false;
		}
		p->seen += n;
	}
	return true;
}

void yt_piece_free(struct yt_piece *p)
{
	free(p->data);
	free(p->samples);
	memset(p, 0, sizeof(*p));
}
