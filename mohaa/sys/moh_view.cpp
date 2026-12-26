// GPL 2 or later, like the engine.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/qcommon/cm_local.h"
#include "../../engine/mohaa/code/server/server.h"
#include "../../engine/mohaa/code/fgame/bg_public.h"
#include "../../engine/mohaa/code/skeletor/skeletor.h"
#include "../../engine/mohaa/code/tiki/tiki_files.h"
#include "../../engine/mohaa/code/tiki/tiki_shared.h"
#include "../../engine/mohaa/code/tiki/tiki_skel.h"
#include "../../engine/mohaa/code/tiki/tiki_cache.h"
#include "../../engine/mohaa/code/tiki/tiki_anim.h"
#include "../../engine/mohaa/code/tiki/tiki_tag.h"
#include "../../engine/mohaa/code/tiki/tiki_surface.h"
#include "moh_view.h"
#include "moh_draw.h"
#include "moh_play.h"
#include "moh_hud.h"
#include "moh_party.h"

namespace {
// Places at the last two steps of the server: the picture is drawn more often.
struct Place { vec3_t from, to, turnFrom, turnTo; bool known; };
Place places[MAX_GENTITIES];

// What each player has of his own. "me": the one whose view is being made.
int me;
const byte *visibleClusters[kPlayers];  // nullptr: everything
bool sees(int cluster, int player) { const byte *v = visibleClusters[player]; return cluster >= 0 && (!v || v[cluster >> 3] >> (cluster & 7) & 1); }

// Who stands behind a wall is not drawn. A few looks per picture, each at another
// point of a body. What just came into the picture counts as seen, and so does
// everything near.
struct Watch { int asked, seen; } people[kPlayers][MAX_GENTITIES], things[kPlayers][512];
int turns[kPlayers], asked[kPlayers], asking, looks;
Vec eyes;

bool seen(Watch &w, Vec low, Vec high) {
    int &turn = turns[me];
    if (svs.time - w.asked > 300 || svs.time < w.asked) w.seen = svs.time;
    w.asked = svs.time;
    if (asking++ >= turn && looks > 0) {
        --looks;
        turn = asking;
        auto any = [](float a, float b) { return a + (b - a) * (0.1f + 0.8f / 32768 * (rand() & 0x7fff)); };
        vec3_t from = {eyes.x, eyes.y, eyes.z}, to = {any(low.x, high.x), any(low.y, high.y), any(low.z, high.z)};
        if (CM_BoxSightTrace(from, to, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, qfalse)) w.seen = svs.time;
    }
    return svs.time - w.seen < 450;
}

bool thingSeen(int number, Vec at, float radius) {
    Vec d = at - eyes;
    if (number >= 512 || radius > 200 || dot(d, d) < 400 * 400) return true;
    float r = radius * 0.6f;
    return seen(things[me][number], {at.x - r, at.y - r, at.z}, {at.x + r, at.y + r, at.z + r});
}

// Nodes and then leafs of the tree: a bit for every player from whom they were hidden. What was seen
// lately is looked at only now and then.
uint8_t *blindTo;
unsigned walks;                         // through the tree, so far
bool looksAt(int n) { return blindTo && (blindTo[n] >> me & 1 || !((n + (walks >> 2)) & 3)); }
bool blind(int n, bool yes) {
    if (yes) blindTo[n] |= 1 << me; else blindTo[n] &= ~(1 << me);
    return yes;
}

void world(const Map &map, Vec eye) {
    vec3_t at = {eye.x, eye.y, eye.z};
    if (playCount > 1 && !blindTo) blindTo = static_cast<uint8_t *>(calloc(cm.numNodes + cm.numLeafs, 1));
    ++walks;
    const bool hides = drawHides();
    int cluster = CM_LeafCluster(CM_PointLeafnum(at));
    visibleClusters[me] = cluster < 0 || !cm.vised ? nullptr : CM_ClusterPVS(cluster);
    if (drawAgain(cluster)) return;
    struct { int node, sides; } stack[128];
    int depth = 0;
    stack[depth++] = {0, kAllSides};
    while (depth) {
        int n = stack[--depth].node, sides = stack[depth].sides;
        if (n >= 0) {
            if ((sides = drawBoxSides(map.nodes[n].low, map.nodes[n].high, sides)) < 0) continue;
            int far = 0;
            if (hides) {                         // what is near comes first and hides the rest
                const NodeBox &b = map.nodes[n];
                if (looksAt(n) && blind(n, drawHidden({float(b.low[0]), float(b.low[1]), float(b.low[2])}, {float(b.high[0]), float(b.high[1]), float(b.high[2])}))) continue;
                const cplane_t *p = cm.nodes[n].plane;
                far = DotProduct(at, p->normal) >= p->dist;
            }
            if (depth < 126) { stack[depth++] = {cm.nodes[n].children[far], sides}; stack[depth++] = {cm.nodes[n].children[!far], sides}; }
            continue;
        }
        const cLeaf_t &leaf = cm.leafs[-1 - n];
        const LeafBox &box = map.leafs[-1 - n];
        if (!sees(leaf.cluster, me) || (sides = drawBoxSides(box.low, box.high, sides)) < 0) continue;
        if (hides && looksAt(cm.numNodes - 1 - n) && blind(cm.numNodes - 1 - n, drawHidden({float(box.low[0]), float(box.low[1]), float(box.low[2])}, {float(box.high[0]), float(box.high[1]), float(box.high[2])}))) continue;
        for (int i = 0; i < leaf.numLeafSurfaces; ++i) drawSurface(cm.leafsurfaces[leaf.firstLeafSurface + i], sides);
        for (int i = 0; i < leaf.numLeafTerrains; ++i) {
            const cTerrain_t *t = cm.leafterrains[leaf.firstLeafTerrain + i];
            if (t) drawSurface(map.info[0].terrain + int(t - cm.terrain), sides);
        }
        for (int i = 0; i < box.models; ++i) drawPlaced(map.leafModels[box.model + i], thingSeen);
    }
    drawKept(cluster);
}

bool inSight(int number, int player) {
    const svEntity_t &e = sv.svEntities[number];
    if (!e.numClusters) return false;
    for (int i = 0; i < e.numClusters; ++i) if (sees(e.clusternums[i], player)) return true;
    return e.lastCluster != 0;          // in more clusters than are listed
}

float between(float a, float b, float t) { return a + (b - a) * t; }

Vec vec(const float *v) { return {v[0], v[1], v[2]}; }

// where an entity is now, between two steps of the server
void now(int i, const gentity_t *e, float part, vec3_t at, vec3_t turn) {
    const Place &p = places[i];
    for (int k = 0; k < 3; ++k) {
        at[k] = p.known ? between(p.from[k], p.to[k], part) : e->s.origin[k];
        turn[k] = p.known ? LerpAngle(p.turnFrom[k], p.turnTo[k], part) : e->s.angles[k];
    }
}

// ---------------------------------------------------------------- figures

int16_t firstChild[MAX_GENTITIES], nextChild[MAX_GENTITIES];
int16_t figures[TIKI_MAX_SKELCACHE];        // skeletal mesh of the engine -> FigureMesh + 1, -1: has none
uint8_t boneMaps[4096];
int boneMapsUsed;

// what somebody carries, as in the last picture
struct Held { int entity, time; Source place; } heldPlaces[48];

struct Pose { const frameInfo_t *frames; int *tags; quat_t *turns; float action; };

int materialOf(const Map &map, dtikisurface_t &s, int skin) {
    if (skin >= s.numskins) skin = 0;
    if (!s.hShader[skin]) s.hShader[skin] = map.material(s.shader[skin]) + 2;       // 1: there is none
    return s.hShader[skin] - 2;
}

// A figure with everything it carries. "axis" without the scale.
void figure(const Map &map, gentity_t *e, dtiki_t *tiki, const Pose &pose, const byte *hidden, const Vec axis[3], Vec at, float scale, const float light[3], bool near, float part, bool coarse = false) {
    skeletor_c *skeletor = static_cast<skeletor_c *>(TIKI_GetSkeletor(tiki, ENTITYNUM_NONE));
    TIKI_SetPoseInternal(skeletor, pose.frames, pose.tags, pose.turns, pose.action);
    float size = scale * tiki->load_scale;
    const Vec big[3] = {axis[0] * size, axis[1] * size, axis[2] * size};
    int count = tiki->m_boneList.NumChannels(), surface = 0;
    int bones = drawBones(count);
    if (bones >= 0) {
        uint32_t done[TIKI_MAX_BONES / 32 + 1] = {};
        drawFigure(big, at + big[0] * tiki->load_origin[0] + big[1] * tiki->load_origin[1] + big[2] * tiki->load_origin[2], near, coarse);
        for (int m = 0; m < tiki->numMeshes; ++m) {
            const skelHeaderGame_t *mesh = TIKI_GetSkel(tiki->mesh[m]);
            int16_t &known = figures[tiki->mesh[m]];
            int start = surface;
            surface += mesh->numSurfaces;
            if (!known) { known = map.figure(TIKI_FindSkelByHeader(const_cast<skelHeaderGame_t *>(mesh))->path) + 1; if (!known) known = -1; }
            if (known < 0 || boneMapsUsed + mesh->numBones > int(sizeof(boneMaps))) continue;
            uint8_t *names = boneMaps + boneMapsUsed;
            boneMapsUsed += mesh->numBones;
            const float unit = float(1 << map.figures[known - 1].coarse) / 32;      // SCALE in tools/mohdata/figures.py
            for (int i = 0; i < mesh->numBones; ++i) {
                int bone = tiki->m_boneList.GetLocalFromGlobal(mesh->pBones[i].channel);
                if (bone < 0 || bone >= count) bone = 0;
                names[i] = uint8_t(bone);
                if (done[bone >> 5] >> (bone & 31) & 1) continue;
                done[bone >> 5] |= 1u << (bone & 31);
                drawBone(bones + bone, skeletor->GetBoneFrame(bone).val, unit);
            }
            const FigureMesh &f = map.figures[known - 1];
            for (int i = 0; i < f.surfaces && start + i < tiki->num_surfaces; ++i) {
                byte flags = hidden && start + i < MAX_MODEL_SURFACES ? hidden[start + i] : 0;
                if (flags & MDL_SURFACE_NODRAW) continue;
                int material = materialOf(map, tiki->surfaces[start + i], (near ? 0 : e->s.skinNum) + (flags & 3));
                if (material >= 0) drawFigurePart(f.surface + i, material, bones, names, light);
            }
        }
    }
    // what it holds: the bones of the children must be read before another figure of this kind takes the skeleton
    struct { int number; orientation_t tag; } held[8];
    int hands = 0;
    for (int i = firstChild[e->s.number]; i > 0 && hands < 8; i = nextChild[i]) {
        gentity_t *c = SV_GentityNum(i);
        int tag = c->s.tag_num & TAG_MASK;
        if (near) {
            const char *name = TIKI_Tag_NumToName(e->tiki, tag);
            if (!name || (Q_stricmp(name, "tag_weapon_right") && Q_stricmp(name, "tag_weapon_left"))) continue;
            tag = TIKI_Tag_NameToNum(tiki, name);
        }
        held[hands].number = i;
        held[hands++].tag = TIKI_OrientationInternal(tiki, ENTITYNUM_NONE, tag, scale);
    }
    for (int i = 0; i < hands; ++i) {
        gentity_t *c = SV_GentityNum(held[i].number);
        const orientation_t &t = held[i].tag;
        Vec turned[3], own[3], place = at + axis[0] * t.origin[0] + axis[1] * t.origin[1] + axis[2] * t.origin[2];
        for (int k = 0; k < 3; ++k) turned[k] = axis[0] * t.axis[k][0] + axis[1] * t.axis[k][1] + axis[2] * t.axis[k][2];
        for (int k = 0; k < 3; ++k) place = place + turned[k] * c->s.attach_offset[k];
        vec3_t o, angles, a[3];
        now(held[i].number, c, part, o, angles);
        AnglesToAxis(angles, a);
        for (int k = 0; k < 3; ++k) own[k] = c->s.attach_use_angles ? turned[0] * a[k][0] + turned[1] * a[k][1] + turned[2] * a[k][2] : vec(a[k]);
        Held *h = heldPlaces, *oldest = heldPlaces;
        while (h < heldPlaces + ARRAY_LEN(heldPlaces) && (h->entity != held[i].number || h->place.near != near)) { if (h->time < oldest->time) oldest = h; ++h; }
        if (h == heldPlaces + ARRAY_LEN(heldPlaces)) h = oldest;
        *h = {held[i].number, svs.time, {held[i].number, c->tiki, {own[0], own[1], own[2]}, place, c->s.scale * scale, near, (signed char)(e->s.number < playCount ? e->s.number : -1)}};
        const Pose p = {c->s.frameInfo, c->s.bone_tag, c->s.bone_quat, c->s.actionWeight};
        figure(map, c, c->tiki, p, c->s.surfaces, own, place, c->s.scale * scale, light, near, part, coarse);
    }
}

bool visible(const gentity_t *e) { return e->inuse && e->r.linked && !(e->r.svFlags & SVF_NOCLIENT) && !(e->s.renderfx & (RF_DONTDRAW | RF_SKYENTITY)); }

void entities(const Map &map, float part) {
    int count = ge->num_entities;
    memset(firstChild, 0, count * sizeof(*firstChild));
    for (int i = count - 1; i > 0; --i) {
        const gentity_t *e = SV_GentityNum(i);
        int parent = e->s.parent;
        if (!visible(e) || e->r.bmodel || !e->tiki || parent == ENTITYNUM_NONE || parent < 0 || parent >= count) continue;
        nextChild[i] = firstChild[parent];
        firstChild[parent] = int16_t(i);
    }
    for (int i = 0; i < count; ++i) {
        gentity_t *e = SV_GentityNum(i);
        if (i == me || !visible(e) || !(e->r.bmodel || e->tiki) || !inSight(i, me)) continue;
        if (i < playCount && SV_GameClientNum(i)->pm_flags & PMF_SPECTATING) continue;
        if (!e->r.bmodel && e->s.parent != ENTITYNUM_NONE) continue;        // comes with the one who carries it
        vec3_t at, turn, axis[3];
        now(i, e, part, at, turn);
        Vec middle{at[0] + (e->r.mins[0] + e->r.maxs[0]) / 2, at[1] + (e->r.mins[1] + e->r.maxs[1]) / 2, at[2] + (e->r.mins[2] + e->r.maxs[2]) / 2};
        vec3_t box;
        VectorSubtract(e->r.maxs, e->r.mins, box);
        float radius = VectorLength(box) * (turn[0] || turn[1] || turn[2] ? 1 : 0.5f);
        if (!e->r.bmodel) radius = fmaxf(radius, e->tiki->radius * e->s.scale) + 24;
        if (!drawBallInside(middle, radius)) continue;
        const Vec all{radius, radius, radius};
        if (drawHidden(middle - all, middle + all)) continue;
        AnglesToAxis(turn, axis);
        const Vec a[3] = {vec(axis[0]), vec(axis[1]), vec(axis[2])};
        if (e->r.bmodel) { drawMover(e->s.modelindex, a, vec(at)); continue; }
        if (!e->tiki->a || !e->tiki->numMeshes) continue;
        const float size = drawSize(middle, fmaxf(e->tiki->radius * e->s.scale, 8));
        if (size < 2) continue;
        Vec away = middle - eyes;
        if (dot(away, away) > 400 * 400 && !seen(people[me][i], vec(e->r.absmin), vec(e->r.absmax))) continue;
        float light[3];
        map.lightAt({at[0], at[1], at[2] + 32}, light);
        const Pose p = {e->s.frameInfo, e->s.bone_tag, e->s.bone_quat, e->s.actionWeight};
        figure(map, e, e->tiki, p, e->s.surfaces, a, vec(at), e->s.scale, light, false, part, size < 40);
    }
}

// ------------------------------------------------ the hands of the player

// like CG_ViewModelAnimation of the original
struct { frameInfo_t frames[MAX_FRAMEINFOS]; int slot, change, weapon; float since; dtiki_t *tiki, *body; } allHands[kPlayers];        // body == nullptr: not set yet

const char *weaponPrefix(const char *name, int kind) {
    static const struct { const char *name, *prefix; } list[] = {
        {"Papers", "papers"}, {"Colt 45", "colt45"}, {"Walther P38", "p38"}, {"Hi-Standard Silenced", "histandard"}, {"M1 Garand", "garand"},
        {"Mauser KAR 98K", "kar98"}, {"KAR98 - Sniper", "kar98sniper"}, {"Springfield '03 Sniper", "springfield"}, {"Thompson", "thompson"}, {"MP40", "mp40"},
        {"BAR", "bar"}, {"StG 44", "mp44"}, {"Frag Grenade", "fraggrenade"}, {"Stielhandgranate", "stielhandgranate"}, {"Bazooka", "bazooka"},
        {"Panzerschreck", "panzerschreck"}, {"Shotgun", "shotgun"}};
    for (const auto &w : list) if (!Q_stricmp(w.name, name)) return w.prefix;
    return kind & WEAPON_CLASS_PISTOL ? "colt45" : kind & WEAPON_CLASS_RIFLE ? "garand" : kind & WEAPON_CLASS_SMG ? "thompson" : kind & WEAPON_CLASS_MG ? "bar"
        : kind & WEAPON_CLASS_GRENADE ? "fraggrenade" : kind & WEAPON_CLASS_HEAVY ? "bazooka" : "unarmed";
}

void animateHands(const playerState_t *ps, const char *weapon, float seconds) {
    auto &hands = allHands[me];
    static const char *const names[] = {"disabled", "idle", "charge", "fire", "fire_secondary", "rechamber", "reload", "reload_single", "reload_end",
                                        "pullout", "putaway", "ladderstep", "idle0", "idle1", "idle2"};
    bool other = hands.weapon != ps->activeItems[1];
    if (other || hands.change != ps->iViewModelAnimChanged) {
        unsigned what = ps->iViewModelAnim;
        char name[64];
        Com_sprintf(name, sizeof(name), "%s_%s", weaponPrefix(weapon, ps->stats[STAT_EQUIPPED_WEAPON]), names[what < ARRAY_LEN(names) ? what : 1]);
        int next = TIKI_Anim_NumForName(hands.tiki, name);
        if (next < 0) next = TIKI_Anim_NumForName(hands.tiki, "idle");
        if (next < 0) next = 0;
        hands.slot = (hands.slot + 1) % MAX_FRAMEINFOS;
        float blend = other ? 0 : TIKI_Anim_CrossblendTime(hands.tiki, next);
        for (int i = 0; i < MAX_FRAMEINFOS; ++i) if (blend <= 0 || i == hands.slot) hands.frames[i].weight = 0;
        hands.frames[hands.slot].index = next;
        hands.frames[hands.slot].time = 0;
        hands.frames[hands.slot].weight = 1;
        hands.since = 0;
        hands.weapon = ps->activeItems[1];
        hands.change = ps->iViewModelAnimChanged;
    }
    hands.since += seconds;
    float blend = TIKI_Anim_CrossblendTime(hands.tiki, hands.frames[hands.slot].index);
    float fresh = blend > 0 ? fminf(1, hands.since / blend) : 1;
    for (int i = 0; i < MAX_FRAMEINFOS; ++i) {
        frameInfo_t &f = hands.frames[i];
        if (i == hands.slot) f.weight = fmaxf(fresh, 0.02f);
        else if (f.weight > 0) f.weight = fresh < 1 ? 1 - fresh : 0;
        if (f.weight <= 0) continue;
        float length = TIKI_Anim_Time(hands.tiki, f.index);
        f.time += seconds;
        if (f.time > length) f.time = TIKI_Anim_Flags(hands.tiki, f.index) & TAF_DELTADRIVEN && length > 0 ? fmodf(f.time, length) : length;
    }
}

void drawHands(const Map &map, const playerState_t *ps, const Camera &c, Vec sway, float seconds) {
    auto &hands = allHands[me];
    gentity_t *e = SV_GentityNum(me);
    if (!e->tiki || ps->stats[STAT_HEALTH] <= 0 || ps->stats[STAT_INZOOM] || (e->s.eFlags & EF_UNARMED) || (ps->pm_flags & PMF_SPECTATING)) return;
    if (hands.body != e->tiki) {
        char name[MAX_QPATH];
        COM_StripExtension(e->tiki->a->name, name, sizeof(name));
        Q_strcat(name, sizeof(name), "_fps.tik");
        hands.body = e->tiki;
        hands.tiki = TIKI_RegisterTiki(name);
        hands.weapon = hands.change = -1;
    }
    if (!hands.tiki) return;
    const char *weapon = ps->activeItems[1] >= 0 ? sv.configstrings[CS_WEAPONS + ps->activeItems[1]] : "";
    animateHands(ps, weapon, seconds);
    bool rifle = !Q_stricmp(weapon, "M1 Garand") || !Q_stricmp(weapon, "Springfield '03 Sniper") || !Q_stricmp(weapon, "Mauser KAR 98K") || !Q_stricmp(weapon, "KAR98 - Sniper");
    byte hidden[MAX_MODEL_SURFACES] = {};
    int number = TIKI_Surface_NameToNum(hands.tiki, rifle ? "lefthand" : "garandhand");
    if (number >= 0) hidden[number] = MDL_SURFACE_NODRAW;

    // the eyes of the figure are where the camera is
    const Pose p = {hands.frames, nullptr, nullptr, 1};
    void *skeletor = TIKI_GetSkeletor(hands.tiki, ENTITYNUM_NONE);
    TIKI_SetPoseInternal(skeletor, p.frames, p.tags, p.turns, p.action);
    orientation_t eyes = TIKI_OrientationInternal(hands.tiki, ENTITYNUM_NONE, TIKI_Tag_NameToNum(hands.tiki, "eyes bone"), e->s.scale);
    vec3_t angles = {c.pitch, c.yaw, c.roll}, axis[3];
    AnglesToAxis(angles, axis);
    const Vec a[3] = {vec(axis[0]), vec(axis[1]), vec(axis[2])};
    Vec at = c.eye - a[0] * (eyes.origin[0] - sway.x) - a[1] * (eyes.origin[1] - sway.y) - a[2] * (eyes.origin[2] - sway.z);
    float light[3];
    map.lightAt(c.eye, light);
    figure(map, e, hands.tiki, p, hidden, a, at, e->s.scale, light, true, 1, playCount > 2 && DRAW_USES(4));
}
}

