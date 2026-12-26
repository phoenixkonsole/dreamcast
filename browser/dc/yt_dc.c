/*
 * YouTube on the Dreamcast: list of results with pictures, player.
 * (c) 2026 Pascal Papara, GPL v2. Decoders: FFmpeg (LGPL 2.1).
 *
 * dc_youtube() runs in the thread of NetSurf, which stands still meanwhile: the
 * whole time of the processor is for the film, and curl has one user only. The
 * thread of the picture (surface_dc.c) draws and sends orders.
 */
#include <malloc.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <kos.h>
#include <dc/sound/stream.h>
#include <kos/fs_ramdisk.h>
#include <kos/net.h>

#include <jpeglib.h>
#include <libavcodec/avcodec.h>

#include "netsurf/keypress.h"
#include "dc_ui.h"
#include "yt_net.h"
#include "media.h"

#define W 640
#define H 480
#define MARGIN 24
#define BACKGROUND 0xff10171f
#define THUMB_W 160
#define THUMB_H 90
#define FILM_W 512                      /* texture, films are up to 426 x 240 */
#define FILM_H 256

extern bool dc_report;

enum screen { LIST, PLAYER };
enum state { OPENING, WAITING, PLAYING, PAUSED, ENDED, REFUSED };
enum order { DO_SEARCH = 1, DO_PLAY, DO_PAUSE, DO_SEEK, DO_CLOSE, DO_EXIT };

static struct {
	volatile bool active;
	volatile enum screen screen;
	/* list */
	struct yt_video videos[YT_RESULTS];
	volatile int count;
	bool thumb[YT_RESULTS];
	int at, row;                    /* chosen, first row on the screen */
	char words[128], message[160];
	volatile bool busy;
	/* player */
	volatile enum state state;
	char title[128];
	volatile int pos, length, loaded;       /* milliseconds */
	volatile int film;              /* texture on the screen, -1: none */
	int w, h;
	uint64_t shown_until;           /* title and bar */
} Y;

static pvr_ptr_t thumbs, films[2];

/* ---------------------------------------------------------------- orders */

static struct { uint8_t what; int value; char text[128]; } orders[16];
static volatile unsigned o_in, o_out;   /* one thread writes, one reads */

static void order(enum order what, int value, const char *text)
{
	if (o_in - o_out == 16)
		return;
	orders[o_in % 16].what = what;
	orders[o_in % 16].value = value;
	snprintf(orders[o_in % 16].text, sizeof(orders[0].text), "%s", text ? text : "");
	__asm__ volatile("" ::: "memory");
	o_in++;
	dc_wake();
}

static int next_order(int *value, char *text)
{
	int what = 0;
	if (o_in != o_out) {
		what = orders[o_out % 16].what;
		*value = orders[o_out % 16].value;
		if (text != NULL)
			strcpy(text, orders[o_out % 16].text);
		o_out++;
	}
	return what;
}

void dc_yt_search(const char *words) { order(DO_SEARCH, 0, words); }
bool dc_yt_active(void) { return Y.active; }
const char *dc_yt_words(void) { return Y.words; }

static int clamp(int v, int low, int high)
{
	return v < low ? low : v > high ? high : v;
}

/* --------------------------------------------------------------- pictures */

struct jpeg_stop { struct jpeg_error_mgr mgr; jmp_buf back; };

static void jpeg_fail(j_common_ptr c)
{
	longjmp(((struct jpeg_stop *)c->err)->back, 1);
}

static void jpeg_quiet(j_common_ptr c)
{
	(void)c;
}

static bool show_thumb(int n, const uint8_t *data, size_t size)
{
	struct jpeg_decompress_struct c;
	struct jpeg_stop stop;
	static uint8_t row[THUMB_W * 3];
	static uint16_t line[THUMB_W] __attribute__((aligned(32)));
	uint8_t *rows = row;

	c.err = jpeg_std_error(&stop.mgr);
	stop.mgr.error_exit = jpeg_fail;
	stop.mgr.output_message = jpeg_quiet;
	if (setjmp(stop.back)) {
		jpeg_destroy_decompress(&c);
		return false;
	}
	jpeg_create_decompress(&c);
	jpeg_mem_src(&c, (unsigned char *)data, size);
	jpeg_read_header(&c, TRUE);
	c.scale_num = 1;
	c.scale_denom = 2;
	c.out_color_space = JCS_RGB;
	c.dct_method = JDCT_IFAST;
	c.do_fancy_upsampling = FALSE;
	jpeg_start_decompress(&c);
	if (c.output_width != THUMB_W || c.output_height != THUMB_H || c.output_components != 3)
		longjmp(stop.back, 1);
	for (int y = 0; y < THUMB_H; y++) {
		jpeg_read_scanlines(&c, &rows, 1);
		for (int x = 0; x < THUMB_W; x++)
			line[x] = (row[x * 3] >> 3) << 11 | (row[x * 3 + 1] >> 2) << 5 | row[x * 3 + 2] >> 3;
		pvr_txr_load(line, (uint8_t *)thumbs + (((n / 6) * 96 + y) * 1024 + (n % 6) * THUMB_W) * 2, sizeof(line));
	}
	jpeg_finish_decompress(&c);
	jpeg_destroy_decompress(&c);
	return true;
}

/* ------------------------------------------------------------------ player */

#define PIECES 4
#define RING 65536                      /* samples of sound, 1.5 seconds */
#define STREAM 32768                    /* bytes per channel in the memory of the sound chip */

struct stream {
	struct yt_track t;
	struct yt_get get;
	const char *url;
	struct yt_piece q[PIECES];
	int n, next;                    /* pieces here, next one to load */
	size_t before;                  /* bytes of the last piece from an earlier try */
	int tries;
	uint64_t retry;
	AVCodecContext *c;
	bool flushed;
};

static struct {
	struct stream v, a;
	AVFrame *frame, *sound;
	AVPacket *packet;
	bool have;                      /* frame waits for its time */
	int frame_at;
	/* sound: numbers of samples since the start of the film */
	int16_t *ring;
	int64_t from, to;
	int rate;
	snd_stream_hnd_t snd;
	bool playing, starved;
	int base;                       /* position at .. */
	uint64_t since;                 /* .. this time */
	int late, good;
	/* for the log */
	uint32_t frames, decode_us, worst;
	/* a file of a web page instead of two streams in pieces */
	bool plain;
	struct media m;
	uint64_t opened;
} P;

static struct media_track *track(const struct stream *s) { return s == &P.v ? &P.m.v : &P.m.a; }

