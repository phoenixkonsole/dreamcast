/*
 * Sounds of pages (<audio>, new Audio()) while the page goes on: MP3, AAC in
 * MP4 and WAV, up to eight at once, mixed in a thread of their own.
 * (c) 2026 Pascal Papara, GPL v2. Decoders: FFmpeg (LGPL 2.1).
 */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#include <kos.h>
#include <dc/sound/stream.h>
#include <libavcodec/avcodec.h>

#include "dc_ui.h"
#include "media.h"

#define VOICES 8
#define RATE 44100
#define STREAM 8192                     /* bytes per channel in the memory of the sound chip */
#define RING 2048                       /* pairs of samples, a power of two */
#define BLOCK 256
#define STACK (64 * 1024)

AVCodecContext *yt_decoder(enum AVCodecID id, const struct yt_track *t);      /* yt_dc.c */

struct voice {
	bool on, loop, ends;
	int number;
	int volume;                     /* 0 - 256 */
	uint8_t *data;
	int length;                     /* milliseconds */
	int rate;
	/* WAV */
	const uint8_t *pcm;
	int channels, bits;
	uint32_t count;                 /* samples of each channel */
	/* the others */
	struct media m;
	AVCodecContext *c;
	AVFrame *frame;
	AVPacket *packet;
	/* what is decoded: from FIRST on, N samples */
	int64_t at;                     /* next sample to play, in 1 / 65536 */
	int64_t first;
	int n;
};

static struct voice voices[VOICES];
static mutex_t lock = MUTEX_INITIALIZER;
static kthread_t *thread;
static volatile bool stop;
static int numbers;
static int16_t ring[RING * 2] __attribute__((aligned(32)));
static volatile uint32_t r_in, r_out;
static int peak, gaps, mix_us, blocks;  /* for the log */

static void *give(snd_stream_hnd_t h, int want, int *got)
{
	static int16_t out[STREAM] __attribute__((aligned(32)));
	int n = want / 4;

	(void)h;
	n = n > STREAM / 2 ? STREAM / 2 : n;
	for (int i = 0; i < n; i++) {
		if (r_out != r_in) {
			memcpy(out + i * 2, ring + r_out % RING * 2, 4);
			r_out++;
		} else {
			out[i * 2] = out[i * 2 + 1] = 0;
			gaps++;
		}
	}
	*got = n * 4;
	return out;
}

static void drop(struct voice *v)
{
	if (v->c != NULL)
		avcodec_free_context(&v->c);
	av_frame_free(&v->frame);
	av_packet_free(&v->packet);
	media_free(&v->m);
	free(v->data);
	memset(v, 0, sizeof(*v));
}

static int clamp16(int v)
{
	return v < -32768 ? -32768 : v > 32767 ? 32767 : v;
}

/* the next samples of a voice; false: the end */
static bool more(struct voice *v)
{
	struct media_sample s;
	int r;

	while ((r = avcodec_receive_frame(v->c, v->frame)) == AVERROR(EAGAIN)) {
		if (media_peek(&v->m, &v->m.a, &s) != 1) {
			if (v->ends)
				return false;
			v->ends = true;
			avcodec_send_packet(v->c, NULL);
			continue;
		}
		v->packet->data = (uint8_t *)media_bytes(&v->m, &s);
		v->packet->size = s.size;
		avcodec_send_packet(v->c, v->packet);
		media_next(&v->m, &v->m.a);
	}
	if (r != 0 || v->frame->format != AV_SAMPLE_FMT_FLTP)
		return false;
	v->first += v->n;
	v->n = v->frame->nb_samples;
	if (v->frame->sample_rate >= 8000 && v->frame->sample_rate <= 96000)
		v->rate = v->frame->sample_rate;
	return true;
}

static void rewind_voice(struct voice *v)
{
	v->at = v->first = 0;
	v->n = 0;
	v->ends = false;
	if (v->c != NULL) {
		avcodec_flush_buffers(v->c);
		media_to(&v->m.a, 0);
	}
}