const frameInfo_t *viewHands(int player, dtiki_t *&tiki) { const auto &h = allHands[player]; tiki = h.tiki; return h.tiki && h.weapon >= 0 ? h.frames : nullptr; }

bool viewPlace(int entity, Source &to, bool others) {
    const gentity_t *e = SV_GentityNum(entity);
    if (!e->tiki || !e->tiki->a) return false;
    const Held *found = nullptr;            // in the hands first, if somebody looks at them
    for (const Held &h : heldPlaces) if (h.entity == entity && h.time >= svs.time - 150 && h.time && !(others && h.place.near) && (!found || h.place.near)) found = &h;
    if (found) {
        to = found->place;
        if (!others && !to.near) to.who = -1;       // the one who holds it does not see it in the hands: with a scope
        return true;
    }
    if (others) return false;
    if (e->s.parent != ENTITYNUM_NONE) return false;        // carried, but not in sight
    vec3_t axis[3];
    AnglesToAxis(e->s.angles, axis);
    to = {entity, e->tiki, {vec(axis[0]), vec(axis[1]), vec(axis[2])}, vec(e->s.origin), e->s.scale, false};
    return true;
}

bool viewSees(int entity) {
    for (int n = 0; n < playCount; ++n) if (inSight(entity, n)) return true;
    return false;
}