/* film grain of AV1, left out of the library but still mentioned in it */
void ff_aom_uninit_film_grain_params(void *s);
void ff_aom_uninit_film_grain_params(void *s)
{
	(void)s;
}

static int position(void)
{
	return P.playing ? P.base + (int)((timer_us_gettime64() - P.since) / 1000) : P.base;
}

static int64_t sample_at(int ms)
{
	return (int64_t)ms * P.rate / 1000;
}

static int part_ms(const struct yt_track *t, int i)
{
	const uint32_t x = i < t->count ? t->parts[i].start : t->parts[t->count - 1].start + t->parts[t->count - 1].duration;
	return (int)((uint64_t)(x - t->parts[0].start) * 1000 / t->index_scale);
}

static int sample_ms(const struct yt_track *t, int64_t time)
{
	return (int)(time * 1000 / t->scale - (int64_t)t->parts[0].start * 1000 / t->index_scale);
}

static bool whole(const struct yt_piece *p, int i)
{
	return p->samples[i].offset + p->samples[i].size <= p->got;
}

static bool at_end(const struct stream *s)
{
	struct media_sample x;
	if (P.plain)
		return media_peek(&P.m, track(s), &x) < 0;
	return s->n == 0 && s->next >= s->t.count;
}

/* the film is here up to this time */
static int loaded(const struct stream *s)
{
	if (P.plain)
		return at_end(s) ? INT32_MAX : media_loaded(&P.m, track(s));
	for (int k = s->n - 1; k >= 0; k--) {
		const struct yt_piece *p = &s->q[k];
		if (p->got == p->size)
			return part_ms(&s->t, p->number + 1);
		for (int i = p->count - 1; i >= 0; i--)
			if (whole(p, i))
				return sample_ms(&s->t, p->samples[i].time);
	}
	return s->n == 0 && s->next < s->t.count ? part_ms(&s->t, s->next) : s->n == 0 ? part_ms(&s->t, s->t.count) :
		part_ms(&s->t, s->q[0].number);
}

static void request(struct stream *s)
{
	struct yt_piece *p = &s->q[s->n - 1];
	const uint32_t from = s->t.parts[p->number].offset;

	s->before = p->got;
	s->get.fixed = true;
	s->get.data = p->data + p->got;
	s->get.room = p->size - p->got;
	yt_start(&s->get, s->url, NULL, from + p->got, from + p->size - 1);
}

static void media_failed(void)
{
	const char *e = P.m.error;
	snprintf(Y.message, sizeof(Y.message), "%s", strcmp(e, "kind") == 0 ? T("Only MP4 (H.264 with AAC) and MP3 can be played.",
			"Nur MP4 (H.264 mit AAC) und MP3 lassen sich abspielen.") :
		 strcmp(e, "size") == 0 ? T("The film is too long.", "Der Film ist zu lang.") :
		 strcmp(e, "order") == 0 ? T("The file is not made for playing while it loads.",
			"Die Datei ist nicht zum Abspielen beim Laden gemacht.") :
		 strcmp(e, "memory") == 0 ? T("Not enough memory.", "Zu wenig Speicher.") :
		 strcmp(e, "network") == 0 || P.m.get.final ? T("The server does not send this file in parts.",
			"Der Server schickt diese Datei nicht in Teilen.") : e);
}

/* false: the film cannot go on */
static bool feed(struct stream *s)
{
	if (P.plain) {
		if (s == &P.a || media_feed(&P.m, timer_ms_gettime64()))
			return true;
		media_failed();
		return false;
	}
	if (s->n > 0) {
		struct yt_piece *p = &s->q[s->n - 1];
		if (p->got < p->size && s->retry == 0) {
			p->got = s->before + s->get.len;
			if (!yt_piece_parse(&s->t, p)) {
				snprintf(Y.message, sizeof(Y.message), "%s", T("The film is damaged.", "Der Film ist beschädigt."));
				return false;
			}
			if (!s->get.busy && p->got < p->size) {         /* broken off */
				if (++s->tries > 4) {
					snprintf(Y.message, sizeof(Y.message), "%s", s->get.error[0] ? s->get.error :
						 T("The connection broke off.", "Die Verbindung ist abgebrochen."));
					return false;
				}
				s->retry = timer_ms_gettime64() + 700 * s->tries;
			}
			if (p->got == p->size)
				s->tries = 0;
		}
		if (s->retry != 0 && timer_ms_gettime64() >= s->retry) {
			s->retry = 0;
			request(s);
		}
	}
	if (s->get.busy || s->retry != 0 || s->n == PIECES || s->next >= s->t.count)
		return true;
	size_t bytes = 0;
	for (int i = 0; i < s->n; i++)
		bytes += s->q[i].size;
	/* enough for a while; one more is always allowed */
	if (s->n > 1 && (bytes > 400 * 1024 || loaded(s) - position() > 20000))
		return true;
	const size_t size = s->t.parts[s->next].size;
	uint8_t *data = memalign(32, size + AV_INPUT_BUFFER_PADDING_SIZE);
	if (data == NULL) {
		if (s->n > 0)
			return true;            /* later, when others are done */
		snprintf(Y.message, sizeof(Y.message), "%s", T("Not enough memory.", "Zu wenig Speicher."));
		return false;
	}
	memset(data + size, 0, AV_INPUT_BUFFER_PADDING_SIZE);
	s->q[s->n++] = (struct yt_piece){ .data = data, .size = size, .number = s->next++ };
	request(s);
	return true;
}

/* 1: sent, 0: nothing there yet, -1: the end */
static int supply(struct stream *s)
{
	if (P.plain && s->c != NULL) {
		struct media_sample x;
		const int r = media_peek(&P.m, track(s), &x);
		if (r > 0) {
			P.packet->data = (uint8_t *)media_bytes(&P.m, &x);
			P.packet->size = x.size;
			P.packet->pts = x.time;
			avcodec_send_packet(s->c, P.packet);
			media_next(&P.m, track(s));
			return 1;
		}
		if (r == 0)
			return 0;
	}
	while (s->n > 0) {
		struct yt_piece *p = &s->q[0];
		if (p->at < p->count) {
			if (!whole(p, p->at))
				return 0;
			const struct yt_sample *x = &p->samples[p->at++];
			P.packet->data = p->data + x->offset;
			P.packet->size = x->size;
			P.packet->pts = x->time;
			avcodec_send_packet(s->c, P.packet);    /* a broken one is skipped */
			return 1;
		}
		if (p->got < p->size)
			return 0;
		yt_piece_free(p);
		memmove(s->q, s->q + 1, --s->n * sizeof(*p));
		memset(&s->q[s->n], 0, sizeof(*p));
	}
	if (s->next < s->t.count)
		return 0;
	if (!s->flushed) {
		avcodec_send_packet(s->c, NULL);
		s->flushed = true;
		return 1;
	}
	return -1;
}

