/*
 * Films and sound files as web pages have them, see media.h.
 * (c) 2026 Pascal Papara, GPL v2.
 */
#include <stdlib.h>
#include <string.h>

#include "media.h"

#define WINDOW (1024 * 1024)            /* also for the lists of a film, about one hour */
#define BLOCK (128 * 1024)
#define POINT_MS 2000

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

/* ------------------------------------------------------------------- MP3 */

struct mp3 { int size, rate, samples; };

static bool mp3_head(const uint8_t *p, struct mp3 *h)
{
	static const uint16_t rates[2][16] = {
		{ 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 },
		{ 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 } };
	static const uint16_t hz[4] = { 44100, 48000, 32000, 0 };
	const int version = p[1] >> 3 & 3, kbit = rates[version != 3][p[2] >> 4], r = hz[p[2] >> 2 & 3];

	if (p[0] != 0xff || (p[1] & 0xe0) != 0xe0 || version == 1 || (p[1] >> 1 & 3) != 1 || kbit == 0 || r == 0)
		return false;
	h->rate = version == 3 ? r : version == 2 ? r / 2 : r / 4;
	h->samples = version == 3 ? 1152 : 576;
	h->size = h->samples / 8 * kbit * 1000 / h->rate + (p[2] >> 1 & 1);
	return true;
}

static int mp3_peek(struct media *m, struct media_track *t, struct media_at *at, struct media_sample *s)
{
	struct mp3 h, next;

	for (;;) {
		const uint8_t *p = m->data + (at->offset - m->from);
		if (at->offset + 4 > t->end)
			return -1;
		if (at->offset < m->from || at->offset + 4 > m->got)
			return 0;
		if (mp3_head(p, &h) && h.rate == (int)t->t.scale) {
			if (at->offset + h.size > t->end)
				return -1;
			if (at->offset + h.size > m->got)
				return 0;
			if (!at->search || at->offset + h.size + 4 > t->end)
				break;
			if (at->offset + h.size + 4 > m->got)
				return 0;
			if (mp3_head(p + h.size, &next) && next.rate == h.rate)
				break;
		}
		at->offset++;
		at->search = true;
	}
	at->search = false;
	*s = (struct media_sample){ at->offset, at->time, h.size };
	return 1;
}

/* AT: where to look in the window */
static bool mp3_start(struct media *m, size_t at)
{
	struct media_track *t = &m->a;
	const uint8_t *d = m->data;
	const size_t n = m->got - m->from, from = at;
	struct mp3 h, next;
	int64_t length;

	for (;; at++) {
		if (at + 4 > n || at > from + 65536)
			return false;
		if (mp3_head(d + at, &h) && at + h.size + 4 <= n && mp3_head(d + at + h.size, &next) && next.rate == h.rate)
			break;
	}
	t->there = true;
	t->codec = MEDIA_MP3;
	t->t.scale = t->t.index_scale = h.rate;
	t->end = m->total > 0 ? m->total : INT64_MAX / 2;
	length = m->total > 0 ? (m->total - m->from - (int64_t)at) * h.samples / h.size : (int64_t)h.rate * 3600;
	/* files with changing rates say how many pictures of sound they have */
	const int side = (d[at + 1] >> 3 & 3) == 3 ? (d[at + 3] >> 6 == 3 ? 17 : 32) : d[at + 3] >> 6 == 3 ? 9 : 17;
	if (at + 16 + side <= n &&
	    (memcmp(d + at + 4 + side, "Xing", 4) == 0 || memcmp(d + at + 4 + side, "Info", 4) == 0) && (d[at + 11 + side] & 1)) {
		length = (int64_t)be32(d + at + 12 + side) * h.samples;
		at += h.size;
	}
	const int64_t first = m->from + at, each = (int64_t)h.rate * POINT_MS / 1000;
	int64_t count = (length + each - 1) / each;
	if (length <= 0)
		return false;
	count = count > 7200 ? 7200 : count;
	t->points = calloc(count, sizeof(*t->points));
	t->t.parts = malloc(count * sizeof(*t->t.parts));
	if (t->points == NULL || t->t.parts == NULL) {
		m->error = "memory";
		return false;
	}
	for (int i = 0; i < count; i++) {
		t->points[i].time = each * i;
		t->points[i].offset = first + (m->total > 0 ? (m->total - first) * (each * i) / length : 0);
		t->points[i].search = i > 0;
		t->t.parts[i] = (struct yt_part){ 0, 0, each * i, i + 1 < count ? each : length - each * i };
	}
	t->t.count = count;
	return true;
}

