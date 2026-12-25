// GPL 2 or later, like the engine.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/qcommon/cm_local.h"
#include "../../engine/mohaa/code/server/server.h"
#include "../../engine/mohaa/code/fgame/bg_public.h"
#include "moh_view.h"
#include "moh_draw.h"

namespace {
// Places at the last two steps of the server: the picture is drawn more often.
struct Place { vec3_t from, to, turnFrom, turnTo; bool known; };
Place places[MAX_GENTITIES];

const byte *visibleClusters;            // nullptr: everything
bool sees(int cluster) { return cluster >= 0 && (!visibleClusters || visibleClusters[cluster >> 3] >> (cluster & 7) & 1); }

void world(const Map &map, Vec eye) {
    vec3_t at = {eye.x, eye.y, eye.z};
    int cluster = CM_LeafCluster(CM_PointLeafnum(at));
    visibleClusters = cluster < 0 || !cm.vised ? nullptr : CM_ClusterPVS(cluster);
    int stack[128], depth = 0;
    stack[depth++] = 0;
    while (depth) {
        int n = stack[--depth];
        if (n >= 0) {
            if (!drawBoxInside(map.nodes[n].low, map.nodes[n].high)) continue;
            if (depth < 126) { stack[depth++] = cm.nodes[n].children[0]; stack[depth++] = cm.nodes[n].children[1]; }
            continue;
        }
        const cLeaf_t &leaf = cm.leafs[-1 - n];
        const LeafBox &box = map.leafs[-1 - n];
        if (!sees(leaf.cluster) || !drawBoxInside(box.low, box.high)) continue;
        for (int i = 0; i < leaf.numLeafSurfaces; ++i) drawSurface(cm.leafsurfaces[leaf.firstLeafSurface + i]);
        for (int i = 0; i < leaf.numLeafTerrains; ++i) {
            const cTerrain_t *t = cm.leafterrains[leaf.firstLeafTerrain + i];
            if (t) drawSurface(map.info[0].terrain + int(t - cm.terrain));
        }
        for (int i = 0; i < box.models; ++i) drawPlaced(map.leafModels[box.model + i]);
    }
}

bool inSight(int number) {
    const svEntity_t &e = sv.svEntities[number];
    if (!e.numClusters) return false;
    for (int i = 0; i < e.numClusters; ++i) if (sees(e.clusternums[i])) return true;
    return e.lastCluster != 0;          // in more clusters than are listed
}

float between(float a, float b, float t) { return a + (b - a) * t; }

void entities(const Map &map, float part) {
    for (int i = 1; i < ge->num_entities; ++i) {
        gentity_t *e = SV_GentityNum(i);
        if (!e->inuse || !e->r.linked || !e->r.bmodel || (e->r.svFlags & SVF_NOCLIENT) || (e->s.renderfx & (RF_DONTDRAW | RF_SKYENTITY)) || !inSight(i)) continue;
        const Place &p = places[i];
        vec3_t at, turn, axis[3];
        for (int k = 0; k < 3; ++k) {
            at[k] = p.known ? between(p.from[k], p.to[k], part) : e->s.origin[k];
            turn[k] = p.known ? LerpAngle(p.turnFrom[k], p.turnTo[k], part) : e->s.angles[k];
        }
        AngleVectorsLeft(turn, axis[0], axis[1], axis[2]);
        Vec middle{at[0] + (e->r.mins[0] + e->r.maxs[0]) / 2, at[1] + (e->r.mins[1] + e->r.maxs[1]) / 2, at[2] + (e->r.mins[2] + e->r.maxs[2]) / 2};
        vec3_t size;
        VectorSubtract(e->r.maxs, e->r.mins, size);
        if (!drawBallInside(middle, VectorLength(size) * (turn[0] || turn[1] || turn[2] ? 1 : 0.5f))) continue;
        const Vec a[3] = {{axis[0][0], axis[0][1], axis[0][2]}, {axis[1][0], axis[1][1], axis[1][2]}, {axis[2][0], axis[2][1], axis[2][2]}};
        drawMover(e->s.modelindex, a, {at[0], at[1], at[2]});
    }
}
}

void viewTick() {
    for (int i = 0; i < ge->num_entities; ++i) {
        gentity_t *e = SV_GentityNum(i);
        Place &p = places[i];
        if (!e->inuse) { p.known = false; continue; }
        VectorCopy(p.known ? p.to : e->s.origin, p.from);
        VectorCopy(p.known ? p.turnTo : e->s.angles, p.turnFrom);
        VectorCopy(e->s.origin, p.to);
        VectorCopy(e->s.angles, p.turnTo);
        vec3_t way;
        VectorSubtract(p.to, p.from, way);
        if (VectorLengthSquared(way) > 200 * 200) VectorCopy(p.to, p.from);     // placed elsewhere, not moved
        p.known = true;
    }
}

void viewFrame(const Map &map, float part) {
    const playerState_t *ps = SV_GameClientNum(0);
    Camera c;
    if (ps->pm_flags & PMF_CAMERA_VIEW) {
        c = {{ps->camera_origin[0], ps->camera_origin[1], ps->camera_origin[2]}, ps->camera_angles[YAW], ps->camera_angles[PITCH], ps->camera_angles[ROLL], ps->fov};
    } else {
        c = {{ps->origin[0], ps->origin[1], ps->origin[2] + ps->viewheight}, ps->viewangles[YAW] + ps->damage_angles[YAW],
             ps->viewangles[PITCH] + ps->damage_angles[PITCH], ps->viewangles[ROLL] + ps->damage_angles[ROLL], ps->fov};
    }
    if (c.fov < 5 || c.fov > 150) c.fov = 80;
    drawBegin(map, c);
    world(map, c.eye);
    entities(map, part);
    drawEnd();
}