/* the ring keeps a little of what was heard, to go on after a pause */
static bool decode_sound(void)
{
	const int64_t low = sample_at(position()) - 1024;
	int r;

	if (P.a.c == NULL || P.to + 2048 - low > RING)
		return false;
	r = avcodec_receive_frame(P.a.c, P.sound);
	if (r != 0)
		return r != AVERROR_EOF && supply(&P.a) > 0;
	if (P.sound->sample_rate != P.rate && !P.playing && P.sound->sample_rate >= 8000 && P.sound->sample_rate <= 48000) {
		P.rate = P.sound->sample_rate;
		P.from = P.to = sample_at(P.base);
	}
	const int n = P.sound->nb_samples, channels = P.sound->ch_layout.nb_channels;
	const float *left = (float *)P.sound->data[0], *right = (float *)P.sound->data[channels > 1 ? 1 : 0];
	const int64_t start = P.sound->pts * P.rate / P.a.t.scale -
		(int64_t)P.a.t.parts[0].start * P.rate / P.a.t.index_scale;
	int skip = 0;
	if (P.sound->format != AV_SAMPLE_FMT_FLTP || start + n <= P.to)
		return true;
	if (start < P.to)
		skip = P.to - start;
	for (int gap = clamp(start - P.to, 0, 1024); gap > 0; gap--, P.to++)
		P.ring[P.to % RING * 2] = P.ring[P.to % RING * 2 + 1] = 0;
	for (int i = skip; i < n; i++, P.to++) {
		P.ring[P.to % RING * 2] = clamp((int)(left[i] * 32767), -32768, 32767);
		P.ring[P.to % RING * 2 + 1] = clamp((int)(right[i] * 32767), -32768, 32767);
	}
	return true;
}

static void *give_sound(snd_stream_hnd_t h, int want, int *got)
{
	static int16_t out[STREAM / 2 * 2] __attribute__((aligned(32)));
	int n = want / 4;

	(void)h;
	n = n > STREAM / 2 ? STREAM / 2 : n;
	for (int i = 0; i < n; i++) {
		if (P.from < P.to) {
			memcpy(out + i * 2, P.ring + P.from % RING * 2, 4);
			P.from++;
		} else {
			out[i * 2] = out[i * 2 + 1] = 0;
			P.starved = true;
		}
	}
	*got = n * 4;
	return out;
}

/* true: did something */
static bool decode_film(void)
{
	const uint64_t start = timer_us_gettime64();
	int r;

	if (P.have || P.v.c == NULL)
		return false;
	r = avcodec_receive_frame(P.v.c, P.frame);
	if (r == 0) {
		P.frame_at = sample_ms(&P.v.t, P.frame->pts);
		P.have = true;
	} else if (r == AVERROR_EOF || supply(&P.v) <= 0)
		return false;
	const uint32_t t = timer_us_gettime64() - start;
	P.decode_us += t;
	if (t > P.worst)
		P.worst = t;
	return true;
}

/* brightness and colour of films do not use all 256 steps, those of the PowerVR do */
static uint8_t bright[256], colour[256];

static void tables(void)
{
	for (int i = 0; i < 256; i++) {
		bright[i] = clamp((i - 16) * 255 / 219, 0, 255);
		colour[i] = clamp(128 + (i - 128) * 255 / 224, 0, 255);
	}
}

static void show_frame(void)
{
	static uint32_t line[FILM_W / 2] __attribute__((aligned(32)));
	const AVFrame *f = P.frame;
	const int to = Y.film == 0 ? 1 : 0;
	/* larger ones: every second pixel */
	const int half = f->width > FILM_W || f->height > FILM_H;
	const int w = (f->width >> half) & ~1, h = f->height >> half, bytes = (w * 2 + 31) & ~31;

	if ((f->format != AV_PIX_FMT_YUV420P && f->format != AV_PIX_FMT_YUVJ420P) || w > FILM_W || h > FILM_H)
		return;
	for (int y = 0; y < h && half; y++) {
		const uint8_t *l = f->data[0] + y * 2 * f->linesize[0];
		const uint8_t *u = f->data[1] + y * f->linesize[1], *v = f->data[2] + y * f->linesize[2];
		for (int x = 0; x < w / 2; x++, l += 4)
			line[x] = colour[u[x * 2]] | bright[l[0]] << 8 | colour[v[x * 2]] << 16 | (uint32_t)bright[l[2]] << 24;
		pvr_txr_load(line, (uint8_t *)films[to] + y * FILM_W * 2, bytes);
	}
	for (int y = 0; y < h && !half; y++) {
		const uint8_t *l = f->data[0] + y * f->linesize[0];
		const uint8_t *u = f->data[1] + y / 2 * f->linesize[1], *v = f->data[2] + y / 2 * f->linesize[2];
		for (int x = 0; x < w / 2; x++, l += 2)
			line[x] = colour[u[x]] | bright[l[0]] << 8 | colour[v[x]] << 16 | (uint32_t)bright[l[1]] << 24;
		pvr_txr_load(line, (uint8_t *)films[to] + y * FILM_W * 2, bytes);
	}
	Y.w = w;
	Y.h = h;
	Y.film = to;
	dc_ui_changed();
}

static void halt(void)
{
	if (!P.playing)
		return;
	P.base = position();
	P.playing = false;
	snd_stream_stop(P.snd);
}

static void go(void)
{
	P.from = sample_at(P.base);
	if (P.from > P.to)
		P.from = P.to;
	if (P.from < P.to - RING)
		P.from = P.to - RING;
	P.starved = false;
	snd_stream_start(P.snd, P.rate, 1);
	P.since = timer_us_gettime64();
	P.playing = true;
}

static void empty(struct stream *s)
{
	yt_cancel(&s->get);
	while (s->n > 0)
		yt_piece_free(&s->q[--s->n]);
	s->before = 0;
	s->retry = 0;
	s->tries = 0;
	s->flushed = false;
}