/* adds N pairs to OUT; false: it is over */
static bool add(struct voice *v, int32_t *out, int n)
{
	const int volume = v->volume;
	bool again = false;

	while (n > 0) {
		const int step = (int)((int64_t)v->rate * 65536 / RATE);
		if (v->pcm != NULL) {
			const int c = v->channels;
			for (; n > 0; n--, out += 2, v->at += step) {
				const uint32_t i = v->at >> 16;
				int a, b;
				if (i >= v->count)
					break;
				if (v->bits == 16) {
					const int16_t *p = (const int16_t *)(const void *)v->pcm + i * c;
					a = p[0];
					b = p[c > 1];
				} else {
					const uint8_t *p = v->pcm + i * c;
					a = (p[0] - 128) << 8;
					b = (p[c > 1] - 128) << 8;
				}
				out[0] += a * volume >> 8;
				out[1] += b * volume >> 8;
			}
		} else {
			const float *l, *r;
			while ((v->at >> 16) >= v->first + v->n)
				if (!more(v))
					goto end;
			l = (const float *)v->frame->data[0];
			r = (const float *)v->frame->data[v->frame->ch_layout.nb_channels > 1];
			const float k = volume * 128.f;
			int64_t at = v->at - (v->first << 16);
			const int64_t stop_at = (int64_t)v->n << 16;
			for (; n > 0 && at < stop_at; n--, out += 2, at += step) {
				out[0] += (int)(l[at >> 16] * k);
				out[1] += (int)(r[at >> 16] * k);
			}
			v->at = at + (v->first << 16);
			continue;
		}
end:
		if (n > 0) {
			if (!v->loop || again)
				return false;
			again = true;           /* an empty one would go on for ever */
			rewind_voice(v);
		}
	}
	return true;
}

static void *run(void *unused)
{
	static int32_t mix[BLOCK * 2];
	snd_stream_hnd_t h;
	uint64_t used = timer_ms_gettime64();
	bool playing = false;

	(void)unused;
	snd_stream_init_ex(2, STREAM);
	h = snd_stream_alloc(give, STREAM);
	while (!stop && h != SND_STREAM_INVALID && timer_ms_gettime64() < used + 3000) {
		mutex_lock(&lock);
		while (r_in - r_out <= RING - BLOCK) {
			bool any = false;
			const uint64_t begun = timer_us_gettime64();
			memset(mix, 0, sizeof(mix));
			for (int i = 0; i < VOICES; i++)
				if (voices[i].on) {
					any = true;
					if (!add(&voices[i], mix, BLOCK))
						drop(&voices[i]);
				}
			if (any)
				used = timer_ms_gettime64();
			for (int i = 0; i < BLOCK; i++) {
				ring[(r_in + i) % RING * 2] = clamp16(mix[i * 2]);
				ring[(r_in + i) % RING * 2 + 1] = clamp16(mix[i * 2 + 1]);
			}
			r_in += BLOCK;
			for (int i = 0; i < BLOCK * 2; i++)
				if (abs(mix[i]) > peak)
					peak = abs(mix[i]);
			mix_us += timer_us_gettime64() - begun;
			blocks++;
		}
		mutex_unlock(&lock);
		if (!playing)
			snd_stream_start(h, RATE, 1);
		playing = true;
		snd_stream_poll(h);
		thd_sleep(8);
	}
	if (h != SND_STREAM_INVALID) {
		snd_stream_stop(h);
		snd_stream_destroy(h);
	}
	snd_stream_shutdown();
	stop = true;
	return NULL;
}

static bool wav(struct voice *v, uint32_t size)
{
	const uint8_t *p = v->data + 12, *end = v->data + size;

	while (end - p >= 8) {
		uint32_t n = p[4] | p[5] << 8 | p[6] << 16 | (uint32_t)p[7] << 24;
		const bool format = memcmp(p, "fmt ", 4) == 0, data = memcmp(p, "data", 4) == 0;
		p += 8;
		if (n > (size_t)(end - p))
			n = end - p;
		if (format && n >= 16) {
			const int kind = p[0] | p[1] << 8;
			v->channels = p[2] | p[3] << 8;
			v->rate = p[4] | p[5] << 8 | p[6] << 16;
			v->bits = p[14] | p[15] << 8;
			if ((kind != 1 && kind != 0xfffe) || v->channels < 1 || v->channels > 8 ||
			    (v->bits != 8 && v->bits != 16) || v->rate < 1000 || v->rate > 192000)
				return false;
		} else if (data && v->bits != 0) {
			v->pcm = p;
			v->count = n / (v->channels * v->bits / 8);
			v->length = (int64_t)v->count * 1000 / v->rate;
			return v->count > 0 && (((uintptr_t)p & 1) == 0 || v->bits == 8);
		}
		p += n + (n & 1);
	}
	return false;
}

