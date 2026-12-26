/* Writes a script as byte code of QuickJS for ns_js.c: compile IN OUT NAME (on the PC)
 * (c) 2026 Pascal Papara, GPL v2 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "quickjs.h"

int main(int argc, char **argv)
{
	FILE *f = argc == 4 ? fopen(argv[1], "rb") : NULL;
	char *s;
	size_t n, i;
	uint8_t *b;
	JSRuntime *rt = JS_NewRuntime();
	JSContext *ctx = JS_NewContext(rt);
	JSValue v;

	if (f == NULL)
		return 1;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	rewind(f);
	s = malloc(n + 1);
	n = fread(s, 1, n, f);
	s[n] = 0;
	fclose(f);
	JS_SetStripInfo(rt, getenv("KEEP_DEBUG") != NULL ? JS_STRIP_SOURCE : JS_STRIP_DEBUG);
	v = JS_Eval(ctx, s, n, argv[1], JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
	if (JS_IsException(v)) {
		JSValue e = JS_GetException(ctx);
		fprintf(stderr, "%s\n", JS_ToCString(ctx, e));
		fprintf(stderr, "%s\n", JS_ToCString(ctx, JS_GetPropertyStr(ctx, e, "stack")));
		return 1;
	}
	b = JS_WriteObject(ctx, &n, v, JS_WRITE_OBJ_BYTECODE);
	f = fopen(argv[2], "w");
	if (b == NULL || f == NULL)
		return 1;
	fprintf(f, "static const uint8_t %s[%u] = {", argv[3], (unsigned)n);
	for (i = 0; i < n; i++)
		fprintf(f, "%s%u,", i % 24 ? "" : "\n", b[i]);
	fprintf(f, "\n};\n");
	return fclose(f) != 0;
}