bool viewTag(Source &from, const char *name) {
    int tag = from.tiki && name ? TIKI_Tag_NameToNum(from.tiki, name) : -1;
    if (tag < 0) return false;
    gentity_t *e = SV_GentityNum(from.entity);
    TIKI_SetPoseInternal(TIKI_GetSkeletor(from.tiki, ENTITYNUM_NONE), e->s.frameInfo, e->s.bone_tag, e->s.bone_quat, e->s.actionWeight);
    orientation_t t = TIKI_OrientationInternal(from.tiki, ENTITYNUM_NONE, tag, from.scale);
    const Vec a[3] = {from.axis[0], from.axis[1], from.axis[2]};
    for (int k = 0; k < 3; ++k) from.at = from.at + a[k] * t.origin[k];
    for (int k = 0; k < 3; ++k) from.axis[k] = a[0] * t.axis[k][0] + a[1] * t.axis[k][1] + a[2] * t.axis[k][2];
    return true;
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

namespace {
float passed;
void layers(int view, const Vec camera[3], Vec eye) { effectsDraw(view, camera, eye, view ? 0 : passed); hudDraw(view); }
}

static float kickBacks[kPlayers][3] = {{1, 12, 25}, {1, 12, 25}, {1, 12, 25}, {1, 12, 25}};     // part per second, at least and at most in degrees

void viewKick(int player, const char *const *a, int n) {
    float *kickBack = kickBacks[player], *kick = playKick[player];
    auto f = [&](int i, float other = 0) { return i < n ? float(atof(a[i])) : other; };
    auto chance = [] { return (rand() & 0x7fff) / 32768.f; };
    if (n < 10) return;
    float yaw = f(3) + chance() * (f(4) - f(3)), wild = f(9);
    kickBack[0] = f(5); kickBack[1] = f(10, 12); kickBack[2] = f(11, 25);
    kick[0] += f(1) + chance() * (f(2) - f(1));
    kick[1] += *a[6] == 'V' ? kick[0] * yaw : *a[6] == 'T' ? yaw : 0;
    if (fabsf(kick[0]) >= wild) {
        kick[0] += (chance() - 0.5f) * 0.5f;
        kick[1] += (chance() - 0.5f) * (kick[0] > 0 ? 7 : 0.5f);
    }
    for (int i = 0; i < 2; ++i) kick[i] = fmaxf(-f(7 + i), fminf(f(7 + i), kick[i]));
}

static void viewOf(const Map &map, float part, float seconds) {
    const playerState_t *ps = SV_GameClientNum(me);
    const float *kickBack = kickBacks[me];
    float *kick = playKick[me];
    Camera c;
    static struct { float height, phase, swing; } strides[kPlayers];
    auto &[height, phase, swing] = strides[me];
    // steps and crouching are smooth, walking sways (CG_OffsetFirstPersonView)
    float to = ps->origin[2] + ps->viewheight, speed = sqrtf(ps->velocity[0] * ps->velocity[0] + ps->velocity[1] * ps->velocity[1]);
    if (fabsf(to - height) > 32) height = to;
    height += (to - height) * fminf(1, seconds * 12.5f);
    bool walks = ps->groundEntityNum != ENTITYNUM_NONE && !(ps->pm_flags & (PMF_NO_MOVE | PMF_FROZEN));
    phase += seconds * 2 * float(M_PI) * (speed * 0.0015f + 0.9f);
    if (phase > 200 * float(M_PI)) phase -= 200 * float(M_PI);
    swing += ((walks ? speed * 0.5f : 0) - swing) * fminf(1, seconds * 8);
    float side = sinf(phase) * swing * 0.03f, up = (fabsf(sinf(phase - 0.94f)) - 0.5f) * swing * 0.06f;
    if (ps->pm_flags & PMF_CAMERA_VIEW) {
        c = {{ps->camera_origin[0], ps->camera_origin[1], ps->camera_origin[2]}, ps->camera_angles[YAW], ps->camera_angles[PITCH], ps->camera_angles[ROLL], ps->fov};
    } else {
        c = {{ps->origin[0], ps->origin[1], height + up}, ps->viewangles[YAW] + ps->damage_angles[YAW] + kick[1],
             ps->viewangles[PITCH] + ps->damage_angles[PITCH] + kick[0], ps->viewangles[ROLL] + ps->damage_angles[ROLL], ps->fov};
    }
    if (!(ps->pm_flags & PMF_CAMERA_VIEW)) {
        float yaw = c.yaw * float(M_PI) / 180;
        c.eye.x -= sinf(yaw) * side;
        c.eye.y += cosf(yaw) * side;
    }
    if (c.fov < 5 || c.fov > 150) c.fov = 80;
    for (int i = 0; i < 2; ++i) {
        float &k = kick[i];
        float back = fminf(kickBack[2], fmaxf(kickBack[1], fabsf(k) * kickBack[0])) * seconds;
        k = k > 0 ? fmaxf(0, k - back) : fminf(0, k + back);
    }
    drawBegin(map, c);
    eyes = c.eye;
    if (turns[me] >= asked[me]) turns[me] = 0;
    asking = 0;
    looks = playCount > 2 ? 4 : playCount > 1 ? 6 : 8;
#ifdef MOH_COMPARE
    uint64_t t[4] = {compareClock()};
    world(map, c.eye);
    t[1] = compareClock();
    entities(map, part);
    t[2] = compareClock();
    compareTime[0] += t[1] - t[0]; compareTime[1] += t[2] - t[1];
#else
    world(map, c.eye);
    entities(map, part);
#endif
    if (!(ps->pm_flags & PMF_CAMERA_VIEW)) {
        float sideways = sinf(phase + 0.314f) * swing * 0.005f;
        drawHands(map, ps, c, {sideways * 0.1f + speed * -0.004f, sideways + speed * 0.003f, sinf(2 * phase + 1.26f) * swing * 0.003f - speed * 0.008f}, seconds);
    }
    asked[me] = asking;
}

void viewFrame(const Map &map, float part, void (*handOver)()) {
    static int before;
    int time = svs.time + int(part * 50);
    float seconds = time > before && time < before + 500 ? (time - before) * 0.001f : 0;
    before = time;
    boneMapsUsed = 0;
    drawStart(map, playCount);
    for (me = 0; me < playCount; ++me) viewOf(map, part, seconds);
    me = 0;
    passed = seconds;
    drawEnd(layers, partyOn() ? hudShared : nullptr, handOver);
}
