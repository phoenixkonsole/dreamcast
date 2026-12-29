/*
 * What stays on the first memory card: settings, bookmarks and cookies.
 * (c) 2026 Pascal Papara, GPL v2.
 *
 * Bookmarks and cookies are packed. A card has 100 KB for all games and wears
 * out from writing: cookies are written only when a login or something like it
 * changed, never more often than every 20 seconds, and at most 12 KB of them.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <kos.h>
#include <dc/fs_vmu.h>
#include <dc/maple/vmu.h>
#include <zlib.h>

#include "netsurf/cookie_db.h"
#include "content/urldb.h"
#include "dc_ui.h"

extern bool dc_report;          /* main_dc.c */

/* ------------------------------------------------------------ memory card */

static bool card(char *path, const char *name)
{
	maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_MEMCARD);

	if (dev != NULL)
		sprintf(path, "/vmu/%c%d/%s", 'a' + dev->port, dev->unit, name);
	return dev != NULL;
}

int dc_card_read(const char *name, void *data, size_t size)
{
	char path[32];
	file_t f;
	int n;

	if (!card(path, name) || (f = fs_open(path, O_RDONLY)) == FILEHND_INVALID)
		return -1;
	n = fs_read(f, data, size);
	fs_close(f);
	return n;
}

bool dc_card_write(const char *name, const char *what, const void *data, size_t size)
{
	static uint8_t icon[512];
	char path[32];
	vmu_pkg_t p = { .icon_cnt = 1, .icon_data = icon, .icon_pal = { 0, 0xfe50, 0xffff } };
	file_t f;

	if (!card(path, name))
		return false;
	/* a globe */
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 32; x++) {
			const int dx = x * 2 - 31, dy = y * 2 - 31, r = dx * dx + dy * dy, e = dx * dx * 5 + dy * dy;
			const int c = r > 841 ? 0 : y == 8 || y == 15 || y == 16 || y == 23 || x == 15 || x == 16 ||
				(e > 700 && e < 880) ? 2 : 1;
			icon[y * 16 + x / 2] = x & 1 ? icon[y * 16 + x / 2] | c : c << 4;
		}
	strcpy(p.desc_short, "Browser");
	snprintf(p.desc_long, sizeof(p.desc_long), "Dreamcast Browser %s", what);
	strcpy(p.app_id, "DCBROWSER");
	f = fs_open(path, O_WRONLY | O_CREAT | O_TRUNC);
	if (f == FILEHND_INVALID)
		return false;
	fs_vmu_set_header(f, &p);
	const bool all = fs_write(f, data, size) == (ssize_t)size;
	const bool ok = fs_close(f) == 0 && all;
	printf("[DC] card %s: %u bytes, %s\n", name, (unsigned)size, ok ? "saved" : "FAILED");
	return ok;
}

static void card_remove(const char *name)
{
	char path[32];

	if (card(path, name))
		fs_unlink(path);
}

struct packed { char magic[4]; uint32_t size, length; uint8_t data[]; };

/* small tables: the usual ones of zlib take 256 KB */
static struct packed *pack(const char *text, size_t size)
{
	z_stream z = { 0 };
	const size_t room = size + size / 100 + 64;
	struct packed *p = malloc(sizeof(*p) + room);

	if (p == NULL || deflateInit2(&z, 9, Z_DEFLATED, 12, 5, Z_DEFAULT_STRATEGY) != Z_OK) {
		free(p);
		return NULL;
	}
	z.next_in = (Bytef *)text;
	z.avail_in = size;
	z.next_out = p->data;
	z.avail_out = room;
	const bool ok = deflate(&z, Z_FINISH) == Z_STREAM_END;
	memcpy(p->magic, "DCZ1", 4);
	p->size = size;
	p->length = z.total_out;
	deflateEnd(&z);
	if (!ok) {
		free(p);
		return NULL;
	}
	return p;
}

#define LARGEST (12 * 1024)

/* the text with a 0 at the end, or NULL */
static char *load_packed(const char *name, size_t *size)
{
	struct packed *p = malloc(sizeof(*p) + LARGEST);
	char *text = NULL;
	uLongf n;

	if (p == NULL)
		return NULL;
	const int got = dc_card_read(name, p, sizeof(*p) + LARGEST);
	if (got > (int)sizeof(*p) && memcmp(p->magic, "DCZ1", 4) == 0 && p->length <= got - sizeof(*p) &&
	    p->size < 256 * 1024 && (text = malloc(p->size + 1)) != NULL) {
		n = p->size;
		if (uncompress((Bytef *)text, &n, p->data, p->length) != Z_OK || n != p->size) {
			printf("[DC] card %s is damaged\n", name);
			free(text);
			text = NULL;
		} else {
			text[n] = 0;
			*size = n;
		}
	}
	free(p);
	return text;
}

/* -------------------------------------------------------------- bookmarks */

#define MARKS_FILE "DCBOOKMARKS"
static mutex_t lock = MUTEX_INITIALIZER;        /* both threads use them */
static struct { char *url, *title; } marks[DC_MARKS];
static int count;

int dc_marks(void) { return count; }