/* to the start of a part: only there a picture is complete */
static void seek(int ms)
{
	int i = 0, k = 0;

	halt();
	if (P.plain && !P.m.v.there) {          /* only sound */
		while (k + 1 < P.a.t.count && part_ms(&P.a.t, k + 1) <= ms)
			k++;
		media_to(&P.m.a, k);
		media_seek(&P.m);
		avcodec_flush_buffers(P.a.c);
		P.base = part_ms(&P.a.t, k);
		P.from = P.to = sample_at(P.base);
		P.a.flushed = false;
		Y.state = WAITING;
		return;
	}
	while (i + 1 < P.v.t.count && part_ms(&P.v.t, i + 1) <= ms)
		i++;
	ms = part_ms(&P.v.t, i);
	while (k + 1 < P.a.t.count && part_ms(&P.a.t, k + 1) <= ms)
		k++;
	empty(&P.v);
	empty(&P.a);
	P.v.next = i;
	P.a.next = k;
	if (P.plain) {
		media_to(&P.m.v, i);
		if (P.m.a.there)
			media_to(&P.m.a, k);
		media_seek(&P.m);
	}
	avcodec_flush_buffers(P.v.c);
	if (P.a.c != NULL)
		avcodec_flush_buffers(P.a.c);
	P.have = false;
	P.base = ms;
	P.from = P.to = sample_at(ms);
	Y.state = WAITING;
}

AVCodecContext *yt_decoder(enum AVCodecID id, const struct yt_track *t);
AVCodecContext *yt_decoder(enum AVCodecID id, const struct yt_track *t)
{
	AVCodecContext *c = avcodec_alloc_context3(avcodec_find_decoder(id));

	if (c == NULL)
		return NULL;
	c->extradata = av_mallocz(t->extra_size + AV_INPUT_BUFFER_PADDING_SIZE);
	if (c->extradata != NULL) {
		memcpy(c->extradata, t->extra, t->extra_size);
		c->extradata_size = t->extra_size;
	}
	c->thread_count = 1;
	c->pkt_timebase = (AVRational){ 1, t->scale };
	if (c->extradata == NULL || avcodec_open2(c, NULL, NULL) < 0)
		avcodec_free_context(&c);
	return c;
}

/* orders while a film opens or plays; true: leave it */
static bool obey(void)
{
	int value, what;

	while ((what = next_order(&value, NULL)) != 0) {
		if (what == DO_CLOSE || what == DO_EXIT)
			return true;
		if (Y.state == OPENING || Y.state == REFUSED)
			continue;
		if (what == DO_PAUSE) {
			if (Y.state == ENDED) {
				seek(0);
			} else if (Y.state == PAUSED) {
				Y.state = WAITING;
			} else {
				halt();
				Y.state = PAUSED;
			}
		} else if (what == DO_SEEK) {
			const int now = position();
			/* a part takes five seconds: forward at least one, back never less than asked for */
			seek(clamp(now + value, 0, Y.length - 1));
			if (value > 0 && P.base <= now)
				seek(clamp(now + value + 5500, 0, Y.length - 1));
		}
	}
	return false;
}

/* the answer is in g afterwards; false: leave */
static bool wait_get(struct yt_get *g, struct yt_get *h)
{
	while (g->busy || (h != NULL && h->busy)) {
		yt_poll();
		if (obey())
			return false;
		dc_wait(4);
	}
	return true;
}

static bool failed(const char *why)
{
	snprintf(Y.message, sizeof(Y.message), "%s", why);
	Y.state = REFUSED;
	printf("[YT] %s\n", why);
	return true;
}

/* the rest is the same for all; false: the person left (never) */
static bool open_sound(bool video, bool sound)
{
	P.frame = av_frame_alloc();
	P.sound = av_frame_alloc();
	P.packet = av_packet_alloc();
	P.ring = malloc(RING * 4);
	if ((video && P.v.c == NULL) || (sound && P.a.c == NULL) || P.frame == NULL || P.sound == NULL || P.packet == NULL ||
	    P.ring == NULL)
		return failed(T("Not enough memory.", "Zu wenig Speicher."));
	P.rate = sound ? P.a.t.scale : 44100;   /* the decoder knows it after the first frame only */
	if (P.rate < 8000 || P.rate > 48000)
		return failed(T("Unknown kind of sound.", "Unbekannte Art von Ton."));
	snd_stream_init_ex(2, STREAM);
	P.snd = snd_stream_alloc(give_sound, STREAM);
	if (P.snd == SND_STREAM_INVALID)
		return failed(T("No sound channel is free.", "Kein Tonkanal frei."));
	Y.length = video ? part_ms(&P.v.t, P.v.t.count) : part_ms(&P.a.t, P.a.t.count);
	Y.state = WAITING;
	return true;
}

/* a file of a web page; false: the person left */
static bool open_media(const char *url)
{
	int r;

	P.plain = true;
	P.m.url = url;
	while ((r = media_open(&P.m, timer_ms_gettime64())) == 0) {
		yt_poll();
		if (obey())
			return false;
		dc_wait(4);
	}
	if (r < 0) {
		media_failed();
		return failed(Y.message);
	}
	P.v.t = P.m.v.t;
	P.a.t = P.m.a.t;
	if (P.m.v.there)
		P.v.c = yt_decoder(AV_CODEC_ID_H264, &P.v.t);
	if (P.m.a.there)
		P.a.c = yt_decoder(P.m.a.codec == MEDIA_MP3 ? AV_CODEC_ID_MP3 : AV_CODEC_ID_AAC, &P.a.t);
	return open_sound(P.m.v.there, P.m.a.there);
}

/* false: the person left */
static bool open_film(const char *id, struct yt_player *player)
{
	struct yt_get g = { 0 };
	char *post = yt_player_post(id, dc_german);
	bool stay;

	yt_start(&g, YT_PLAYER, post, -1, 0);
	free(post);
	stay = wait_get(&g, NULL);
	if (stay && g.failed)
		failed(g.error);
	else if (stay && (g.data == NULL || !yt_player_parse(player, (char *)g.data)))
		failed(player->reason[0] ? player->reason : T("There is no small version of this video.",
							      "Von diesem Video gibt es keine kleine Fassung."));
	yt_end(&g);
	if (!stay || Y.state == REFUSED)
		return stay;
	if (player->title[0])
		snprintf(Y.title, sizeof(Y.title), "%s", player->title);
	P.v.url = player->video.url;
	P.a.url = player->audio.url;
	yt_start(&P.v.get, P.v.url, NULL, 0, player->video.index_to);
	yt_start(&P.a.get, P.a.url, NULL, 0, player->audio.index_to);
	if (!wait_get(&P.v.get, &P.a.get))
		return false;
	if (P.v.get.failed || P.a.get.failed)
		return failed(P.v.get.failed ? P.v.get.error : P.a.get.error);
	const bool ok = yt_track_parse(&P.v.t, P.v.get.data, P.v.get.len, player->video.index_from) &&
		yt_track_parse(&P.a.t, P.a.get.data, P.a.get.len, player->audio.index_from);
	free(P.v.get.data);
	free(P.a.get.data);
	P.v.get.data = P.a.get.data = NULL;
	if (!ok)
		return failed(T("Unknown kind of film.", "Unbekannte Art von Film."));
	P.v.c = yt_decoder(AV_CODEC_ID_H264, &P.v.t);
	P.a.c = yt_decoder(AV_CODEC_ID_AAC, &P.a.t);
	return open_sound(true, true);
}

