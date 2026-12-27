/* Archives in memory (TCP1, see tools/tcdata/arc.py): their entries are found by name. (c) 2026 Pascal Papara, GPL v3 */
#include <stdint.h>
#include <string.h>
#include "files.h"

struct ArcEntry { char name[56]; uint32_t at, size; };
struct ArcHead { char magic[4]; uint32_t n; ArcEntry e[1]; };
static const ArcHead *arcs[32];

int tc_mount(const void *data)
{
	if (!data || memcmp(data, "TCP1", 4)) return -1;
	for (auto &a : arcs) if (!a) { a = (const ArcHead *)data; return 0; }
	return -1;
}

void tc_unmount(const void *data) { for (auto &a : arcs) if (a == data) a = 0; }

const char *tc_in(const void *data, const char *name, unsigned *size)
{
	const ArcHead *a = (const ArcHead *)data;
	for (uint32_t i = 0; i < a->n; i++) if (!strcmp(a->e[i].name, name)) { if (size) *size = a->e[i].size; return (const char *)data + a->e[i].at; }
	return 0;
}

const char *tc_file(const char *name, unsigned *size)
{
	for (auto a : arcs) if (a) if (const char *f = tc_in(a, name, size)) return f;
	return 0;
}
