#!/usr/bin/env bash
# The check of YouTube (browser/dc/status_dc.c) on this computer. CC="gcc -m32" for 32 bits:
#   browser/tests/status.sh PAGE.html
# FAKE=yes: with made up answers and without a network, the case that videos are handed out.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
cat >"$tmp/main.c" <<'C'
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
char *dc_status(size_t *, const char *, bool, bool, bool, void (*)(const char *));
static void tell(const char *s) { puts(s); }
int main(int argc, char **argv) 
{
	size_t n;
	char *page = dc_status(&n, "<tr><td>PC</td></tr>", true, true, true, tell);
	FILE *f = argc == 2 ? fopen(argv[1], "w") : NULL;
	bool ok = page && f && fwrite(page, 1, n, f) == n && fclose(f) == 0;
	free(page);
	return !ok;
}
C
cat >"$tmp/fake.c" <<'C'
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <curl/curl.h>
#undef curl_easy_setopt
#undef curl_easy_getinfo
static const char *url, *range;
static void *data;
static curl_write_callback put;
CURL *curl_easy_init(void) { url = range = NULL; return &url; }
CURLcode curl_easy_setopt(CURL *c, CURLoption o, ...)
{
	va_list v;
	(void)c;
	va_start(v, o);
	if (o == CURLOPT_URL) url = va_arg(v, const char *);
	if (o == CURLOPT_RANGE) range = va_arg(v, const char *);
	if (o == CURLOPT_WRITEDATA) data = va_arg(v, void *);
	if (o == CURLOPT_WRITEFUNCTION) put = va_arg(v, curl_write_callback);
	va_end(v);
	return CURLE_OK;
}
CURLcode curl_easy_perform(CURL *c)
{
	const char *s = strstr(url, "/search") ? "\"\"videoRenderer\":{},\"videoRendererX\",\"videoRenderer\"" :
		"{\"playabilityStatus\":{\"status\":\"OK\"},\"formats\":[{\"itag\":18,\"url\":\"https:\\/\\/a.b\\/18\"}],"
		"\"adaptiveFormats\":[{\"itag\":160,\"mimeType\":\"video\"},{\"itag\":133,\"url\":\"https://a.b/x?a=1\\u0026b=2\"}]}";
	(void)c;
	if (range != NULL) {
		static char part[1000];
		printf("video %s, bytes %s\n", url, range);
		for (int i = 0; i < 256; i++) put(part, 1, sizeof(part), data);
		return CURLE_OK;
	}
	for (; *s; s++) put((char *)s, 1, 1, data);
	return CURLE_OK;
}
CURLcode curl_easy_getinfo(CURL *c, CURLINFO i, ...)
{
	va_list v;
	(void)c;
	va_start(v, i);
	*va_arg(v, long *) = range ? 206 : 200;
	va_end(v);
	return CURLE_OK;
}
void curl_easy_cleanup(CURL *c) { (void)c; }
CURLcode curl_global_init(long f) { (void)f; return CURLE_OK; }
void curl_global_cleanup(void) {}
C
${CC:-gcc} -Wall -Wextra -fsanitize=address,undefined -g \
    -DSTATUS_CA="\"${CURL_CA_BUNDLE:-/etc/ssl/certs/ca-certificates.crt}\"" -iquote "$here/../dc/include" "$here/../dc/status_dc.c" "$here/../dc/yt_net.c" "$tmp/main.c" ${FAKE:+"$tmp/fake.c"} -lcurl -o "$tmp/status"
"$tmp/status" "$1"
if [ -n "${FAKE:-}" ]; then     # 160 has no address, 18 comes before 133
    grep -q '2 Videos gefunden' "$1" && grep -q 'Formate: 18 160 133' "$1" && grep -q 'Format 18, 250 KB' "$1" && echo "status: ok"
fi