/* slow scenes: first without smoothing of the edges of blocks, then without
 * pictures no other one needs */
static void keep_up(int late)
{
	if (late > P.late)
		P.late = late;
	if (late > 90) {
		P.v.c->skip_loop_filter = AVDISCARD_ALL;
		/* a film that is much too large: complete pictures only, the sound goes on */
		P.v.c->skip_frame = late > 2000 ? AVDISCARD_NONKEY : late > 300 ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
		P.good = 0;
	} else if (++P.good > 150) {
		P.v.c->skip_loop_filter = AVDISCARD_DEFAULT;
		P.v.c->skip_frame = AVDISCARD_DEFAULT;
	}
}

static void film_log(void)
{
	static uint64_t next;
	const uint64_t now = timer_ms_gettime64();

	if (!dc_report || now < next)
		return;
	next = now + 5000;
	struct mallinfo m = mallinfo();
	printf("[YT] state %d at %d of %d ms, loaded to %d and %d, %lu frames, %lu us each, worst %lu, late %d, heap %d top %d\n",
	       Y.state, Y.pos, Y.length, loaded(&P.v), loaded(&P.a), (unsigned long)P.frames,
	       (unsigned long)(P.frames ? P.decode_us / P.frames : 0), (unsigned long)P.worst, P.late,
	       (int)m.uordblks, (int)m.arena);
	P.frames = P.decode_us = P.worst = P.late = 0;
}

static void run_film(void)
{
	while (!obey()) {
		bool did = false;

		if (Y.state == REFUSED) {
			dc_wait(100);
			continue;
		}
		yt_poll();
		if (!feed(&P.v) || !feed(&P.a)) {
			halt();
			Y.state = REFUSED;
			printf("[YT] %s\n", Y.message);
			continue;
		}
		if (P.playing)
			snd_stream_poll(P.snd);
		/* sound first: a gap in it is worse than a late picture */
		for (int i = 0; i < 4 && decode_sound(); i++)
			did = true;
		did |= decode_film();
		if (P.playing)
			snd_stream_poll(P.snd);

		const int now = position();
		const bool sound_end = at_end(&P.a), film_end = at_end(&P.v) && !P.have && !did;
		if (P.have && (Y.film < 0 || (Y.state == WAITING && P.frame_at <= P.base) || (P.playing && now >= P.frame_at - 6))) {
			show_frame();
			if (P.playing)
				keep_up(now - P.frame_at);
			P.have = false;
			P.frames++;
			did = true;
		}
		if (P.playing) {
			if (film_end && now >= Y.length - 100) {
				halt();
				P.base = Y.length;
				Y.state = ENDED;
				Y.shown_until = timer_ms_gettime64() + 3000;
			} else if ((P.starved && !sound_end) || (!P.have && !film_end && now > loaded(&P.v) + 200)) {
				halt();                 /* nothing left: load some seconds first */
				Y.state = WAITING;
			}
		} else if (Y.state == WAITING) {
			const int want = clamp(P.base + 3000, 0, Y.length);
			if ((P.have || film_end) && (P.to - sample_at(P.base) > STREAM * 5 / 8 || (sound_end && !did)) &&
			    (loaded(&P.v) >= want || P.v.n == PIECES) && (loaded(&P.a) >= clamp(want, 0, part_ms(&P.a.t, P.a.t.count)) ||
									   P.a.n == PIECES)) {
				go();
				Y.state = PLAYING;
				dc_ui_changed();
			}
		}
		Y.pos = clamp(position(), 0, Y.length);
		Y.loaded = loaded(&P.v);
		film_log();
		if (!did)
			dc_wait(3);
	}
	halt();
}

/* id: of YouTube, or an address */
static void play(const char *id, const char *title, bool plain)
{
	struct yt_player player;

	extern uint64_t dc_alive;

	dc_alive = 0;           /* standing still is right now */
	dc_sound_end();
	memset(&P, 0, sizeof(P));
	memset(&player, 0, sizeof(player));
	P.snd = SND_STREAM_INVALID;
	Y.film = -1;
	Y.pos = Y.length = Y.loaded = 0;
	Y.message[0] = 0;
	snprintf(Y.title, sizeof(Y.title), "%s", title);
	Y.state = OPENING;
	Y.screen = PLAYER;
	Y.shown_until = timer_ms_gettime64() + 5000;
	dc_ui_changed();
	if (plain ? open_media(id) : open_film(id, &player))
		run_film();
	Y.pos = clamp(position(), 0, Y.length);
	if (P.snd != SND_STREAM_INVALID)
		snd_stream_destroy(P.snd);
	snd_stream_shutdown();
	for (struct stream *s = &P.v; s != NULL; s = s == &P.v ? &P.a : NULL) {
		empty(s);
		if (P.plain)
			memset(&s->t, 0, sizeof(s->t));         /* of P.m */
		if (s->get.fixed)
			s->get.data = NULL;             /* belonged to a piece */
		yt_end(&s->get);
		yt_track_free(&s->t);
		avcodec_free_context(&s->c);
	}
	av_frame_free(&P.frame);
	av_frame_free(&P.sound);
	av_packet_free(&P.packet);
	free(P.ring);
	media_free(&P.m);
	yt_player_free(&player);
	Y.message[0] = 0;
	Y.screen = LIST;
	dc_ui_changed();
}

/* ------------------------------------------------------------------ search */

static void search(const char *words)
{
	struct yt_search s = { .videos = Y.videos };
	struct yt_get g = { .sink = yt_search_data, .ud = &s };
	char *post = yt_search_post(words, dc_german);
	bool stop = false;

	snprintf(Y.words, sizeof(Y.words), "%s", words);
	Y.count = Y.at = Y.row = 0;
	memset(Y.thumb, 0, sizeof(Y.thumb));
	Y.message[0] = 0;
	Y.busy = true;
	dc_ui_changed();
	yt_start(&g, YT_SEARCH, post, -1, 0);
	free(post);
	while (g.busy && !stop) {
		yt_poll();
		Y.count = s.count;
		stop = o_in != o_out;           /* another order: the main loop does it */
		dc_wait(4);
	}
	yt_search_end(&s);
	Y.count = s.count;
	Y.busy = false;
	if (g.failed && !stop)
		snprintf(Y.message, sizeof(Y.message), "%s: %s", T("YouTube does not answer", "YouTube antwortet nicht"), g.error);
	else if (s.count == 0 && !stop)
		snprintf(Y.message, sizeof(Y.message), "%s", T("Nothing found.", "Nichts gefunden."));
	yt_end(&g);
	printf("[YT] %d videos\n", s.count);
	dc_ui_changed();
}

