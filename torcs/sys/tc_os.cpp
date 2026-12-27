/* What TORCS asks of the system: modules are part of the program, texts come from one file. (c) 2026 Pascal Papara, GPL v2 or later like TORCS */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <tgf.h>
#include <os.h>
#include <raceman.h>
#include "tc_race.h"

extern "C" {
int track(tModInfo *); int simuv2(tModInfo *); int human(tModInfo *);
int bt(tModInfo *); int berniw(tModInfo *); int inferno(tModInfo *); int olethros(tModInfo *);
}
static const struct { const char *name; tfModInfo init; } all[] = {
    { "track", track }, { "simuv2", simuv2 }, { "human", human },
    { "bt", bt }, { "berniw", berniw }, { "inferno", inferno }, { "olethros", olethros },
};

static int mod_load(unsigned int, const char *path, tModList **list) {
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    size_t n = strcspn(b, ".");
    for (tModList *m = *list; m; m = m->next == *list ? NULL : m->next)         /* loaded before: to the front */
        if (!strcmp(m->sopath, path)) {
            while (*list != m) *list = (*list)->next;
            return 0;
        }
    for (unsigned i = 0; i < sizeof all / sizeof *all; i++) {
        if (strlen(all[i].name) != n || strncmp(all[i].name, b, n)) continue;
        tModList *m = (tModList *)calloc(1, sizeof *m);
        if (all[i].init(m->modInfo)) { free(m); return -1; }
        m->sopath = strdup(path);
        if (*list) { m->next = (*list)->next; (*list)->next = m; } else m->next = m;
        *list = m;
        return 0;
    }
    printf("TC no module %s\n", path);
    return -1;
}

static int mod_unload(tModList **list) {
    tModList *m = *list, *first = m;
    if (m) do {
        tModList *n = m->next;
        for (int i = 0; i < MAX_MOD_ITF; i++) { free(m->modInfo[i].name); free(m->modInfo[i].desc); }
        free(m->sopath);
        free(m);
        m = n;
    } while (m != first);
    *list = NULL;
    return 0;
}

/* tracks/road/x/../../../data/y is data/y */
FILE *tc_open(const char *path) {
    char b[256];
    size_t n = 0;
    while (*path) {
        size_t k = strcspn(path, "/");
        if (k == 2 && !strncmp(path, "..", 2)) {
            if (n) n--;
            while (n && b[n - 1] != '/') n--;
        } else if (k && !(k == 1 && *path == '.')) {
            if (n + k + 2 > sizeof b) return NULL;
            memcpy(b + n, path, k);
            n += k;
            if (path[k]) b[n++] = '/';
        }
        path += k + (path[k] == '/');
    }
    b[n] = 0;
    return tc_open_file(b);
}

static double clock_none(void) { return 0; }

void tc_os_init(void) {
    GfInit();
    memset(&GfOs, 0, sizeof GfOs);
    GfOs.modLoad = (tfModLoad)mod_load;
    GfOs.modUnloadList = mod_unload;
    GfOs.timeClock = clock_none;
    SetLocalDir((char *)"");
    SetLibDir((char *)"");
    SetDataDir((char *)"");
}