/* ------------------------------------------------------------------- MP4 */

static const uint8_t *list(const uint8_t *stbl, const uint8_t *end, const char *type, int each, uint32_t *n)
{
	const uint8_t *e, *p = yt_box(stbl, end, type, &e);

	*n = 0;
	if (p == NULL || e - p < 8)
		return NULL;
	*n = be32(p + 4);
	if (*n > (size_t)(e - p - 8) / each)
		*n = (e - p - 8) / each;
	return p + 8;
}

static int64_t chunk_at(const struct media_track *t, uint32_t i)
{
	return t->wide ? (int64_t)((uint64_t)be32(t->stco + i * 8) << 32 | be32(t->stco + i * 8 + 4)) : be32(t->stco + i * 4);
}

static inline uint32_t size_of(const struct media_track *t, uint32_t n)
{
	return t->size != 0 ? t->size : be32(t->stsz + n * 4);
}

static int32_t shift_of(const struct media_track *t, const struct media_at *at)
{
	return at->ctts < t->cttss ? (int32_t)be32(t->ctts + at->ctts * 8 + 4) : 0;
}

static void mp4_first(const struct media_track *t, struct media_at *at)
{
	memset(at, 0, sizeof(*at));
	at->offset = chunk_at(t, 0);
	at->stts_left = be32(t->stts);
	at->ctts_left = t->cttss > 0 ? be32(t->ctts) : 0;
}

static void mp4_next(const struct media_track *t, struct media_at *at)
{
	at->offset += size_of(t, at->n);
	at->n++;
	at->time += be32(t->stts + at->stts * 8 + 4);
	if (at->stts_left > 1)
		at->stts_left--;
	else if (at->stts + 1 < t->sttss)
		at->stts_left = be32(t->stts + ++at->stts * 8);
	if (at->ctts_left > 1)
		at->ctts_left--;
	else if (at->ctts < t->cttss && ++at->ctts < t->cttss)
		at->ctts_left = be32(t->ctts + at->ctts * 8);
	if (++at->in_chunk >= be32(t->stsc + at->stsc * 12 + 4)) {
		at->in_chunk = 0;
		at->chunk++;
		if (at->stsc + 1 < t->stscs && at->chunk + 1 >= be32(t->stsc + (at->stsc + 1) * 12))
			at->stsc++;
		if (at->chunk < t->chunks)
			at->offset = chunk_at(t, at->chunk);
		else
			at->n = t->samples;
	}
}

/* the places where one can start, at least POINT_MS apart */
static bool mp4_points(struct media_track *t)
{
	const int64_t apart = (int64_t)t->t.scale * POINT_MS / 1000;
	struct media_at at;
	uint32_t key = 0;
	int room = 0, n = 0;
	int64_t last = 0, first;

	mp4_first(t, &at);
	first = shift_of(t, &at);
	while (at.n < t->samples) {
		bool is = t->stsss == 0;
		while (key < t->stsss && be32(t->stss + key * 4) < at.n + 1)
			key++;
		if (key < t->stsss && be32(t->stss + key * 4) == at.n + 1)
			is = true;
		if (n == 0 || (is && at.time - last >= apart)) {
			if (n == room) {
				room = room ? room * 2 : 64;
				struct media_at *p = realloc(t->points, room * sizeof(*p));
				if (p == NULL)
					return false;
				t->points = p;
			}
			last = at.time;
			t->points[n++] = at;
		}
		mp4_next(t, &at);
	}
	if (n == 0 || (t->t.parts = malloc(n * sizeof(*t->t.parts))) == NULL)
		return false;
	for (int i = 0; i < n; i++)
		t->t.parts[i] = (struct yt_part){ 0, 0, t->points[i].time + first,
			(i + 1 < n ? t->points[i + 1].time : at.time) - t->points[i].time };
	t->t.count = n;
	return true;
}