static int find(const char *url)
{
	for (int i = 0; i < count; i++)
		if (strcmp(marks[i].url, url) == 0)
			return i;
	return -1;
}

int dc_mark_find(const char *url)
{
	mutex_lock(&lock);
	const int i = find(url);
	mutex_unlock(&lock);
	return i;
}

bool dc_mark_get(int i, char *title, size_t title_size, char *url, size_t url_size)
{
	mutex_lock(&lock);
	const bool ok = i >= 0 && i < count;
	if (ok) {
		snprintf(title, title_size, "%s", marks[i].title);
		snprintf(url, url_size, "%s", marks[i].url);
	}
	mutex_unlock(&lock);
	return ok;
}

/* the newest one is the first */
bool dc_mark_add(const char *url, const char *title)
{
	char *u = strdup(url), *t = strndup(title[0] ? title : url, 80);
	bool ok = false;

	mutex_lock(&lock);
	if (u != NULL && t != NULL && count < DC_MARKS && strlen(u) < DC_MARK_URL && find(u) < 0) {
		int n = strlen(t);
		while (n > 0 && ((uint8_t)t[n - 1] & 0xc0) == 0x80 && strlen(t) == 80)  /* no half letter at the end */
			t[--n] = 0;
		for (char *c = t; *c; c++)
			if ((uint8_t)*c < ' ')
				*c = ' ';
		memmove(marks + 1, marks, count++ * sizeof(*marks));
		marks[0].url = u;
		marks[0].title = t;
		ok = true;
	}
	mutex_unlock(&lock);
	if (!ok) {
		free(u);
		free(t);
	}
	return ok;
}

void dc_mark_remove(int i)
{
	mutex_lock(&lock);
	if (i >= 0 && i < count) {
		free(marks[i].url);
		free(marks[i].title);
		memmove(marks + i, marks + i + 1, (--count - i) * sizeof(*marks));
	}
	mutex_unlock(&lock);
}

bool dc_marks_save(void)
{
	size_t size = 0, at = 0;
	char *text;
	bool ok = false;

	mutex_lock(&lock);
	for (int i = 0; i < count; i++)
		size += strlen(marks[i].url) + strlen(marks[i].title) + 2;
	text = malloc(size + 1);
	for (int i = 0; text != NULL && i < count; i++)
		at += sprintf(text + at, "%s\t%s\n", marks[i].url, marks[i].title);
	mutex_unlock(&lock);
	if (text == NULL)
		return false;
	if (size == 0) {
		card_remove(MARKS_FILE);
		ok = true;
	} else {
		struct packed *p = pack(text, size);
		ok = p != NULL && p->length <= LARGEST && dc_card_write(MARKS_FILE, "bookmarks", p, sizeof(*p) + p->length);
		free(p);
	}
	free(text);
	return ok;
}

static void marks_load(void)
{
	size_t size;
	char *text = load_packed(MARKS_FILE, &size), *line = text, *end, *tab;

	while (line != NULL && count < DC_MARKS && (end = strchr(line, '\n')) != NULL) {
		*end = 0;
		if ((tab = strchr(line, '\t')) != NULL) {
			*tab = 0;
			marks[count].url = strdup(line);
			marks[count].title = strdup(tab + 1);
			if (marks[count].url == NULL || marks[count].title == NULL)
				break;
			count++;
		}
		line = end + 1;
	}
	free(text);
	printf("[DC] %d bookmarks\n", count);
}

/* ---------------------------------------------------------------- cookies */

#define COOKIE_FILE "DCCOOKIES"
#define COOKIE_RAM "/ram/cookies"       /* see cookie_file in Choices */
#define COOKIE_TEXT (48 * 1024)

static uint64_t due, written;
static uint32_t saved_sum;

static char *read_all(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	char *text = NULL;
	size_t room = 0, n = 0;

	if (f == NULL)
		return NULL;
	for (;;) {
		if (n + 4096 > room) {
			char *more = realloc(text, (room += 16384) + 1);
			if (more == NULL)
				break;
			text = more;
		}
		const size_t got = fread(text + n, 1, 4096, f);
		if (got == 0)
			break;
		n += got;
	}
	fclose(f);
	if (text != NULL)
		text[n] = 0;
	*size = n;
	return text;
}

struct cookie { const char *line; int length, used; };

static int newer(const void *a, const void *b)
{
	const struct cookie *x = a, *y = b;
	return (y->used > x->used) - (y->used < x->used);
}

/* Fields of a line of urldb_save_cookies(): 7 is the end, 8 the last use, 10 name,
 * 11 value. The sum leaves out what changes with every page. False: reading this
 * line would go wrong, NetSurf skips empty fields. */
static bool look_at(struct cookie *c, uint32_t *sum)
{
	const char *p = c->line, *end = p + c->length;

	for (int field = 0; p < end; field++) {
		const char *tab = memchr(p, '\t', end - p);
		const int n = (tab != NULL ? tab : end) - p;
		if (n == 0 && field < 15)
			return false;
		if (field == 7) {
			const int days = atoi(p) >> 20;                 /* steps of 12 days */
			*sum = crc32(*sum, (const Bytef *)&days, sizeof(days));
		} else if (field == 8) {
			c->used = atoi(p);
		} else if (field != 14) {
			*sum = crc32(*sum, (const Bytef *)p, n);
		}
		p += n + 1;
	}
	return true;
}