/* DATA is copied. FROM: milliseconds. -> its number, or -1: kind not known, -2: no place */
int dc_sound_play(const uint8_t *data, size_t size, int volume, bool loop, int from, int *length)
{
	struct voice v = { .volume = volume, .loop = loop };
	int i, number = -2;

	if (size < 64)
		return -1;
	if ((v.data = memalign(32, size + AV_INPUT_BUFFER_PADDING_SIZE)) == NULL)
		return -2;
	memcpy(v.data, data, size);
	memset(v.data + size, 0, AV_INPUT_BUFFER_PADDING_SIZE);
	if (memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WAVE", 4) == 0) {
		if (!wav(&v, size)) {
			drop(&v);
			return -1;
		}
		v.at = (int64_t)from * v.rate / 1000 << 16;
	} else {
		struct media_track *t = &v.m.a;
		if (!media_open_memory(&v.m, v.data, size) || !t->there) {
			drop(&v);
			return -1;
		}
		v.rate = t->t.scale;
		i = 0;
		while (i + 1 < t->t.count && (int64_t)t->points[i + 1].time * 1000 / t->t.scale <= from)
			i++;
		media_to(t, i);
		v.at = t->points[i].time << 16;
		v.first = t->points[i].time;
		v.length = (int64_t)(t->points[t->t.count - 1].time + t->t.parts[t->t.count - 1].duration) * 1000 / t->t.scale;
		v.c = yt_decoder(t->codec == MEDIA_MP3 ? AV_CODEC_ID_MP3 : AV_CODEC_ID_AAC, &t->t);
		v.frame = av_frame_alloc();
		v.packet = av_packet_alloc();
		if (v.c == NULL || v.frame == NULL || v.packet == NULL) {
			drop(&v);
			return -2;
		}
	}
	*length = v.length;
	mutex_lock(&lock);
	for (i = 0; i < VOICES && voices[i].on; i++)
		;
	if (i < VOICES) {
		number = v.number = ++numbers & 0xffffff;
		v.on = true;
		voices[i] = v;
	}
	mutex_unlock(&lock);
	if (number < 0) {
		drop(&v);
		return -2;
	}
	if (thread != NULL && stop) {           /* it was tired of waiting */
		thd_join(thread, NULL);
		thread = NULL;
	}
	if (thread == NULL) {
		const kthread_attr_t attr = { .stack_size = STACK, .prio = PRIO_DEFAULT - 1, .label = "sound" };
		stop = false;
		r_in = r_out = 0;
		thread = thd_create_ex(&attr, run, NULL);
	}
	return number;
}

/* milliseconds, -1: it is over */
int dc_sound_at(int number)
{
	int at = -1;

	mutex_lock(&lock);
	for (int i = 0; i < VOICES; i++)
		if (voices[i].on && voices[i].number == number)
			at = (int)((voices[i].at >> 16) * 1000 / voices[i].rate);
	mutex_unlock(&lock);
	return at;
}

/* volume < 0: ends it */
void dc_sound_set(int number, int volume, bool loop)
{
	mutex_lock(&lock);
	for (int i = 0; i < VOICES; i++)
		if (voices[i].on && voices[i].number == number) {
			voices[i].volume = volume;
			voices[i].loop = loop;
			if (volume < 0)
				drop(&voices[i]);
		}
	mutex_unlock(&lock);
}

void dc_sound_log(void)
{
	if (blocks > 0)
		printf("[DC] sound: peak %d, %d gaps, %d us for each %d ms\n", peak, gaps, mix_us / blocks, BLOCK * 1000 / RATE);
	peak = gaps = mix_us = blocks = 0;
}

/* all of them; the player needs the sound chip for itself */
void dc_sound_end(void)
{
	if (thread != NULL) {
		stop = true;
		thd_join(thread, NULL);
		thread = NULL;
	}
	for (int i = 0; i < VOICES; i++)
		if (voices[i].on)
			drop(&voices[i]);
}