static bool mp4_track(struct media_track *t, const uint8_t *trak, const uint8_t *end)
{
	const uint8_t *m, *me, *p, *pe, *s, *se;
	uint32_t n;

	memset(t, 0, sizeof(*t));
	if ((m = yt_box(trak, end, "mdia", &me)) == NULL || (p = yt_box(m, me, "mdhd", &pe)) == NULL || pe - p < 24)
		return false;
	t->t.scale = t->t.index_scale = be32(p + (p[0] == 1 ? 20 : 12));
	if ((p = yt_box(m, me, "hdlr", &pe)) == NULL || pe - p < 12)
		return false;
	if (memcmp(p + 8, "vide", 4) == 0)
		t->codec = MEDIA_H264;
	else if (memcmp(p + 8, "soun", 4) == 0)
		t->codec = MEDIA_AAC;
	else
		return false;
	if ((s = yt_box(m, me, "minf", &se)) == NULL || (s = yt_box(s, se, "stbl", &se)) == NULL ||
	    (p = yt_box(s, se, "stsd", &pe)) == NULL || !yt_codec(&t->t, p, pe) || t->t.scale == 0)
		return false;
	if ((p = yt_box(s, se, "stsz", &pe)) == NULL || pe - p < 12)
		return false;
	t->size = be32(p + 4);
	t->samples = be32(p + 8);
	t->stsz = p + 12;
	if (t->size == 0 && t->samples > (size_t)(pe - p - 12) / 4)
		return false;
	t->stco = list(s, se, "stco", 4, &t->chunks);
	if (t->stco == NULL) {
		t->stco = list(s, se, "co64", 8, &t->chunks);
		t->wide = true;
	}
	t->stsc = list(s, se, "stsc", 12, &t->stscs);
	t->stts = list(s, se, "stts", 8, &t->sttss);
	t->ctts = list(s, se, "ctts", 8, &t->cttss);
	t->stss = list(s, se, "stss", 4, &t->stsss);
	if (t->samples == 0 || t->samples > 2000000 || t->chunks == 0 || t->stscs == 0 || t->sttss == 0)
		return false;
	for (n = 0; n < t->stscs; n++)
		if (be32(t->stsc + n * 12 + 4) == 0)
			return false;
	t->there = mp4_points(t);
	return t->there;
}

static bool mp4_start(struct media *m, const uint8_t *moov, const uint8_t *end)
{
	const uint8_t *p = moov, *trak, *e;

	while ((trak = yt_box(p, end, "trak", &e)) != NULL) {
		struct media_track t;
		p = e;
		if (mp4_track(&t, trak, e)) {
			struct media_track *to = t.codec == MEDIA_H264 ? &m->v : &m->a;
			if (!to->there) {
				*to = t;
				continue;
			}
		}
		free(t.points);
		yt_track_free(&t.t);
	}
	return m->v.there || m->a.there;
}

/* ---------------------------------------------------------------- opening */

static void ask(struct media *m, int64_t from, size_t size)
{
	m->get.fixed = true;
	m->get.any = true;
	m->get.data = m->data + (from - m->from);
	m->get.room = size;
	yt_start(&m->get, m->url, NULL, from, from + size - 1);
}

/* another part of the file into an empty window */
static void begin(struct media *m, int64_t from)
{
	yt_cancel(&m->get);
	m->from = m->got = from;
	m->tries = 0;
	m->retry = 0;
}

