/*
 * Start of NetSurf on the Dreamcast. (c) 2026 Pascal Papara, GPL v2.
 *
 * Resources and the file Choices (home page, options) come from /cd/res. On a
 * disc there is no command line; a loader can pass the address of a page.
 */
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>

#include <kos.h>
#include <kos/net.h>

KOS_INIT_FLAGS(INIT_DEFAULT | INIT_NET);

extern int netsurf_main(int argc, char **argv);

/* every five seconds: what the page takes; read by scripts/test-browser.sh */
static void *report(void *unused)
{
	(void)unused;
	for (;;) {
		struct mallinfo m = mallinfo();
		printf("[DC] heap used %d top %d vram free %u\n", (int)m.uordblks, (int)m.arena,
		       (unsigned)pvr_mem_available());
		thd_sleep(5000);
	}
	return NULL;
}

int main(int argc, char **argv)
{
	char *args[] = { "netsurf", "-f", "dc", "-b", "16", "-w", "640", "-h", "480", NULL, NULL };
	int n = 9;

	if (argc > 1 && argv[1] != NULL)
		args[n++] = argv[1];
	setenv("HOME", "/ram", 1);
	setenv("NETSURFRES", "/cd/res/", 1);
	if (net_default_dev != NULL)
		printf("[DC] network %s %d.%d.%d.%d\n", net_default_dev->name, net_default_dev->ip_addr[0],
		       net_default_dev->ip_addr[1], net_default_dev->ip_addr[2], net_default_dev->ip_addr[3]);
	else
		printf("[DC] no network adapter\n");
#ifdef DC_REPORT
	thd_create(true, report, NULL);
#else
	(void)report;
#endif
	return netsurf_main(n, args);
}
