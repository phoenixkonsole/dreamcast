/*
 * Start of NetSurf on the Dreamcast. (c) 2026 Pascal Papara, GPL v2.
 *
 * Resources and the file Choices (home page, options) come from /cd/res. On a
 * disc there is no command line; a loader can pass the address of a page. Y held
 * at the start checks YouTube (status_dc.c).
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <kos.h>
#include <dc/biosfont.h>
#include <dc/maple/controller.h>
#include <kos/fs_ramdisk.h>
#include <kos/net.h>

#include "utils/messages.h"
#include "utils/nsoption.h"
#include "dc_ui.h"

KOS_INIT_FLAGS(INIT_DEFAULT | INIT_NET);

extern char *dc_status(size_t *size, const char *network, bool online, bool check, bool de,
		      void (*tell)(const char *));
extern int netsurf_main(int argc, char **argv);

bool dc_report;

static struct { int argc; char **argv; } call;

static void *run(void *unused)
{
	(void)unused;
	printf("[DC] NetSurf ended with %d\n", netsurf_main(call.argc, call.argv));
	return NULL;
}

static void tell(const char *text)
{
	bfont_draw_str_vram_fmt(24, 200, true, "%-48s", text);
}

/* the state of the joypads arrives a moment after the start */
static bool y_held(void)
{
	for (int i = 0; i < 20; i++, thd_sleep(20)) {
		MAPLE_FOREACH_BEGIN(MAPLE_FUNC_CONTROLLER, cont_state_t, st)
			if (st->buttons & CONT_Y)
				return true;
		MAPLE_FOREACH_END()
	}
	return false;
}

/* attached: a file written to /ram has the size of its buffer for stat() */
static void put_page(const char *name, char *page, size_t size)
{
	void *old = NULL;
	size_t n;

	if (fs_ramdisk_detach(name, &old, &n) == 0)
		free(old);
	fs_ramdisk_attach(name, page, size);
}

static void status_page(bool check)
{
	static char table[512];
	const bool de = dc_german;
	const netif_t *d = net_default_dev;
	bool online = false;

	if (d != NULL) {
		const uint8_t *i = d->ip_addr, *g = d->gateway, *n = d->dns;
		online = (i[0] | i[1] | i[2] | i[3]) != 0;
		snprintf(table, sizeof(table), "<tr><td>%s</td><td>%s</td></tr><tr><td>IP</td><td>%d.%d.%d.%d</td></tr>"
			 "<tr><td>Gateway</td><td>%d.%d.%d.%d</td></tr><tr><td>DNS</td><td>%d.%d.%d.%d</td></tr>",
			 "Adapter", d->descr, i[0], i[1], i[2], i[3], g[0], g[1], g[2], g[3],
			 n[0], n[1], n[2], n[3]);
		printf("[DC] network %s %d.%d.%d.%d\n", d->name, i[0], i[1], i[2], i[3]);
	} else {
		snprintf(table, sizeof(table), "<tr><td>%s</td></tr>", de ? "Kein Breitband- oder LAN-Adapter gefunden." :
			 "No broadband or LAN adapter found.");
		printf("[DC] no network adapter\n");
	}
	size_t size;
	char *page = dc_status(&size, table, online, check, de, tell);
	if (page != NULL)
		put_page("status.html", page, size);
}

/* ---------------------------------------------------- settings and language */

struct dc_settings dc_settings = { .zoom = 1, .speed = 2, .ads = true, .script = true };
#define FILE_NAME "DCBROWSER"

static void settings_load(void)
{
	char data[12] = "";

	dc_german = dc_settings.keys_german = access("/cd/res/german", F_OK) == 0;
	if (dc_card_read(FILE_NAME, data, 11) < 7 || memcmp(data, "DCB1", 4) != 0)
		return;
	dc_german = data[4] == '1';
	dc_settings.keys_german = data[5] == '1';
	dc_settings.edge = data[6] == '1';
	if (data[7] >= '0' && data[7] < '0' + DC_ZOOMS)          /* not in old files */
		dc_settings.zoom = data[7] - '0';
	dc_settings.ads = data[8] != '0';
	dc_settings.script = data[9] != '0';
	if (data[10] >= '0' && data[10] < '0' + DC_SPEEDS)
		dc_settings.speed = data[10] - '0';
	printf("[DC] settings %s\n", data);
}