/* takes what has arrived; 1: the request is over, 0: not yet, -1: broken */
static int arrived(struct media *m, uint64_t now)
{
	if (m->memory)
		return 1;
	if (m->get.data != NULL)
		m->got = m->from + (m->get.data - m->data) + m->get.len;
	if (m->get.busy)
		return 0;
	if (m->get.total > 0)
		m->total = m->get.total;
	if (m->get.data != NULL && m->get.failed && m->get.len < m->get.room && (m->total < 0 || m->got < m->total)) {
		m->get.data = NULL;
		if (++m->tries > 4 || m->get.final) {
			m->error = m->get.error[0] ? m->get.error : "network";
			return -1;
		}
		m->retry = now + 700 * m->tries;
	} else if (m->get.data != NULL && m->get.len > 0)
		m->tries = 0;
	m->get.data = NULL;
	return now >= m->retry;
}

/* what is at the start of the window? 1: ready, 0: more is needed, -1: nothing for us */
static int look(struct media *m)
{
	static const char *const boxes[] = { "ftyp", "moov", "mdat", "free", "wide", "skip", "uuid", "pdin", "meta", "udta" };
	const uint8_t *d = m->data;
	const size_t n = m->got - m->from;
	size_t at = 0;
	bool all = m->memory || (m->total > 0 && m->got >= m->total) || n == m->room;

	if (n < 16)
		return all || m->got > m->from ? -1 : 0;
	if (m->from == 0 && memcmp(d, "ID3", 3) == 0) {
		const size_t to = 10 + (d[6] << 21 | d[7] << 14 | d[8] << 7 | d[9]);
		if (to + 8192 <= n || m->memory)
			return mp3_start(m, to) ? 1 : -1;
		begin(m, to);
		return 0;
	}
	for (;;) {
		uint64_t size;
		unsigned i = 0;
		if (at + 16 > n) {
			if (m->memory || (m->total > 0 && m->from + (int64_t)at >= m->total))
				return -1;
			begin(m, m->from + at);
			return 0;
		}
		size = be32(d + at);
		if (size == 1)
			size = (uint64_t)be32(d + at + 8) << 32 | be32(d + at + 12);
		while (i < sizeof(boxes) / sizeof(*boxes) && memcmp(d + at + 4, boxes[i], 4) != 0)
			i++;
		if (i == sizeof(boxes) / sizeof(*boxes) || size < 8)
			return at == 0 && mp3_start(m, 0) ? 1 : -1;
		if (i == 1) {
			if (size > m->room) {
				m->error = "size";
				return -1;
			}
			if (at + size > n) {
				if (all && at == 0)
					return -1;
				if (at + size > m->room)
					begin(m, m->from + at);
				return 0;
			}
			if ((m->head = malloc(size)) == NULL) {
				m->error = "memory";
				return -1;
			}
			memcpy(m->head, d + at, size);
			return mp4_start(m, m->head + 8, m->head + size) ? 1 : -1;
		}
		if (size > n - at) {
			if (m->memory || size > (uint64_t)1 << 40)
				return -1;
			begin(m, m->from + at + size);
			return 0;
		}
		at += size;
	}
}

static int looked(struct media *m)
{
	const int r = look(m);

	if (r > 0) {
		if (m->v.there)
			media_to(&m->v, 0);
		if (m->a.there)
			media_to(&m->a, 0);
		media_seek(m);
	} else if (r < 0 && m->error == NULL)
		m->error = "kind";
	return r;
}

int media_open(struct media *m, uint64_t now)
{
	int r;

	if (m->data == NULL) {
		m->total = -1;
		m->room = WINDOW;
		if ((m->data = calloc(1, m->room + 64)) == NULL) {
			m->error = "memory";
			return -1;
		}
		ask(m, 0, 32768);
		return 0;
	}
	if ((r = arrived(m, now)) <= 0)
		return r;
	if (m->got > m->from && (r = looked(m)) != 0)
		return r;
	if (m->total > 0 && m->got >= m->total) {
		m->error = "kind";
		return -1;
	}
	const size_t left = m->room - (m->got - m->from);
	ask(m, m->got, left > BLOCK ? BLOCK : left);
	return 0;
}

bool media_open_memory(struct media *m, const uint8_t *data, size_t size)
{
	m->memory = true;
	m->data = (uint8_t *)data;
	m->room = m->got = m->total = size;
	return looked(m) > 0;
}

