/*
 * Start of NetSurf on the Dreamcast. (c) 2026 Pascal Papara, GPL v2.
 *
 * Resources and the file Choices (home page, options) come from /cd/res. On a
 * disc there is no command line; a loader can pass the address of a page.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <kos.h>
#include <kos/net.h>

KOS_INIT_FLAGS(INIT_DEFAULT | INIT_NET);

extern int netsurf_main(int argc, char **argv);

bool dc_report;

static struct { int argc; char **argv; } call;

static void *run(void *unused)
{
	(void)unused;
	printf("[DC] NetSurf ended with %d\n", netsurf_main(call.argc, call.argv));
	return NULL;
}

int main(int argc, char **argv)
{
	char *args[] = { "netsurf", "-v", "-f", "dc", "-b", "16", "-w", "640", "-h", "480", NULL, NULL };
	int n = 10;

	if (argc > 1 && argv[1] != NULL)
		args[n++] = argv[1];
	setenv("HOME", "/ram", 1);
	setenv("NETSURFRES", "/cd/res/", 1);
	if (net_default_dev != NULL)
		printf("[DC] network %s %d.%d.%d.%d\n", net_default_dev->name, net_default_dev->ip_addr[0],
		       net_default_dev->ip_addr[1], net_default_dev->ip_addr[2], net_default_dev->ip_addr[3]);
	else
		printf("[DC] no network adapter\n");
	dc_report = access("/cd/res/report", F_OK) == 0;        /* only on test discs */
	/* layout and style selection are recursive, 64 KB of the main thread are not enough */
	call.argc = n;
	call.argv = args;
	const kthread_attr_t attr = { .stack_size = 256 * 1024, .prio = PRIO_DEFAULT, .label = "netsurf" };
	thd_join(thd_create_ex(&attr, run, NULL), NULL);
	return 0;
}
