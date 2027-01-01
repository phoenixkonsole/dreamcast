// For moh_walk.h, inside the game: ways between two points like the figures find them, and entities by their name. And the health after a saved game.
#include "g_local.h"
#include "navigate.h"
#include "worldspawn.h"
#include "entity.h"

extern int (*walkRoute)(const float *from, const float *to, float (*points)[3], int most);
extern bool (*walkFind)(const char *name, float *at, float *health);
extern void (*playerAtLeast)(float part);

static int route(const float *from, const float *to, float (*points)[3], int most) {
    static PathInfo way[256];
    int depth = 0;
    // the ground below the middle of a thing, or beside it
    for (float aside = 0; aside < 260 && !depth; aside += 64) for (int k = 0; k < (aside ? 8 : 1) && !depth; ++k) for (float up : {0.f, -40.f, 40.f, -80.f, -120.f}) {
        vec3_t end = {to[0] + aside * cosf(k * float(M_PI) / 4), to[1] + aside * sinf(k * float(M_PI) / 4), to[2] + up};
        if ((depth = PathSearch::FindPath(from, end, nullptr, 0, nullptr, 0, 100))) break;
    }
    if (!depth || depth > 256) { printf("[moh] ways: %s\n", depth ? "too long" : PathSearch::last_error ? PathSearch::last_error : "?"); return 0; }
    int n = 0;
    for (PathInfo *p = PathSearch::GeneratePath(way); p >= way && n < most; --p, ++n) VectorCopy(p->point, points[n]);
    return n;
}

static bool find(const char *name, float *at, float *health) {
    SimpleEntity *e = world ? static_cast<SimpleEntity *>(world->GetTarget(name, true)) : nullptr;
    if (!e) return false;
    VectorCopy(e->origin, at);
    *health = e->IsSubclassOfEntity() ? static_cast<Entity *>(e)->health : 0;
    if (e->IsSubclassOfEntity()) for (int k = 0; k < 3; ++k) at[k] = (static_cast<Entity *>(e)->absmin[k] + static_cast<Entity *>(e)->absmax[k]) / 2;
    return true;
}

static void atLeast(float part) {
    Entity *e = g_entities[0].inuse ? g_entities[0].entity : nullptr;
    if (e && e->health > 0 && e->health < e->max_health * part) e->health = e->max_health * part;
}

static struct Ready { Ready() { walkRoute = route; walkFind = find; playerAtLeast = atLeast; } } ready;