static bool asked[YT_RESULTS];          /* a picture that failed is not asked for again */

/* loads the picture of one more video, the ones on the screen first */
static void load_thumbs(struct yt_get g[2], int number[2])
{
	char url[64];

	for (int i = 0; i < 2; i++) {
		if (g[i].busy)
			continue;
		if (number[i] >= 0) {
			if (!g[i].failed && show_thumb(number[i], g[i].data, g[i].len))
				Y.thumb[number[i]] = true;
			number[i] = -1;
			dc_ui_changed();
		}
		for (int k = 0; k < Y.count; k++) {
			const int n = (Y.row * 3 + k) % Y.count;
			if (asked[n])
				continue;
			asked[n] = true;
			snprintf(url, sizeof(url), "https://i.ytimg.com/vi/%s/mqdefault.jpg", Y.videos[n].id);
			number[i] = yt_start(&g[i], url, NULL, -1, 0) ? n : -1;
			break;
		}
	}
}

/* films of a test disc from memory: reading the disc would stop everything else */
static void test_films(void)
{
	static const char *names[] = { "v.mp4", "a.m4a" };
	char path[32];

	yt_test = "/cd/yt";
	if (access("/cd/yt/disc", F_OK) == 0)
		return;
	for (int i = 0; i < 2; i++) {
		void *data = NULL;
		sprintf(path, "/cd/yt/%s", names[i]);
		const ssize_t n = fs_load(path, &data);
		if (n > 0)
			fs_ramdisk_attach(names[i], data, n);
	}
}

static bool prepare(void)
{
	if (thumbs == NULL) {
		thumbs = pvr_mem_malloc(1024 * 512 * 2);
		films[0] = pvr_mem_malloc(FILM_W * FILM_H * 2);
		films[1] = pvr_mem_malloc(FILM_W * FILM_H * 2);
		tables();
		av_log_set_level(AV_LOG_QUIET);
	}
	return thumbs != NULL && films[0] != NULL && films[1] != NULL;
}

/* a film or sound file of a web page; -> did it come to its end? POS, LENGTH: milliseconds */
bool dc_media(const char *url, const char *title, int *pos, int *length)
{
	*pos = *length = 0;
	if (!prepare())
		return false;
	o_out = o_in;
	Y.screen = PLAYER;
	Y.active = true;
	play(url, title, true);
	*pos = Y.pos;
	*length = Y.length;
	Y.active = false;
	dc_ui_changed();
	return *length > 0 && *pos >= *length - 100;
}

/* text: words to search for, or the number of a video with "=" before it */
void dc_youtube(const char *text)
{
	struct yt_get g[2] = { 0 };
	int number[2] = { -1, -1 }, value, what;
	char words[128];

	if (!prepare())
		return;
	o_out = o_in;
	Y.screen = LIST;
	Y.active = true;
	Y.message[0] = 0;
	dc_ui_changed();
	if (yt_test == NULL && access("/cd/yt/search.json", F_OK) == 0)
		test_films();
	if (yt_test == NULL && (net_default_dev == NULL || net_default_dev->ip_addr[0] == 0))
		snprintf(Y.message, sizeof(Y.message), "%s", T("No network. A broadband or LAN adapter is needed.",
							       "Kein Netzwerk. Nötig ist ein Breitband- oder LAN-Adapter."));
	else if (text[0] == '=')
		order(DO_PLAY, -1, text + 1);
	else if (text[0])
		order(DO_SEARCH, 0, text);
	else if (Y.count == 0)
		dc_ui_ask_search();
	for (;;) {
		what = next_order(&value, words);
		if (what == DO_EXIT || what == DO_CLOSE)
			break;
		if (what == DO_SEARCH || what == DO_PLAY) {
			for (int i = 0; i < 2; i++) {
				yt_end(&g[i]);
				number[i] = -1;
			}
			memcpy(asked, Y.thumb, sizeof(asked));
			if (what == DO_SEARCH) {
				search(words);
				memset(asked, 0, sizeof(asked));
			} else
				play(value >= 0 ? Y.videos[value].id : words, value >= 0 ? Y.videos[value].title : "", false);
			if (what == DO_PLAY && value < 0)
				break;                  /* it was a link in a page */
			continue;
		}
		yt_poll();
		load_thumbs(g, number);
		dc_wait(g[0].busy || g[1].busy ? 4 : 200);
	}
	yt_end(&g[0]);
	yt_end(&g[1]);
	Y.active = false;
	dc_ui_changed();
}

/* =============================================== thread of the picture */

#define TILE_W 189
#define TILE_H 186
#define TOP 66
#define ROWS 2

static void tile(int i, int *x, int *y)
{
	*x = MARGIN + i % 3 * (TILE_W + 12);
	*y = TOP + (i / 3 - Y.row) * (TILE_H + 6);
}

static void move(int to)
{
	if (Y.count == 0)
		return;
	Y.at = clamp(to, 0, Y.count - 1);
	if (Y.at / 3 < Y.row)
		Y.row = Y.at / 3;
	if (Y.at / 3 >= Y.row + ROWS)
		Y.row = Y.at / 3 - ROWS + 1;
	dc_ui_changed();
	dc_wake();                      /* their pictures come first */
}

static void choose(int i)
{
	if (i < Y.count)
		order(DO_PLAY, i, NULL);
}

static void wake_bar(void)
{
	Y.shown_until = timer_ms_gettime64() + 3000;
	dc_ui_changed();
}

