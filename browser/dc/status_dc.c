/*
 * The page /ram/status.html: network of the console and, if asked for, whether
 * YouTube hands out videos on this connection. (c) 2026 Pascal Papara, GPL v2.
 *
 * The interface of YouTube is not official. The check only looks whether it
 * answers, it does not try to get around a refusal.
 * On a PC: browser/tests/status.sh
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include <curl/curl.h>

#ifndef STATUS_CA
#define STATUS_CA "/cd/res/ca.pem"
#endif
#define API "https://www.youtube.com/youtubei/v1/"
#define MAX_ANSWER (3 * 1024 * 1024)
#define SAMPLE (256 * 1024)             /* bytes of the video to measure the speed */

static bool german;
#define T(en, de) (german ? (de) : (en))

struct answer {
	char *data;                     /* NULL: only look for WORD */
	size_t len, room, total;
	bool keep;
	int hits, at;
};

static const char WORD[] = "\"videoRenderer\"";

static size_t on_data(char *p, size_t size, size_t n, void *ud)
{
	struct answer *a = ud;
	n *= size;
	a->total += n;
	if (!a->keep) {                 /* WORD can be split between two calls, its first letter comes twice */
		for (size_t i = 0; i < n; i++) {
			a->at = p[i] == WORD[a->at] ? a->at + 1 : p[i] == WORD[0] ? 1 : 0;
			if (WORD[a->at] == 0) {
				a->hits++;
				a->at = 0;
			}
		}
		return n;
	}
	if (a->len + n + 1 > a->room) {
		size_t room = a->len + n + 64 * 1024;
		char *d = room > MAX_ANSWER ? NULL : realloc(a->data, room);
		if (d == NULL)
			return 0;       /* curl stops with a write error */
		a->data = d;
		a->room = room;
	}
	memcpy(a->data + a->len, p, n);
	a->len += n;
	a->data[a->len] = 0;
	return n;
}

static double seconds(void)
{
	struct timeval t;
	gettimeofday(&t, NULL);
	return t.tv_sec + t.tv_usec / 1e6;
}

static void put_text(FILE *f, const char *s, size_t n)
{
	for (; n > 0 && *s; s++, n--) {
		if (*s == '<')
			fputs("&lt;", f);
		else if (*s == '&')
			fputs("&amp;", f);
		else
			fputc(*s, f);
	}
}

/* true with an answer 2xx; error gets a text otherwise */
static bool fetch(const char *url, const char *post, const char *range, struct answer *a, double *time, char *error)
{
	CURL *c = curl_easy_init();
	struct curl_slist *head = NULL;
	char detail[CURL_ERROR_SIZE] = "";
	long code = 0;
	CURLcode r;

	if (c == NULL) {
		strcpy(error, "curl");
		return false;
	}
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_CAINFO, STATUS_CA);
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
	curl_easy_setopt(c, CURLOPT_ERRORBUFFER, detail);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, a);
	if (range != NULL)
		curl_easy_setopt(c, CURLOPT_RANGE, range);
	if (post != NULL) {
		head = curl_slist_append(head, "Content-Type: application/json");
		curl_easy_setopt(c, CURLOPT_HTTPHEADER, head);
		curl_easy_setopt(c, CURLOPT_POSTFIELDS, post);
	}
	*time = seconds();
	r = curl_easy_perform(c);
	*time = seconds() - *time;
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
	if (r != CURLE_OK)
		snprintf(error, CURL_ERROR_SIZE, "%s", detail[0] ? detail : curl_easy_strerror(r));
	else if (code < 200 || code > 299)
		snprintf(error, CURL_ERROR_SIZE, "HTTP %ld", code);
	curl_slist_free_all(head);
	curl_easy_cleanup(c);
	return r == CURLE_OK && code >= 200 && code <= 299;
}

static void row(FILE *f, bool ok, const char *name)
{
	fprintf(f, "<tr><td style=\"background:%s\">%s</td><td><b>%s</b></td><td>", ok ? "#ada" : "#eaa",
		ok ? "OK" : T("no", "nein"), name);
}

/* the string after key, up to the closing quote; NULL if there is none before end */
static const char *value(const char *s, const char *end, const char *key, size_t *len)
{
	const char *p = strstr(s, key), *q;
	if (p == NULL || (end != NULL && p >= end))
		return NULL;
	p += strlen(key);
	for (q = p; *q != 0 && *q != '"'; q++)
		if (*q == '\\' && q[1] != 0)
			q++;
	*len = q - p;
	return p;
}

/* the addresses in the answer have \u0026 for & and \/ for / */
static char *address(const char *s, size_t len)
{
	char *out = malloc(len + 1), *o = out;
	if (out == NULL)
		return NULL;
	while (len > 0) {
		if (len >= 6 && memcmp(s, "\\u", 2) == 0) {
			char hex[5] = { s[2], s[3], s[4], s[5], 0 };
			*o++ = (char)strtol(hex, NULL, 16);
			s += 6;
			len -= 6;
			continue;
		}
		if (*s == '\\' && len > 1) {
			s++;
			len--;
		}
		*o++ = *s++;
		len--;
	}
	*o = 0;
	return out;
}

