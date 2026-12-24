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
#include <unistd.h>

#include <kos.h>
#include <dc/biosfont.h>
#include <dc/maple/controller.h>
#include <kos/fs_ramdisk.h>
#include <kos/net.h>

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

/* the state of the first joypad arrives a moment after the start */
static bool y_held(void)
{
	for (int i = 0; i < 20; i++, thd_sleep(20)) {
		maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
		cont_state_t *st = dev ? maple_dev_status(dev) : NULL;
		if (st != NULL && (st->buttons & CONT_Y))
			return true;
	}
	return false;
}

static void status_page(bool check)
{
	static char table[512];
	const bool de = access("/cd/res/german", F_OK) == 0;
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
	/* attached: a file written to /ram has the size of its buffer for stat() */
	size_t size;
	char *page = dc_status(&size, table, online, check, de, tell);
	if (page != NULL)
		fs_ramdisk_attach("status.html", page, size);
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
	status_page(check);
	if (check)
		args[n++] = "file:///ram/status.html";
	else if (argc > 1 && argv[1] != NULL)
		args[n++] = argv[1];
	/* layout and style selection are recursive, 64 KB of the main thread are not enough */
	call.argc = n;
	call.argv = args;
	const kthread_attr_t attr = { .stack_size = 256 * 1024, .prio = PRIO_DEFAULT, .label = "netsurf" };
	thd_join(thd_create_ex(&attr, run, NULL), NULL);
	return 0;
}