/* true: the pointer is not wanted */
bool dc_yt_input(const struct dc_input *in, bool *hide)
{
	const uint32_t r = in->repeat;
	int dx = r & CONT_DPAD_RIGHT ? 1 : r & CONT_DPAD_LEFT ? -1 : 0;
	int dy = r & CONT_DPAD_DOWN ? 1 : r & CONT_DPAD_UP ? -1 : 0;

	if (dx != 0 || dy != 0)
		*hide = true;
	if (Y.screen == PLAYER) {
		if (in->moved || in->pressed || in->click)
			wake_bar();
		if (in->pressed & CONT_B || in->right)
			order(DO_CLOSE, 0, NULL);
		else if (in->click && in->y >= H - 62 && in->y < H - 30 && Y.length > 0)
			order(DO_SEEK, clamp((int64_t)(in->x - MARGIN) * Y.length / (W - 2 * MARGIN), 0, Y.length) - Y.pos, NULL);
		else if (in->pressed & (CONT_A | CONT_START) || in->click)
			order(DO_PAUSE, 0, NULL);
		else if (in->pressed & (CONT_DPAD_LEFT | CONT_DPAD_RIGHT))
			order(DO_SEEK, dx * 10000, NULL);
		else if (in->pressed & (DC_PAD_L | DC_PAD_R))
			order(DO_SEEK, in->pressed & DC_PAD_R ? 60000 : -60000, NULL);
		return true;
	}
	if (in->pressed & CONT_B || in->right)
		order(DO_EXIT, 0, NULL);
	if (in->pressed & (CONT_X | CONT_START)) {
		*hide = true;
		dc_ui_ask_search();
		return true;
	}
	if (dy == 0)
		dy = in->wheel > 0 ? 1 : in->wheel < 0 ? -1 : 0;
	if (in->pressed & (DC_PAD_L | DC_PAD_R))
		dy = in->pressed & DC_PAD_R ? ROWS : -ROWS;
	if (dx != 0 || dy != 0)
		move(Y.at + dx + (dy * 3 > 0 && Y.at + dy * 3 >= Y.count && Y.at / 3 == (Y.count - 1) / 3 ? 0 :
				  dy < 0 && Y.at + dy * 3 < 0 ? -(Y.at / 3 * 3) : dy * 3));
	int under = -1;
	if (!*hide)
		for (int i = Y.row * 3; i < Y.count && i < (Y.row + ROWS) * 3; i++) {
			int x, y;
			tile(i, &x, &y);
			if (in->x >= x && in->x < x + TILE_W && in->y >= y && in->y < y + TILE_H)
				under = i;
		}
	if (under >= 0 && in->moved && Y.at != under)
		move(under);
	if (!*hide && in->y < TOP - 6 && (in->click || in->pressed & CONT_A))
		dc_ui_ask_search();
	else if (in->pressed & CONT_A && (*hide || under >= 0))
		choose(Y.at);
	else if (in->click && under >= 0)
		choose(under);
	return true;
}

/* true: used. Everything else goes into the line for the search. */
bool dc_yt_key(int code)
{
	if (Y.screen == PLAYER) {
		wake_bar();
		switch (code) {
		case NS_KEY_ESCAPE: case NS_KEY_DELETE_LEFT: order(DO_CLOSE, 0, NULL); break;
		case NS_KEY_LEFT: order(DO_SEEK, -10000, NULL); break;
		case NS_KEY_RIGHT: order(DO_SEEK, 10000, NULL); break;
		case NS_KEY_PAGE_UP: order(DO_SEEK, -60000, NULL); break;
		case NS_KEY_PAGE_DOWN: order(DO_SEEK, 60000, NULL); break;
		case ' ': case NS_KEY_CR: case 'k': order(DO_PAUSE, 0, NULL); break;
		}
		return true;
	}
	switch (code) {
	case NS_KEY_ESCAPE: order(DO_EXIT, 0, NULL); return true;
	case NS_KEY_LEFT: move(Y.at - 1); return true;
	case NS_KEY_RIGHT: move(Y.at + 1); return true;
	case NS_KEY_UP: move(Y.at >= 3 ? Y.at - 3 : Y.at); return true;
	case NS_KEY_DOWN: move(Y.at + 3); return true;
	case NS_KEY_PAGE_UP: move(Y.at - 6); return true;
	case NS_KEY_PAGE_DOWN: move(Y.at + 6); return true;
	case NS_KEY_CR: choose(Y.at); return true;
	}
	return code < 32 || (code >= 0x7f && code < 0xa0);
}

bool dc_yt_dirty(uint64_t now)
{
	static uint32_t step;
	const uint32_t s = now / 90;
	const bool turns = Y.screen == LIST ? Y.busy : Y.state == OPENING || Y.state == WAITING;

	if (s == step || !(turns || (Y.screen == PLAYER && now < Y.shown_until + 200)))
		return false;
	step = s;
	return true;
}

static void quad(float x, float y, float w, float h, float u, float v, uint32_t argb, float z)
{
	pvr_vertex_t p = { .argb = argb, .z = z };

	for (int i = 0; i < 4; i++) {
		p.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		p.x = x + (i & 1 ? w : 0);
		p.y = y + (i & 2 ? h : 0);
		p.u = i & 1 ? u : 0;
		p.v = i & 2 ? v : 0;
		pvr_prim(&p, sizeof(p));
	}
}

/* instead of the page, inside of PVR_LIST_OP_POLY */
void dc_yt_back(void)
{
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;
	const int film = Y.film;

	pvr_poly_cxt_col(&cxt, PVR_LIST_OP_POLY);
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	quad(0, 0, W, H, 0, 0, Y.screen == PLAYER ? 0xff000000 : BACKGROUND, 1);
	if (Y.screen != PLAYER || film < 0 || Y.w == 0 || Y.h == 0)
		return;
	pvr_poly_cxt_txr(&cxt, PVR_LIST_OP_POLY, PVR_TXRFMT_YUV422 | PVR_TXRFMT_NONTWIDDLED, FILM_W, FILM_H, films[film],
			 PVR_FILTER_BILINEAR);
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	/* as large as possible */
	const float scale = (float)W / Y.w < (float)H / Y.h ? (float)W / Y.w : (float)H / Y.h;
	const float w = Y.w * scale, h = Y.h * scale;
	quad((W - w) / 2, (H - h) / 2, w, h, (Y.w - 0.5f) / FILM_W, (Y.h - 0.5f) / FILM_H, 0xffffffff, 1.1f);
}

/* up to two lines, cut between words */
static void title(float x, float y, const char *s, int max)
{
	char first[128];
	const char *cut = NULL;
	int n = 0;

	if (ui_width(UI_TEXT, s) > max) {
		for (int i = 0; s[i] && i < 127; i++) {
			first[i] = s[i];
			if (s[i] != ' ' || i == 0)
				continue;
			first[i] = 0;
			if (ui_width(UI_TEXT, first) > max)
				break;
			first[i] = ' ';
			cut = s + i + 1;
			n = i;
		}
	}
	if (cut == NULL) {
		ui_text(UI_TEXT, x, y, UI_WHITE, s, max);
		return;
	}
	first[n] = 0;
	ui_text(UI_TEXT, x, y, UI_WHITE, first, max);
	ui_text(UI_TEXT, x, y + 18, UI_WHITE, cut, max);
}