static void youtube(FILE *f, void (*tell)(const char *))
{
	static const int wanted[] = { 160, 17, 18, 133 };       /* 144p H.264, 144p 3GP, 360p, 240p */
	char error[CURL_ERROR_SIZE] = "", *url = NULL;
	struct answer a = { .keep = false };
	double time;
	int itag = 0;
	bool ok;

	fprintf(f, "<h2>YouTube</h2><table border=\"1\" cellpadding=\"6\">");
	tell(T("YouTube: search ...", "YouTube: Suche ..."));
	ok = fetch(API "search?prettyPrint=false", "{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":"
		   "\"2.20261201.00.00\",\"hl\":\"en\"}},\"query\":\"sega dreamcast\"}", NULL, &a, &time, error);
	row(f, ok && a.hits > 0, T("Search", "Suche"));
	if (ok)
		fprintf(f, T("%d videos found, %u KB in %.1f s", "%d Videos gefunden, %u KB in %.1f s"), a.hits,
			(unsigned)(a.total / 1024), time);
	else
		put_text(f, error, sizeof(error));
	printf("[DC] youtube search %d %s\n", a.hits, error);
	fprintf(f, "</td></tr>");

	tell(T("YouTube: address of a video ...", "YouTube: Adresse eines Videos ..."));
	memset(&a, 0, sizeof(a));
	a.keep = true;
	error[0] = 0;
	ok = fetch(API "player?prettyPrint=false", "{\"context\":{\"client\":{\"clientName\":\"ANDROID_VR\",\"clientVersion\":"
		   "\"1.65.10\",\"deviceMake\":\"Oculus\",\"deviceModel\":\"Quest 3\",\"androidSdkVersion\":32,\"osName\":"
		   "\"Android\",\"osVersion\":\"12L\",\"hl\":\"en\"}},\"videoId\":\"jNQXAC9IVRw\"}", NULL, &a, &time, error);
	if (ok && a.data != NULL) {
		size_t len, slen = 0, rlen = 0;
		const char *play = strstr(a.data, "\"playabilityStatus\":{"), *s = NULL, *why = NULL;
		if (play != NULL) {
			s = value(play, NULL, "\"status\":\"", &slen);
			why = value(play, play + 600, "\"reason\":\"", &rlen);
		}
		ok = s != NULL && slen == 2 && memcmp(s, "OK", 2) == 0;
		for (unsigned w = 0; ok && w < sizeof(wanted) / sizeof(*wanted) && url == NULL; w++) {
			char key[24];
			snprintf(key, sizeof(key), "\"itag\":%d,", wanted[w]);
			const char *p = strstr(a.data, key);
			if (p == NULL)
				continue;
			const char *next = strstr(p + 1, "\"itag\":");
			const char *u = value(p, next, "\"url\":\"", &len);
			if (u != NULL) {
				url = address(u, len);
				itag = wanted[w];
			}
		}
		row(f, url != NULL, T("Address", "Adresse"));
		if (s != NULL)
			put_text(f, s, slen);
		if (why != NULL) {
			fprintf(f, ": ");
			put_text(f, why, rlen);
		}
		if (ok && url == NULL)
			fprintf(f, ", %s", T("but no small format with an address", "aber kein kleines Format mit Adresse"));
		fprintf(f, "<br>%s:", T("Formats", "Formate"));
		int n = 0;
		for (const char *p = a.data; (p = strstr(p, "\"itag\":")) != NULL; n++) {
			p += 7;
			if (n < 40)
				fprintf(f, " %d", atoi(p));
		}
		if (n == 0)
			fprintf(f, " %s", T("none", "keine"));
		printf("[DC] youtube player %.*s, %d formats, chosen %d\n", (int)slen, s ? s : "", n, itag);
	} else {
		row(f, false, T("Address", "Adresse"));
		put_text(f, error, sizeof(error));
		printf("[DC] youtube player: %s\n", error);
	}
	fprintf(f, "</td></tr>");
	free(a.data);

	if (url != NULL) {
		char range[32];
		tell(T("YouTube: loading a part of the video ...", "YouTube: Teil des Videos laden ..."));
		memset(&a, 0, sizeof(a));
		error[0] = 0;
		snprintf(range, sizeof(range), "0-%d", SAMPLE - 1);
		ok = fetch(url, NULL, range, &a, &time, error);
		row(f, ok, "Video");
		if (ok)
			fprintf(f, T("format %d, %u KB in %.1f s = %.0f KB/s. 144p with sound needs about 30 KB/s.",
				     "Format %d, %u KB in %.1f s = %.0f KB/s. 144p mit Ton braucht etwa 30 KB/s."), itag,
				(unsigned)(a.total / 1024), time, a.total / 1024.0 / (time > 0 ? time : 1));
		else
			put_text(f, error, sizeof(error));
		fprintf(f, "</td></tr>");
		printf("[DC] youtube video %u bytes in %.1f s %s\n", (unsigned)a.total, time, error);
		free(url);
	}
	fprintf(f, "</table>");
}

/* Returns the page, from malloc. network: rows of a table in HTML. tell: shows what is going on */
char *dc_status(size_t *size, const char *network, bool online, bool check, bool de, void (*tell)(const char *))
{
	char *page = NULL;
	FILE *f = open_memstream(&page, size);

	german = de;
	if (f == NULL)
		return NULL;
	fprintf(f, "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Status</title></head><body><h1>%s</h1>"
		"<table border=\"1\" cellpadding=\"6\">%s</table>", T("Network status", "Netzwerkstatus"), network);
	if (check && online && curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK) {
		youtube(f, tell);
		curl_global_cleanup();
	} else
		fprintf(f, "<p>%s</p>", check ? T("YouTube was not checked: no network.", "YouTube nicht geprüft: kein Netzwerk.") :
			T("To check YouTube: restart the console and hold Y on the joypad.",
			  "YouTube prüfen: Konsole neu starten und dabei Y auf dem Joypad halten."));
	fprintf(f, "<p><a href=\"file:///cd/res/start.html\">%s</a></p></body></html>", T("Start page", "Startseite"));
	return fclose(f) == 0 ? page : NULL;
}
