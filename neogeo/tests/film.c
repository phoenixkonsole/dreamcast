/* For film.sh: loaded before Flycast, it takes each picture when it is finished and everything the sound card would get. The time of the
 * pictures is counted by the sound that has been made, so the film is smooth however slow this computer is, and shows each fault of the console.
 * FILM_V: the pictures as they are, FILM_A: the sound, FILM_END: seconds, then it stops.
 * (c) 2026 Pascal Papara. GPL v2 or later. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define W 640
#define H 480
static FILE *v, *a, *l; static volatile long samples; static long shown; static double last; static unsigned char now[W * H * 4], old[W * H * 4];
#define OK(name) int name() { return 0; }
int snd_pcm_open(void **h) { *h = (void *)&samples; if (!a) a = fopen(getenv("FILM_A"), "wb"); return 0; }
int snd_pcm_hw_params_malloc(void **p) { *p = calloc(1, 4096); return 0; }
void snd_pcm_hw_params_free(void *p) { free(p); }
unsigned long snd_pcm_hw_params_sizeof(void) { return 4096; }
OK(snd_pcm_close) OK(snd_pcm_drop) OK(snd_pcm_hw_params) OK(snd_pcm_hw_params_any) OK(snd_pcm_hw_params_set_access) OK(snd_pcm_hw_params_set_buffer_size_near) OK(snd_pcm_hw_params_set_channels) OK(snd_pcm_hw_params_set_format)
OK(snd_pcm_hw_params_set_period_size_near) OK(snd_pcm_hw_params_set_rate) OK(snd_pcm_nonblock) OK(snd_pcm_prepare) OK(snd_pcm_recover)
long snd_pcm_readi() { return 0; }
long snd_pcm_writei(void *h, const void *d, unsigned long k) { if (a) fwrite(d, 4, k, a); samples += k; return k; }
void SDL_GL_SwapWindow(void *w) {
	static void (*swap)(void *), (*read)(int, int, int, int, unsigned, unsigned, void *), (*bind)(unsigned, unsigned);
	if (!swap) {
		swap = dlsym(RTLD_NEXT, "SDL_GL_SwapWindow"); void *(*find)(const char *) = dlsym(RTLD_NEXT, "SDL_GL_GetProcAddress"); read = find("glReadPixels"); bind = find("glBindFramebuffer");
		v = fopen(getenv("FILM_V"), "wb"); l = fopen(getenv("FILM_L") ?: "/dev/null", "w");
	}
	double at = samples / 44100. * 59.826;             /* in pictures, so many the console makes a second; the sound comes in pieces of most of a picture */
	bind(0x8CA8, 0); read(0, 0, W, H, 0x1908, 0x1401, now);
	while (shown + 1.6 < at) { fwrite(old, 1, sizeof old, v); shown++; fprintf(l, "again %ld\n", shown); }
	if (shown < at + 1.6) { fwrite(now, 1, sizeof now, v); shown++; } else fprintf(l, "left out %ld\n", shown);
	memcpy(old, now, sizeof old); swap(w);
	if (samples > atof(getenv("FILM_END")) * 44100) { fclose(v); fclose(l); fclose(a); _exit(0); }
}
