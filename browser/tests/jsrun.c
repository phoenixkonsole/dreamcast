/* Runs JavaScript files for tests and measurements, on the PC (qemu-sh4) and the
 * console, see js.sh. (c) 2026 Pascal Papara, GPL v2 */
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "quickjs.h"
#ifdef __DREAMCAST__
#include <kos.h>
KOS_INIT_FLAGS(INIT_DEFAULT);
#else
#include <malloc.h>
#endif

static double now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static JSValue print(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
	for (int i = 0; i < argc; i++) {
		const char *s = JS_ToCString(ctx, argv[i]);
		printf("%s%s", i ? " " : "", s ? s : "?");
		JS_FreeCString(ctx, s);
	}
	putchar('\n');
	return JS_UNDEFINED;
}

static JSValue now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
	return JS_NewFloat64(ctx, now_ms());
}

static char *load(const char *name, size_t *n)
{
	FILE *f = fopen(name, "rb");
	char *s;
	if (f == NULL)
		return NULL;
	fseek(f, 0, SEEK_END);
	*n = ftell(f);
	rewind(f);
	s = malloc(*n + 1);
	*n = fread(s, 1, *n, f);
	s[*n] = 0;
	fclose(f);
	return s;
}

#ifndef NO_JIT
extern int js_jit_on, js_jit_stat[4];
#endif

static int run(int n, char **files)
{
	JSRuntime *rt = JS_NewRuntime();
	JSContext *ctx = JS_NewContext(rt), *job;
	JSMemoryUsage m;
	int bad = 0;

	JS_SetMaxStackSize(rt, 160 * 1024);
#ifndef __DREAMCAST__
	if (getenv("STRIP"))    /* as in the browser */
		JS_SetStripInfo(rt, JS_STRIP_DEBUG);
#endif
	JSValue global = JS_GetGlobalObject(ctx);
	JS_SetPropertyStr(ctx, global, "print", JS_NewCFunction(ctx, print, "print", 1));
	JS_SetPropertyStr(ctx, global, "now", JS_NewCFunction(ctx, now, "now", 0));
	JS_FreeValue(ctx, global);
	JS_ComputeMemoryUsage(rt, &m);
	printf("start %ld bytes\n", (long)m.malloc_size);
	for (int i = 0; i < n; i++) {
		size_t size;
		char *s = load(files[i], &size);
		if (s == NULL) {
			printf("no %s\n", files[i]);
			bad = 1;
			continue;
		}
		JSValue r = JS_Eval(ctx, s, size, files[i], JS_EVAL_TYPE_GLOBAL);
		free(s);
		while (JS_ExecutePendingJob(rt, &job) > 0)
			;
		if (JS_IsException(r)) {
			JSValue e = JS_GetException(ctx), st = JS_GetPropertyStr(ctx, e, "stack");
			print(ctx, JS_UNDEFINED, 1, &e);
			print(ctx, JS_UNDEFINED, 1, &st);
			JS_FreeValue(ctx, e);
			JS_FreeValue(ctx, st);
			bad = 1;
		}
		JS_FreeValue(ctx, r);
	}
	JS_ComputeMemoryUsage(rt, &m);
	printf("end %ld bytes\n", (long)m.malloc_size);
#ifndef NO_JIT
	fprintf(stderr, "jit: %d functions, %d bytes, %d misses, %d failed\n", js_jit_stat[0], js_jit_stat[1],
		js_jit_stat[2], js_jit_stat[3]);
#endif
	JS_FreeContext(ctx);
	JS_FreeRuntime(rt);
	return bad;
}

#ifdef __DREAMCAST__
static void *thread(void *p)
{
	static char *files[] = { "/cd/bench.js" };
	run(1, files);
	printf("bench end\n");
	return NULL;
}
int main(void)
{
#ifdef __linux__
	prctl(PR_SET_UNALIGN, PR_UNALIGN_SIGBUS, 0, 0, 0);    /* as the real SH-4 */
#endif
	kthread_attr_t a = { .stack_size = 256 * 1024, .prio = PRIO_DEFAULT, .label = "js" };
	thd_join(thd_create_ex(&a, thread, NULL), NULL);
	for (;;)
		thd_sleep(1000);
}
#else
int main(int argc, char **argv)
{
	js_jit_on = getenv("NOJIT") == NULL;
	setvbuf(stdout, NULL, _IOLBF, 0);
	return run(argc - 1, argv + 1);
}
#endif