/* sorted by use and cut to the size: the text for the file, or NULL */
static char *choose(char *text, size_t room, size_t *size, uint32_t *sum, int *number)
{
	static const char head[] = "Version:\t102\n";
	struct cookie *list = NULL;
	int n = 0, space = 0;
	char *out = malloc(room + sizeof(head)), *line = strstr(text, "\nVersion:");

	*number = 0;
	*sum = 0;
	line = line != NULL ? strchr(line + 1, '\n') : NULL;
	while (out != NULL && line != NULL && *++line) {
		char *end = strchr(line, '\n');
		if (end == NULL)
			break;
		if (n == space) {
			struct cookie *more = realloc(list, (space += 64) * sizeof(*list));
			if (more == NULL)
				break;
			list = more;
		}
		list[n] = (struct cookie){ line, end - line, 0 };
		uint32_t one = 0;
		if (list[n].length < 3000 && look_at(&list[n], &one)) {
			*sum += one;            /* in any order */
			n++;
		}
		line = end;
	}
	if (out != NULL) {
		qsort(list, n, sizeof(*list), newer);
		*size = sprintf(out, "%s", head);
		for (int i = 0; i < n; i++)
			if (*size + list[i].length + 1 < room) {
				memcpy(out + *size, list[i].line, list[i].length + 1);
				*size += list[i].length + 1;
				++*number;
			}
	}
	free(list);
	return out;
}

static void cookies_save(void)
{
	size_t size;
	uint32_t sum;
	int number;
	char *all, *text;

	urldb_save_cookies(COOKIE_RAM);
	all = read_all(COOKIE_RAM, &size);
	unlink(COOKIE_RAM);
	if (all == NULL)
		return;
	for (size_t room = COOKIE_TEXT; room > 1024; room = room * 4 / 5) {
		text = choose(all, room, &size, &sum, &number);
		if (text == NULL || sum == saved_sum) {
			free(text);
			break;
		}
		if (number == 0) {
			card_remove(COOKIE_FILE);
			saved_sum = sum;
			free(text);
			break;
		}
		struct packed *p = pack(text, size);
		free(text);
		if (p != NULL && p->length <= LARGEST) {
			written = timer_ms_gettime64();
			printf("[DC] %d cookies, %u bytes\n", number, (unsigned)size);
			dc_card_write(COOKIE_FILE, "cookies", p, sizeof(*p) + p->length);
			saved_sum = sum;        /* also if it failed: not again and again */
			free(p);
			break;
		}
		free(p);
	}
	free(all);
}

void dc_store_soon(void)
{
	const uint64_t now = timer_ms_gettime64();

	due = now + 2000;
	if (written != 0 && due < written + 20000)
		due = written + 20000;
}

void dc_store_tick(void)
{
	if (due != 0 && timer_ms_gettime64() >= due) {
		due = 0;
		cookies_save();
	}
}

static struct { char *domain, *path, *name; } *names;
static int name_count;

static bool collect(const struct cookie_data *c)
{
	void *more = realloc(names, (name_count + 1) * sizeof(*names));

	if (more == NULL)
		return false;
	names = more;
	names[name_count].domain = strdup(c->domain);
	names[name_count].path = strdup(c->path);
	names[name_count++].name = strdup(c->name);
	return true;
}

int dc_cookies_forget(void)
{
	urldb_iterate_cookies(collect);
	const int n = name_count;
	for (int i = 0; i < n; i++) {
		if (names[i].domain != NULL && names[i].path != NULL && names[i].name != NULL)
			urldb_delete_cookie(names[i].domain, names[i].path, names[i].name);
		free(names[i].domain);
		free(names[i].path);
		free(names[i].name);
	}
	free(names);
	names = NULL;
	name_count = 0;
	card_remove(COOKIE_FILE);
	saved_sum = 0;
	printf("[DC] %d cookies deleted\n", n);
	return n;
}

/* before NetSurf starts */
void dc_store_load(void)
{
	size_t size;
	uint32_t sum;
	int number;
	char *text;
	FILE *f;

	marks_load();
	text = dc_report ? read_all("/cd/res/cookies", &size) : NULL;           /* tests */
	const bool test = text != NULL;
	if (text == NULL)
		text = load_packed(COOKIE_FILE, &size);
	if (text == NULL)
		return;
	if ((f = fopen(COOKIE_RAM, "wb")) != NULL) {
		fwrite(text, 1, size, f);
		fclose(f);
	}
	char *whole = malloc(size + 2);
	if (whole != NULL) {            /* what is on the card already */
		whole[0] = '\n';
		memcpy(whole + 1, text, size + 1);
		free(choose(whole, COOKIE_TEXT, &size, &sum, &number));
		printf("[DC] %d cookies%s\n", number, test ? " of the test" : "");
		if (!test)
			saved_sum = sum;
		free(whole);
	}
	free(text);
}
