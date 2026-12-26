/*
 * Ad blocker: what is not loaded costs no time, memory or network.
 * (c) 2026 Pascal Papara, GPL v2.
 *
 * ads.bin holds numbers (FNV-1a) of domains and of starts of addresses, see
 * browser/ads/adblock.py. Pages themselves are never refused, only what they load.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dc_ui.h"

#define BASIS 0x811c9dc5u
#define PRIME 0x01000193u

static uint32_t *numbers, domains, paths;
static int count;

void dc_ads_load(void)
{
	uint32_t head[3];
	FILE *f = fopen("/cd/res/ads.bin", "rb");

	if (f == NULL)
		return;
	setvbuf(f, NULL, _IONBF, 0);
	if (fread(head, 1, sizeof(head), f) == sizeof(head) && memcmp(head, "ADB1", 4) == 0 && head[1] < 100000 &&
	    head[2] < 100000) {
		const size_t size = (head[1] + head[2]) * 4;
		numbers = malloc(size);
		if (numbers != NULL && fread(numbers, 1, size, f) == size) {
			domains = head[1];
			paths = head[2];
		}
	}
	fclose(f);
	printf("[DC] ad blocker: %u domains, %u addresses\n", (unsigned)domains, (unsigned)paths);
}

static bool has(const uint32_t *list, uint32_t n, uint32_t v)
{
	while (n > 1) {                 /* without a branch in the loop that depends on the numbers */
		const uint32_t half = n / 2;
		list += list[half] <= v ? half : 0;
		n -= half;
	}
	return n != 0 && *list == v;
}

/* the host in an address, its end in *end */
static const char *host_of(const char *url, const char **end)
{
	const char *h = strstr(url, "://"), *at;

	if (h == NULL || strncmp(url, "http", 4) != 0)
		return NULL;
	h += 3;
	*end = h + strcspn(h, "/?#");
	at = memchr(h, '@', *end - h);
	return at != NULL ? at + 1 : h;
}

static bool below(const char *host, const char *end, const char *domain, size_t n)
{
	const size_t m = end - host;

	return m >= n && strncasecmp(end - n, domain, n) == 0 && (m == n || end[-(int)n - 1] == '.');
}

/* page: the address of the page that wants to load the other one */
bool dc_ads_refuse(const char *url, const char *page)
{
	const char *end, *page_end = NULL, *from, *port;
	const char *host = host_of(url, &end), *page_host = page != NULL ? host_of(page, &page_end) : NULL;

	if (!dc_settings.ads || domains == 0 || host == NULL)
		return false;
	port = memchr(host, ':', end - host);
	const char *name_end = port != NULL ? port : end;
	if (page_host != NULL && (port = memchr(page_host, ':', page_end - page_host)) != NULL)
		page_end = port;
	for (from = host; from != NULL && from < name_end; ) {
		uint32_t h = BASIS;
		const char *dot = memchr(from, '.', name_end - from);
		if (dot == NULL)
			break;          /* the last part alone is no domain */
		for (const char *p = from; p < name_end; p++)
			h = (h ^ (uint8_t)tolower((uint8_t)*p)) * PRIME;
		/* sites of the advertisers themselves work */
		if (has(numbers, domains, h) && (page_host == NULL || !below(page_host, page_end, from, name_end - from)))
			goto refuse;
		for (const char *p = end; *p != 0 && *p != '#' && p < end + 100; p++) {
			h = (h ^ (uint8_t)*p) * PRIME;
			if (p > end + 1 && has(numbers + domains, paths, h))
				goto refuse;
		}
		from = dot + 1;
	}
	return false;
refuse:
	count++;
	dc_ui_changed();
	if (dc_report)
		printf("[DC] refused %.100s\n", url);
	return true;
}

/* since the page was opened */
int dc_ads_count(bool restart)
{
	const int n = count;

	if (restart)
		count = 0;
	return n;
}
