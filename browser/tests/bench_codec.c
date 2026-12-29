/*
 * How fast does the SH-4 decode video and sound with FFmpeg?
 * (c) 2026 Pascal Papara, GPL v2.
 *
 * Input files are linked in with bin2o (v144, v240: raw H.264, aac: ADTS).
 * Flycast counts instructions but no cache misses: a real console is slower.
 */
#include <kos.h>
#include <libavcodec/avcodec.h>

extern uint8_t v144[], v144_end[], v240[], v240_end[], aac[], aac_end[];

/* film grain of AV1, left out of the library but still mentioned in it */
void ff_aom_uninit_film_grain_params(void *s)
{
	(void)s;
}

static void run(const char *name, enum AVCodecID id, const uint8_t *data, int size, float media_fps, int skip)
{
	const AVCodec *codec = avcodec_find_decoder(id);
	AVCodecContext *c = avcodec_alloc_context3(codec);
	AVCodecParserContext *p = av_parser_init(id);
	AVPacket *pkt = av_packet_alloc();
	AVFrame *f = av_frame_alloc();
	uint64_t total = 0, worst = 0, t;
	int frames = 0, samples = 0, rate = 0, w = 0, h = 0;
	unsigned sum = 0;

	c->thread_count = 1;
	if (skip) {
		c->skip_loop_filter = AVDISCARD_ALL;
		c->flags2 |= AV_CODEC_FLAG2_FAST;
	}
	if (avcodec_open2(c, codec, NULL) < 0) {
		printf("[BENCH] %s: cannot open\n", name);
		return;
	}
	for (int flush = 0; flush < 2;) {
		if (size > 0 || !flush) {
			int n = av_parser_parse2(p, c, &pkt->data, &pkt->size, data, size, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
			data += n;
			size -= n;
			if (size <= 0 && n == 0)
				flush = 1;
			if (pkt->size == 0 && !flush)
				continue;
		} else
			flush = 2;
		t = timer_us_gettime64();
		avcodec_send_packet(c, pkt->size ? pkt : NULL);
		while (avcodec_receive_frame(c, f) == 0) {
			frames++;
			w = f->width;
			h = f->height;
			samples += f->nb_samples;
			rate = f->sample_rate;
			sum = sum * 31 + f->data[0][f->linesize[0] ? 100 : 0];
		}
		t = timer_us_gettime64() - t;
		total += t;
		if (t > worst)
			worst = t;
	}
	if (id == AV_CODEC_ID_H264)
		printf("[BENCH] %s%s: %dx%d, %d frames, %.1f fps, mean %.1f ms, worst %.1f ms, %.0f %% of the CPU at %.0f fps\n",
		       name, skip ? " fast" : "", w, h, frames, frames * 1e6 / total, total / 1000.0 / frames, worst / 1000.0,
		       total / 1e4 / (frames / media_fps), media_fps);
	else
		printf("[BENCH] %s: %d Hz, %.1f s of sound, %.0f %% of the CPU (%u)\n", name, rate,
		       (double)samples / rate, total / 1e4 / ((double)samples / rate), sum);
	av_frame_free(&f);
	av_packet_free(&pkt);
	av_parser_close(p);
	avcodec_free_context(&c);
}

int main(void)
{
	run("144p", AV_CODEC_ID_H264, v144, v144_end - v144, 30, 0);
	run("144p", AV_CODEC_ID_H264, v144, v144_end - v144, 30, 1);
	run("aac", AV_CODEC_ID_AAC, aac, aac_end - aac, 0, 0);
	run("240p", AV_CODEC_ID_H264, v240, v240_end - v240, 30, 0);
	run("240p", AV_CODEC_ID_H264, v240, v240_end - v240, 30, 1);
	struct mallinfo m = mallinfo();
	printf("[BENCH] done, top of the heap %d\n", (int)m.arena);
	return 0;
}
