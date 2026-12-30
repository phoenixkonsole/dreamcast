// Tests only: a sound card that writes what Flycast plays to $SNDOUT, and the time of day at every 1/10 s to $SNDOUT.idx
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static FILE *f, *x; static long n, next;
#define OK(name) int name() { return 0; }
int snd_pcm_open(void **h) { *h = (void *)&n; if (!f) { f = fopen(getenv("SNDOUT") ?: "/dev/null", "wb"); char b[999]; snprintf(b, 999, "%s.idx", getenv("SNDOUT") ?: "/dev/null"); x = fopen(b, "w"); } return 0; }
int snd_pcm_hw_params_malloc(void **p) { *p = calloc(1, 4096); return 0; }
void snd_pcm_hw_params_free(void *p) { free(p); }
unsigned long snd_pcm_hw_params_sizeof(void) { return 4096; }
OK(snd_pcm_close) OK(snd_pcm_drop) OK(snd_pcm_hw_params) OK(snd_pcm_hw_params_any) OK(snd_pcm_hw_params_set_access) OK(snd_pcm_hw_params_set_buffer_size_near) OK(snd_pcm_hw_params_set_channels) OK(snd_pcm_hw_params_set_format) OK(snd_pcm_hw_params_set_period_size_near) OK(snd_pcm_hw_params_set_rate) OK(snd_pcm_nonblock) OK(snd_pcm_prepare) OK(snd_pcm_recover)
long snd_pcm_readi() { return 0; }
long snd_pcm_writei(void *h, const void *d, unsigned long k) {
	if (f) { fwrite(d, 4, k, f); n += k; if (n >= next) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); fprintf(x, "%ld.%09ld %ld\n", (long)t.tv_sec, t.tv_nsec, n); fflush(x); fflush(f); next += 4410; } }
	return k;
}