/* ---------------------------------------------------------------- playing */

/* -1: behind the end, else what is needed next */
static int64_t needs(const struct media_track *t)
{
	return !t->there || (t->codec == MEDIA_MP3 ? t->at.offset + 4 > t->end : t->at.n >= t->samples) ? -1 : t->at.offset;
}

static int64_t need(const struct media *m)
{
	const int64_t a = needs(&m->v), b = needs(&m->a);
	return a < 0 ? b : b < 0 || a < b ? a : b;
}

bool media_feed(struct media *m, uint64_t now)
{
	const int64_t first = need(m);
	int r;

	if (m->memory)
		return true;
	if ((r = arrived(m, now)) <= 0)
		return r == 0;
	if (first < 0 || (m->total > 0 && m->got >= m->total))
		return true;
	if (first > m->got) {                   /* a gap that nobody wants */
		begin(m, first);
	} else if (m->room - (m->got - m->from) < BLOCK) {
		if (first <= m->from) {
			struct media_sample s;
			/* full, and still nothing for one of them: the file is not in the order of time */
			if ((m->v.there && media_peek(m, &m->v, &s) == 0) || (m->a.there && media_peek(m, &m->a, &s) == 0)) {
				m->error = "order";
				return false;
			}
			return true;
		}
		if (first - m->from < BLOCK)
			return true;            /* later, more at once */
		memmove(m->data, m->data + (first - m->from), m->got - first);
		m->from = first;
	}
	ask(m, m->got, BLOCK);
	return true;
}

static int peek(struct media *m, struct media_track *t, struct media_at *at, struct media_sample *s)
{
	if (!t->there)
		return -1;
	if (t->codec == MEDIA_MP3)
		return mp3_peek(m, t, at, s);
	if (at->n >= t->samples)
		return -1;
	*s = (struct media_sample){ at->offset, at->time + shift_of(t, at), size_of(t, at->n) };
	if (m->memory && s->offset + s->size > m->got)
		return -1;
	return s->offset >= m->from && s->offset + s->size <= m->got;
}

static void step(struct media_track *t, struct media_at *at, const struct media *m)
{
	struct mp3 h;

	if (t->codec != MEDIA_MP3) {
		mp4_next(t, at);
	} else if (mp3_head(m->data + (at->offset - m->from), &h)) {
		at->offset += h.size;
		at->time += h.samples;
		at->n++;
	}
}

int media_peek(struct media *m, struct media_track *t, struct media_sample *s)
{
	return peek(m, t, &t->at, s);
}

/* after media_peek() said 1 */
void media_next(struct media *m, struct media_track *t)
{
	step(t, &t->at, m);
	if (t->ahead.n < t->at.n)
		t->ahead = t->at;
}

const uint8_t *media_bytes(const struct media *m, const struct media_sample *s)
{
	return m->data + (s->offset - m->from);
}

void media_to(struct media_track *t, int point)
{
	t->at = t->ahead = t->points[point];
}

void media_seek(struct media *m)
{
	const int64_t first = need(m);

	if (m->memory || first < 0)
		return;
	if (m->get.data != NULL)
		m->got = m->from + (m->get.data - m->data) + m->get.len;
	yt_cancel(&m->get);
	m->get.data = NULL;
	if (first < m->from || first > m->got)
		begin(m, first);
	m->retry = 0;
	m->tries = 0;
}

int media_loaded(struct media *m, struct media_track *t)
{
	struct media_sample s;

	if (!t->there)
		return INT32_MAX;
	while (peek(m, t, &t->ahead, &s) == 1)
		step(t, &t->ahead, m);
	return (int)(t->ahead.time * 1000 / t->t.scale);
}

void media_free(struct media *m)
{
	m->get.fixed = true;
	yt_end(&m->get);
	if (!m->memory)
		free(m->data);
	free(m->head);
	for (struct media_track *t = &m->v; t != NULL; t = t == &m->v ? &m->a : NULL) {
		free(t->points);
		yt_track_free(&t->t);
	}
	memset(m, 0, sizeof(*m));
}