void dc_settings_save(void)
{
	char data[16];

	sprintf(data, "DCB1%d%d%d%d%d%d%d", dc_german, dc_settings.keys_german, dc_settings.edge, dc_settings.zoom,
		dc_settings.ads, dc_settings.script, dc_settings.speed);
	dc_card_write(FILE_NAME, "settings", data, 11);
}

static void start_page(void)
{
	FILE *f = fopen(dc_german ? "/cd/res/start.de.html" : "/cd/res/start.en.html", "rb");
	char *page = malloc(8192);
	const size_t n = f != NULL && page != NULL ? fread(page, 1, 8192, f) : 0;

	if (f != NULL)
		fclose(f);
	put_page("start.html", page, n);
}

void dc_options(void)
{
	nsoption_set_bool(block_advertisements, dc_settings.ads);
	nsoption_set_bool(enable_javascript, dc_settings.script);
	nsoption_set_charp(accept_language, strdup(dc_german ? "de, en;q=0.5" : "en"));
}

/* in the thread of NetSurf */
void dc_language(void)
{
	messages_add_from_file(dc_german ? "/cd/res/Messages.de" : "/cd/res/Messages");
	dc_options();
	start_page();
	status_page(false);
}

/* On test discs: where is NetSurf when it does not answer for ten seconds?
 * sh-elf-addr2line -f -e netsurf.elf makes names of the numbers. */
static void watch(kthread_t *t, size_t size)
{
	extern uint64_t dc_alive;
	const uint32_t text = 0x8c010000, etext = (uint32_t)&_etext;
	uint64_t told = 0;

	for (;;) {
		thd_sleep(2000);
		if (dc_alive == 0 || dc_alive == told || timer_ms_gettime64() < dc_alive + 10000)
			continue;
		told = dc_alive;
		printf("[DC] stands still: pc %08lx pr %08lx, stack:", (unsigned long)CONTEXT_PC(t->context),
		       (unsigned long)t->context.pr);
		uint32_t *sp = (uint32_t *)CONTEXT_SP(t->context), *end = (uint32_t *)((char *)t->stack + size);
		for (int n = 0; sp < end && n < 60; sp++)
			if (*sp >= text && *sp < etext && !(*sp & 1)) {
				printf(" %08lx", (unsigned long)*sp);
				n++;
			}
		printf("\n");
	}
}

int main(int argc, char **argv)
{
	char *args[14] = { "netsurf" };
	int n = 1;
	const bool check = y_held();

	dc_report = access("/cd/res/report", F_OK) == 0;        /* only on test discs */
	if (dc_report)
		args[n++] = "-v";
	for (char **a = (char *[]){ "-f", "dc", "-b", "16", "-w", "640", "-h", "480", NULL }; *a != NULL; a++)
		args[n++] = *a;
	setenv("HOME", "/ram", 1);
	setenv("NETSURFRES", "/cd/res/", 1);
	settings_load();
	dc_store_load();
	dc_ads_load();
	start_page();
	status_page(check);
	if (check)
		args[n++] = "file:///ram/status.html";
	else if (argc > 1 && argv[1] != NULL)
		args[n++] = argv[1];
	/* layout and style selection are recursive, 64 KB of the main thread are not enough */
	call.argc = n;
	call.argv = args;
	const kthread_attr_t attr = { .stack_size = 256 * 1024, .prio = PRIO_DEFAULT, .label = "netsurf" };
	kthread_t *t = thd_create_ex(&attr, run, NULL);
	if (dc_report)
		watch(t, attr.stack_size);
	thd_join(t, NULL);
	return 0;
}