static void draw_list(uint64_t now)
{
	const int first = Y.row * 3, last = clamp(first + ROWS * 3, 0, Y.count);
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;
	int x, y;

	ui_symbol(S_YOUTUBE, MARGIN, 18, UI_WHITE);
	ui_text(UI_BOLD, MARGIN + 46, 24, UI_WHITE, "YouTube", 0);
	ui_area(MARGIN + 150, 18, W - 2 * MARGIN - 150, 36, 10, UI_TILE);
	ui_symbol(S_LENS, MARGIN + 156, 18, UI_GREY);
	ui_text(UI_TEXT, MARGIN + 198, 27, Y.words[0] ? UI_WHITE : UI_GREY, Y.words[0] ? Y.words : T("Search", "Suchen"), 380);

	for (int i = first; i < last; i++) {
		tile(i, &x, &y);
		if (i == Y.at)
			ui_area(x - 5, y - 5, TILE_W + 10, TILE_H + 4, 10, UI_ACCENT);
		ui_plain(x, y, TILE_W, 106, 0xff263340);
		if (i == Y.at)
			ui_plain(x, y + 106, TILE_W, TILE_H - 112, 0xff33291f);
	}
	pvr_poly_cxt_txr(&cxt, PVR_LIST_TR_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, 1024, 512, thumbs, PVR_FILTER_BILINEAR);
	cxt.gen.culling = PVR_CULLING_NONE;
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	for (int i = first; i < last; i++)
		if (Y.thumb[i]) {
			tile(i, &x, &y);
			ui_part_of(x, y, TILE_W, 106, i % 6 * THUMB_W + 0.5f, i / 6 * 96 + 0.5f, THUMB_W - 1, THUMB_H - 1, 1024, 512);
		}
	ui_begin();
	for (int i = first; i < last; i++) {
		const struct yt_video *v = &Y.videos[i];
		const char *length = v->live ? "LIVE" : v->length;
		const int w = ui_width(UI_TEXT, length);
		tile(i, &x, &y);
		ui_plain(x + TILE_W - w - 12, y + 84, w + 8, 19, v->live ? 0xffc01020 : 0xd0000000);
		ui_text(UI_TEXT, x + TILE_W - w - 8, y + 85, UI_WHITE, length, 0);
		title(x + 3, y + 109, v->title, TILE_W - 6);
		ui_text(UI_TEXT, x + 3, y + 146, UI_GREY, v->channel, TILE_W - 6);
		ui_text(UI_TEXT, x + 3, y + 162, UI_GREY, v->info, TILE_W - 6);
	}
	if (Y.busy && Y.count == 0)
		ui_spinner(W / 2 - 12, H / 2 - 12, now);
	else if (Y.message[0])
		ui_centred(UI_TEXT, MARGIN, W - 2 * MARGIN, H / 2 - 10, UI_WHITE, Y.message);
	ui_text(UI_TEXT, MARGIN, H - 26, UI_GREY, T("A Play    X Search    L/R Page    B Back to the browser",
						    "A Abspielen    X Suchen    L/R Blättern    B Zurück zum Browser"), 0);
}

static void draw_time(char *to, int ms)
{
	const int s = ms / 1000;
	if (s >= 3600)
		sprintf(to, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
	else
		sprintf(to, "%d:%02d", s / 60, s % 60);
}

static void draw_player(uint64_t now)
{
	const enum state st = Y.state;
	char a[16], b[16], both[36];

	if (st == REFUSED) {
		ui_symbol(S_YOUTUBE, W / 2 - 18, 150, UI_WHITE);
		ui_centred(UI_BOLD, MARGIN, W - 2 * MARGIN, 200, UI_WHITE, T("This video cannot be played", "Dieses Video geht nicht"));
		ui_centred(UI_TEXT, MARGIN, W - 2 * MARGIN, 232, UI_GREY, Y.message);
		ui_centred(UI_TEXT, MARGIN, W - 2 * MARGIN, 280, UI_GREY, T("B  Back", "B  Zurück"));
		return;
	}
	if (st == OPENING || st == WAITING) {
		ui_area(W / 2 - 22, H / 2 - 22, 44, 44, 12, 0xb0000000);
		ui_spinner(W / 2 - 12, H / 2 - 12, now);
	} else if (st == PAUSED || st == ENDED) {
		ui_area(W / 2 - 30, H / 2 - 30, 60, 60, 12, 0xb0000000);
		ui_symbol(st == ENDED ? S_RELOAD : S_PLAY, W / 2 - 18, H / 2 - 18, UI_WHITE);
	}
	if (st == PLAYING && now >= Y.shown_until && Y.film >= 0)
		return;
	ui_plain(0, H - 96, W, 96, 0xc0101820);
	draw_time(a, Y.pos);
	draw_time(b, Y.length);
	sprintf(both, "%s / %s", a, b);
	const int w = Y.length > 0 ? ui_width(UI_TEXT, both) : 0;
	if (w > 0)
		ui_text(UI_TEXT, W - MARGIN - w, H - 84, UI_WHITE, both, 0);
	ui_text(UI_TEXT, MARGIN, H - 84, UI_WHITE, Y.title, W - 2 * MARGIN - w - 16);
	const float full = W - 2 * MARGIN, length = Y.length > 0 ? Y.length : 1;
	ui_plain(MARGIN, H - 54, full, 6, 0xff4d5a66);
	ui_plain(MARGIN, H - 54, full * clamp(Y.loaded, 0, length) / length, 6, 0xff93a2af);
	ui_plain(MARGIN, H - 54, full * Y.pos / length, 6, UI_ACCENT);
	ui_symbol(S_DISC, MARGIN + full * Y.pos / length - 12, H - 63, UI_ACCENT);
	ui_text(UI_TEXT, MARGIN, H - 34, UI_GREY, T("A Pause    ←→ 10 s    L/R 1 min    B Back",
						    "A Pause    ←→ 10 s    L/R 1 min    B Zurück"), 0);
}

/* above it, inside of PVR_LIST_TR_POLY */
void dc_yt_draw(uint64_t now)
{
	if (Y.screen == PLAYER)
		draw_player(now);
	else
		draw_list(now);
}

bool dc_yt_pointer(void)
{
	return Y.screen == LIST || timer_ms_gettime64() < Y.shown_until;
}
