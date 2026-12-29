// GPL 2 or later, like the engine. After cg_commands.cpp, cg_specialfx.cpp and cg_parsemsg.cpp.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/qcommon/alias.h"
#include "../../engine/mohaa/code/server/server.h"
#include "../../engine/mohaa/code/fgame/bg_public.h"
#include "../../engine/mohaa/code/tiki/tiki_files.h"
#include "../../engine/mohaa/code/tiki/tiki_shared.h"
#include "../../engine/mohaa/code/tiki/tiki_anim.h"
#include "../../engine/mohaa/code/tiki/tiki_cache.h"
#include "../../engine/mohaa/code/tiki/tiki_tag.h"
#include "moh_events.h"
#include "moh_sound.h"
#include "moh_hud.h"
#include "moh_party.h"
#include "moh_disc.h"
#include "moh_view.h"
#include "moh_anim.h"
#include "moh_effects.h"
#include "moh_play.h"

extern "C" qboolean MOH_NextMessageValue(int *value);

namespace {
Vec vec(const float *v) { return {v[0], v[1], v[2]}; }
float chance() { return (rand() & 0x7fff) / 32768.f; }

Vec middle(const gentity_t *e) {
    if (!e->r.bmodel) return vec(e->s.origin);
    return {(e->r.absmin[0] + e->r.absmax[0]) / 2, (e->r.absmin[1] + e->r.absmax[1]) / 2, (e->r.absmin[2] + e->r.absmax[2]) / 2};
}

const char *aliasOf(const dtiki_t *tiki, const char *name, AliasListNode_t *&found) {
    const char *file = nullptr;
    found = nullptr;
    if (tiki && tiki->a->alias_list) file = Alias_ListFindRandom(static_cast<AliasList_t *>(tiki->a->alias_list), name, &found);
    if (!file) file = Alias_FindRandom(name, &found);
    return found ? file : nullptr;
}

void playAlias(const dtiki_t *tiki, const char *name, int entity, Vec at, float volume = 1) {
    AliasListNode_t *a;
    const char *file = aliasOf(tiki, name, a);
#ifdef MOH_SOUNDLOG
    printf("[sound] %s of %d: %s\n", name, entity, file ? file : "-");
#endif
    if (!file) return;
    soundStart(file, {entity, a->channel, at, (a->volume + a->volumeMod * chance()) * volume, a->dist, a->maxDist, a->pitch + a->pitchMod * chance()}, false);
}

// ------------------------------------------------- what the ground is made of

const char *surfaceName(int flags) {
    static const struct { int flag; const char *name; } list[] = {
        {SURF_FOLIAGE, "foliage"}, {SURF_SNOW, "snow"}, {SURF_CARPET, "carpet"}, {SURF_SAND, "sand"}, {SURF_PUDDLE, "puddle"}, {SURF_GLASS, "glass"},
        {SURF_GRAVEL, "gravel"}, {SURF_MUD, "mud"}, {SURF_DIRT, "dirt"}, {SURF_GRILL, "grill"}, {SURF_GRASS, "grass"}, {SURF_PAPER, "paper"},
        {SURF_WOOD, "wood"}, {SURF_METAL, "metal"}};
    for (const auto &s : list) if ((flags & MASK_SURF_TYPE) == s.flag) return s.name;
    return "stone";
}

void groundSound(const char *start, const gentity_t *e, float volume, bool ladder) {
    vec3_t from, to, low = {-4, -4, 0}, high = {4, 4, 2};
    VectorCopy(e->s.origin, from);
    from[2] += 16;
    VectorCopy(from, to);
    if (ladder) {
        vec3_t ahead;
        AngleVectors(e->s.angles, ahead, nullptr, nullptr);
        VectorMA(from, 64, ahead, to);
    } else {
        to[2] -= 64;
    }
    trace_t t;
    SV_Trace(&t, from, low, high, to, e->s.number, e->s.number >= playCount ? MASK_MONSTERSOLID : MASK_PLAYERSOLID, qfalse, qfalse);
    if (t.fraction == 1) return;
    const char *what = surfaceName(t.surfaceFlags);
    if (SV_PointContents(t.endpos, -1) & MASK_WATER) {
        VectorCopy(t.endpos, to);
        to[2] += 16;
        what = SV_PointContents(to, -1) & MASK_WATER ? "wade" : "puddle";
    }
    char name[48];
    Com_sprintf(name, sizeof(name), "%s%s", start, what);
    playAlias(nullptr, name, e->s.number, vec(t.endpos), volume);
}

// ------------------------------------------------------ commands in animations

struct Later { int time; short entity, count; const dtiki_t *tiki; char **args; } later[16];

void run(gentity_t *e, const dtiki_t *tiki, char **args, int count, bool onlySteps, bool onlySounds) {
    const char *what = args[0];
    if (!Q_stricmp(what, "commanddelay") && count > 2 && !strstr(args[2], "spawn")) {
        for (Later &l : later) if (!l.count) {
            l = {svs.time + int(atof(args[1]) * 1000), short(e->s.number), short(count - 2), tiki, args + 2};
            return;
        }
        return;
    }
    if (!onlySteps && count > 1) {
        if (!Q_stricmp(what, "viewkick")) {
            const gentity_t *g = SV_GentityNum(e->s.number);        // the weapon in the hands of the player
            if (g->s.parent >= 0 && g->s.parent < playCount) viewKick(g->s.parent, args, count);
            return;
        }
        if (!Q_stricmp(what, "sound")) { playAlias(tiki, args[1], e->s.number, middle(e)); return; }
        if (!Q_stricmp(what, "stopaliaschannel")) {
            AliasListNode_t *a;
            if (aliasOf(tiki, args[1], a)) soundStop(e->s.number, a->channel);
            return;
        }
    }
    if (onlySounds || (!onlySteps && effectCommand(e->s.number, args, count))) return;
    if (!Q_stricmp(what, "footstep")) {
        const char *how = count > 2 ? args[2] : "run";
        if (!Q_stricmp(how, "walk")) return;            // silent, as in the single player game
        bool ladder = !Q_stricmp(how, "ladder");
        groundSound("snd_step_", e, ladder ? 0.5f : 1, ladder);
        if ((count < 4 || atoi(args[3])) && chance() < 0.3f) playAlias(nullptr, "snd_step_equipment", e->s.number, middle(e), ladder ? 0.5f : 1);
    } else if (!Q_stricmp(what, "landing")) {
        groundSound("snd_landing_", e, count > 1 ? atof(args[1]) : 1, false);
    } else if (!Q_stricmp(what, "bodyfall")) {
        groundSound("snd_bodyfall_", e, count > 1 ? atof(args[1]) : 1, false);
    }
}

// the animations an entity had at the last step
struct Track { short entity, seen; short anim[MAX_FRAMEINFOS]; float time[MAX_FRAMEINFOS]; } tracks[96];
constexpr int kHands = MAX_GENTITIES;       // of player n: this + n
byte trackOf[MAX_GENTITIES + kPlayers];         // where in tracks, if it still is there

void follow(gentity_t *e, dtiki_t *tiki, const frameInfo_t *frames, int number, int step) {
    Track *t = &tracks[trackOf[number]];
    bool fresh = !t->seen || t->entity != number;
    if (fresh) {
        bool any = false;
        for (int i = 0; i < MAX_FRAMEINFOS; ++i)
            if (frames[i].weight > 0 && frames[i].index >= 0 && frames[i].index < tiki->a->num_anims && tiki->a->animdefs[frames[i].index]->num_client_cmds) any = true;
        if (!any) return;
        for (t = tracks; t < tracks + ARRAY_LEN(tracks) && t->seen; ++t) ;
        if (t == tracks + ARRAY_LEN(tracks)) return;
        trackOf[number] = byte(t - tracks);
        t->entity = short(number);
        for (short &a : t->anim) a = -1;
    }
    t->seen = short(step);
    for (int i = 0; i < MAX_FRAMEINFOS; ++i) {
        const frameInfo_t &f = frames[i];
        int anim = f.weight > 0 && f.index >= 0 && f.index < tiki->a->num_anims ? f.index : -1, old = t->anim[i];
        float time = f.time, last = t->time[i];
        t->anim[i] = short(anim);
        t->time[i] = time;
        auto commands = [&](int number, auto &&fits) {
            const dtikianimdef_t *def = tiki->a->animdefs[number];
            for (int k = 0; k < def->num_client_cmds; ++k) {
                const dtikicmd_t &c = def->client_cmds[k];
                if (c.num_args && fits(c.frame_num)) run(e, tiki, c.args, c.num_args, number < kHands && e->s.number < playCount, number >= kHands);
            }
        };
        if (old >= 0 && old != anim && old < tiki->a->num_anims) commands(old, [](int n) { return n == TIKI_FRAME_EXIT; });
        if (anim < 0 || !tiki->a->animdefs[anim]->num_client_cmds) continue;
        bool late = fresh && time > 0.12f;      // it was running before anybody looked
        if (old != anim && !late) commands(anim, [](int n) { return n == TIKI_FRAME_ENTRY; });
        float length = TIKI_Anim_Time(tiki, anim), each = TIKI_Anim_Frametime(tiki, anim);
        if (each <= 0 || time < 0 || time > length) continue;
        auto place = [&](float at) { return int((at + 0.01f) / each + 1); };
        int to = place(time), from = old == anim ? place(last) : late ? to : 0;
        if (old == anim && time < last) {
            if (time == length) continue;
            commands(anim, [&](int n) { return n >= from || (n >= 0 && n < to); });
        } else {
            commands(anim, [&](int n) { return n >= from && n < to; });
        }
    }
}

// "autosteps": a foot of the skeleton comes down
byte feet[MAX_GENTITIES];

struct Listeners { Ears ears[kPlayers]; int count; };

bool nearOne(const Listeners &l, Vec at, float far) {
    for (int i = 0; i < l.count; ++i) { Vec d = at - l.ears[i].at; if (dot(d, d) <= far * far) return true; }
    return false;
}

void steps(gentity_t *e, const Listeners &ears) {
    dtiki_t *tiki = e->tiki;
    int flags = 0;
    for (const frameInfo_t &f : e->s.frameInfo) if (f.weight > 0 && f.index >= 0 && f.index < tiki->a->num_anims) flags |= tiki->a->animdefs[f.index]->flags;
    byte &down = feet[e->s.number];
    if (!(flags & TAF_AUTOSTEPS) || !(flags & TAF_AUTOSTEPS_RUNNING) || !nearOne(ears, vec(e->s.origin), 1500)) { down = 3; return; }    // walking is silent
    const frameInfo_t *frames = e->s.frameInfo;
    float action = e->s.actionWeight;
    MOH_Posture(e->s.number, tiki, &frames, &action);
    TIKI_SetPoseInternal(TIKI_GetSkeletor(tiki, ENTITYNUM_NONE), frames, e->s.bone_tag, e->s.bone_quat, action);
    for (int side = 0; side < 2; ++side) {
        int foot = TIKI_Tag_NameToNum(tiki, side ? "Bip01 L Foot" : "Bip01 R Foot");
        bool was = down >> side & 1, is = foot < 0 || TIKI_IsOnGroundInternal(tiki, ENTITYNUM_NONE, foot, was ? 13.653847f : 13.461539f);
        if (is && !was) {
            groundSound("snd_step_", e, 1, false);
            if ((flags & TAF_AUTOSTEPS_EQUIPMENT) && chance() < 0.3f) playAlias(nullptr, "snd_step_equipment", e->s.number, middle(e));
        }
        down = byte((down & ~(1 << side)) | is << side);
    }
}

dtiki_t *started[MAX_GENTITIES];

void animations(const Listeners &ears) {
    static short step;
    if (++step <= 0) step = 1;
    for (int i = 0; i < ge->num_entities; ++i) {
        gentity_t *e = SV_GentityNum(i);
        if (!e->inuse) started[i] = nullptr;
        if (!e->inuse || !e->r.linked || !e->tiki || !e->tiki->a || (e->r.svFlags & SVF_NOCLIENT)) continue;
        if (started[i] != e->tiki) {                        // commands for its whole life: emitters
            started[i] = e->tiki;
            for (int k = 0; k < e->tiki->a->num_client_initcmds; ++k) { const dtikicmd_t &c = e->tiki->a->client_initcmds[k]; if (c.num_args && strcmp(c.args[0], "sfx")) effectCommand(i, c.args, c.num_args); }
        }
        follow(e, e->tiki, e->s.frameInfo, i, step);
        steps(e, ears);
    }
    dtiki_t *tiki;
    for (int n = 0; n < playCount; ++n) if (const frameInfo_t *frames = viewHands(n, tiki)) follow(SV_GentityNum(n), tiki, frames, kHands + n, step);
    for (Track &t : tracks) if (t.seen != step) t.seen = 0;
    for (Later &l : later) if (l.count && svs.time >= l.time) {
        gentity_t *e = SV_GentityNum(l.entity);
        int count = l.count;
        l.count = 0;
        if (e->inuse) run(e, l.tiki, l.args, count, false, false);
    }
}

// ------------------------------------------------------------------- messages

int value() { int v = 0; MOH_NextMessageValue(&v); return v; }
Vec place() {
    float v[3];
    for (float &f : v) { int k = value(); f = (k & 0x3ffff) / (k & 0x40000 ? -16.f : 16.f); }
    return {v[0], v[1], v[2]};
}
Vec direction() { vec3_t v; ByteToDir(value(), v); return vec(v); }

void burst(const char *what, int large, Vec at, Vec normal) {
    char name[MAX_QPATH];
    if (!Q_stricmp(what, "grill")) what = "metal";
    if (!Q_stricmp(what, "gravel")) what = "stone";
    if (!Q_stricmp(what, "puddle")) what = "water";
    Com_sprintf(name, sizeof(name), "models/fx/bh_%s_%s.tik", what, large ? "hard" : "lite");
    effectAt(name, at, normal);
}

void explosion(bool rocket, Vec at) {
    vec3_t from = {at.x, at.y, at.z}, to = {at.x, at.y, at.z - 64};
    trace_t t;
    Vec up{0, 0, 1};
    playAlias(nullptr, rocket ? "bazooka_exp" : "grenade_explode", ENTITYNUM_NONE, at);
    if (SV_PointContents(from, -1) & MASK_WATER) { effectAt("models/fx/grenexp_water.tik", at, up); return; }
    SV_Trace(&t, from, vec3_origin, vec3_origin, to, ENTITYNUM_NONE, CONTENTS_SOLID, qfalse, qfalse);
    if (t.fraction < 1 && !t.startsolid) {
        char name[MAX_QPATH];
        up = vec(t.plane.normal);
        Vec ground = vec(t.endpos);
        const char *what = surfaceName(t.surfaceFlags);
        Com_sprintf(name, sizeof(name), "models/fx/grenexp_%s.tik", what);
        effectAt(name, ground + up, up);
        static const char *const hard[] = {"carpet", "gravel", "stone", "paper", "wood", "metal"};
        for (const char *h : hard) if (!strcmp(h, what)) { effectHole("blastmark", ground, up, 64 * (0.9f + 0.2f * chance()), chance() * 6.28f); break; }
        at = ground + up * 33;
    }
    effectAt(rocket ? "models/fx/bazookaexp_base.tik" : "models/fx/grenexp_base.tik", at, up);
}

void hit(Vec at, Vec normal, int large, const char *what) {
    if (!what) {
        Vec a = at + normal * 2, b = at - normal * 4;
        vec3_t from = {a.x, a.y, a.z}, to = {b.x, b.y, b.z};
        trace_t t;
        SV_Trace(&t, from, vec3_origin, vec3_origin, to, ENTITYNUM_NONE, MASK_SHOT, qfalse, qfalse);
        if (t.fraction == 1 || (t.surfaceFlags & SURF_SKY)) return;
        what = t.contents & CONTENTS_WATER ? "puddle" : surfaceName(t.surfaceFlags);
    }
    char name[32];
    Com_sprintf(name, sizeof(name), "snd_bh_%s", what);
    playAlias(nullptr, name, ENTITYNUM_NONE, at, large ? 1 : 0.75f);
    bool soft = !Q_stricmp(what, "foliage") || !Q_stricmp(what, "sand") || !Q_stricmp(what, "puddle") || !Q_stricmp(what, "gravel");
    Com_sprintf(name, sizeof(name), "bhole_%s", what);
    if (!soft) effectHole(name, at, normal, 2, 0);
    burst(what, large, at + normal, normal);
}

void bullet(Vec from, Vec to, int large, const Vec *barrel) {
    Vec way = to - from;
    float length = sqrtf(dot(way, way));
    if (length < 1) return;
    way = way * (1 / length);
    Vec end = to + way * 32;
    vec3_t a = {from.x, from.y, from.z}, b = {end.x, end.y, end.z};
    trace_t t;
    SV_Trace(&t, a, vec3_origin, vec3_origin, b, 0, CONTENTS_SOLID | CONTENTS_WATER, qfalse, qfalse);
    if (t.fraction < 1 && !t.startsolid && !(t.surfaceFlags & SURF_SKY))
        hit(vec(t.endpos), vec(t.plane.normal), large, t.contents & CONTENTS_WATER ? "puddle" : surfaceName(t.surfaceFlags));
    if (barrel) effectTracer(*barrel, t.fraction < 1 ? vec(t.endpos) : to);
    // it whistles when it passes close by
    for (int n = 0; n < playCount; ++n) {
        const playerState_t *ps = SV_GameClientNum(n);
        Vec ears{ps->origin[0], ps->origin[1], ps->origin[2] + ps->viewheight}, d = ears - from;
        float along = dot(d, way);
        if (along <= 128 || along >= length - 128) continue;
        Vec closest = from + way * along;
        d = closest - ears;
        if (dot(d, d) < 255 * 255) { playAlias(nullptr, "snd_b_zing", ENTITYNUM_NONE, closest); break; }
    }
}

// g_protocol of the demo is older than the message numbers of the source
int newNumber(int n) {
    static const int protocol = Cvar_Get("com_protocol", "", 0)->integer;
    return protocol >= PROTOCOL_MOHTA_MIN || n <= 10 ? n : n <= 13 ? n + 1 : n == 14 ? n : n + 3;
}

void messages() {
    int v;
    if (!MOH_NextMessageValue(&v)) return;      // the first one only says that messages follow
    static const bool speeds = Cvar_Get("com_protocol", "", 0)->integer >= PROTOCOL_MOHTA_MIN;
    auto speed = [&] { if (speeds && value()) value(); };
    do {
        int kind = newNumber(value());
        switch (kind) {
        case CGM_BULLET_1: case CGM_BULLET_2: case CGM_BULLET_NO_BARREL_1: case CGM_BULLET_NO_BARREL_2: {
            bool bright = kind == CGM_BULLET_1 || kind == CGM_BULLET_NO_BARREL_1;
            Vec barrel{0, 0, 0};
            if (bright) barrel = place();
            Vec from = place(), to = place();
            int large = value();
            speed();
            bullet(from, to, large, bright ? &barrel : nullptr);
            break;
        }
        case CGM_BULLET_3: case CGM_BULLET_4: {
            if (kind == CGM_BULLET_3) { place(); value(); }
            Vec from = place();
            int large = value();
            speed();
            for (int n = value(); n > 0; --n) bullet(from, place(), large, nullptr);
            break;
        }
        case CGM_BULLET_5: place(); place(); value(); speed(); break;
        case CGM_BULLET_6: case CGM_BULLET_7: case CGM_BULLET_8: case CGM_BULLET_9: case CGM_BULLET_10: case CGM_BULLET_11: {
            Vec at = place(), normal = direction();
            int large = value();
            if (kind == CGM_BULLET_8 || kind == CGM_BULLET_9) { playAlias(nullptr, "snd_bh_flesh", ENTITYNUM_NONE, at); burst("human_uniform", large, at, normal); }
            else hit(at, normal, large, kind == CGM_BULLET_6 ? nullptr : kind == CGM_BULLET_7 ? "stone" : kind == CGM_BULLET_10 ? "wood" : "metal");
            break;
        }
        case CGM_MELEE_IMPACT: { place(); Vec at = place(); hit(at, {0, 0, 1}, 0, nullptr); break; }
        case CGM_EXPLOSION_EFFECT_1: case CGM_EXPLOSION_EFFECT_2: case CGM_EXPLOSION_EFFECT_3: case CGM_EXPLOSION_EFFECT_4:
            explosion(kind == CGM_EXPLOSION_EFFECT_2, place());
            break;
        case CGM_MAKE_EFFECT_1: case CGM_MAKE_EFFECT_2: case CGM_MAKE_EFFECT_3: case CGM_MAKE_EFFECT_4:
        case CGM_MAKE_EFFECT_5: case CGM_MAKE_EFFECT_6: case CGM_MAKE_EFFECT_7: case CGM_MAKE_EFFECT_8: place(); direction(); break;
        case CGM_MAKE_CRATE_DEBRIS: case CGM_MAKE_WINDOW_DEBRIS: place(); value(); break;
        case CGM_HUDDRAW_SHADER: case CGM_HUDDRAW_STRING: case CGM_HUDDRAW_FONT: value(); while (value()) {} break;
        case CGM_HUDDRAW_ALIGN: value(); value(); value(); break;
        case CGM_HUDDRAW_RECT: value(); value(); value(); value(); value(); break;
        case CGM_HUDDRAW_VIRTUALSIZE: case CGM_HUDDRAW_ALPHA: value(); value(); break;
        case CGM_HUDDRAW_COLOR: value(); value(); value(); value(); break;
        case CGM_NOTIFY_HIT: case CGM_NOTIFY_KILL: break;
        default:
            printf("[moh] message %d is not known, the rest is left out\n", kind);
            while (MOH_NextMessageValue(&v)) {}
            return;
        }
    } while (MOH_NextMessageValue(&v) && v);
    while (MOH_NextMessageValue(&v)) {}         // empties the buffer
}

// ------------------------------------------------------- sounds of the server

// CS_SOUNDS: name of the file and a digit for "streamed"
const char *soundName(int index) {
    static char name[MAX_QPATH];
    Q_strncpyz(name, index > 0 && index < MAX_SOUNDS ? sv.configstrings[CS_SOUNDS + index] : "", sizeof(name));
    if (name[0]) name[strlen(name) - 1] = 0;
    return name;
}

void sounds() {
    // The server tells every player. Told to all, it sounds once.
    const client_t *one = &svs.clients[0];
    auto same = [](const server_sound_t &a, const server_sound_t &b) {
        return a.entity_number == b.entity_number && a.channel == b.channel && a.stop_flag == b.stop_flag && (a.stop_flag || a.sound_index == b.sound_index);
    };
    for (int n = 0; n < playCount; ++n) for (int i = 0; i < svs.clients[n].number_of_server_sounds; ++i) {
        const server_sound_t &s = svs.clients[n].server_sounds[i];
        bool told = false;
        for (int k = 0; n && k < one->number_of_server_sounds && !told; ++k) told = same(s, one->server_sounds[k]);
        if (told) continue;
        int entity = s.entity_number & ~S_FLAG_DO_CALLBACK;
        if (s.stop_flag) { soundStop(entity, s.channel); continue; }
#ifdef MOH_SOUNDLOG
        printf("[sound] server, %d: %s\n", entity, soundName(s.sound_index));
#endif
        soundStart(soundName(s.sound_index), {entity, s.channel, entity == ENTITYNUM_NONE ? vec(s.origin) : middle(SV_GentityNum(entity)), s.volume, s.min_dist, s.maxDist, s.pitch},
                   s.entity_number & S_FLAG_DO_CALLBACK);
    }
    for (int n = 0; n < playCount; ++n) svs.clients[n].number_of_server_sounds = 0;
    for (int i = 0; i < ge->num_entities; ++i) {
        const gentity_t *e = SV_GentityNum(i);
        if (!e->inuse || !e->s.loopSound || (e->r.svFlags & SVF_NOCLIENT)) continue;
        soundLoop(soundName(e->s.loopSound), {i, 0, middle(e), e->s.loopSoundVolume, e->s.loopSoundMinDist, e->s.loopSoundMaxDist, e->s.loopSoundPitch});
    }
}
}

// The texts to the voices stand with the names of the sounds (ubersound/uberdialog.scr).
static struct Words { uint32_t file; const char *text; } *words;
static int wordCount;

static void told(const char *file, const SoundPlace &place, uint32_t ms) {
    const uint32_t hash = nameHash(file);
    const playerState_t *ps = SV_GameClientNum(0);
    const Vec d = place.at - Vec{ps->origin[0], ps->origin[1], ps->origin[2]};
    if (partyOn() || dot(d, d) > place.farthest * place.farthest) return;
    for (int i = 0; i < wordCount; ++i) if (words[i].file == hash) { hudSubtitle(words[i].text, ms ? ms : 3000); return; }
}

void eventsInit() {
    const AliasList_t *names = Alias_GetGlobalList();
    for (int pass = 0; names && pass < 2; ++pass) {
        int n = 0;
        for (const AliasListNode_t *a = names->data_list; a; a = a->next) if (a->subtitle) { if (pass) words[n] = {nameHash(a->real_name), a->subtitle}; ++n; }
        if (!pass && (!n || !(words = static_cast<Words *>(malloc(n * sizeof(*words)))))) break;
        wordCount = n;
    }
    printf("[moh] %d subtitles\n", wordCount);
    soundTold = told;
}

void eventsReset() {
    int v;
    for (Later &l : later) l.count = 0;
    while (MOH_NextMessageValue(&v)) {}
    for (int n = 0; n < playCount; ++n) svs.clients[n].number_of_server_sounds = 0;
}

void eventExplosion(bool rocket, Vec at) { explosion(rocket, at); }

void eventsTick() {
#ifdef MOH_SOUNDLOG
    static bool told;
    if (!told) { told = true; AliasList_t *g = Alias_GetGlobalList(); printf("[sound] %d names\n", g ? g->num_in_list : -1); }
#endif
    Listeners ears = {{}, playCount};
    static struct { bool air; int landed; } feet[kPlayers];
    for (int n = 0; n < playCount; ++n) {
        const playerState_t *ps = SV_GameClientNum(n);
        bool camera = ps->pm_flags & PMF_CAMERA_VIEW;
        ears.ears[n] = {camera ? vec(ps->camera_origin) : Vec{ps->origin[0], ps->origin[1], ps->origin[2] + ps->viewheight}, camera ? ps->camera_angles[YAW] : ps->viewangles[YAW]};
        auto &f = feet[n];
        if (ps->pm_flags & PMF_SPECTATING) { f.air = false; continue; }
        if (f.air == bool(ps->walking)) {
            f.air = !ps->walking;
            if (!f.air || svs.time > f.landed) groundSound(f.air ? "snd_step_" : "snd_landing_", SV_GentityNum(n), 1, false);
            if (f.air) f.landed = svs.time + 200;
        }
    }
    sounds();
    animations(ears);
    messages();
    effectsTick();
    static const char *const moods[mood_totalnumber] = {nullptr, "normal", "action", "suspense", "mystery", "success", "failure", "surprise", "special", "aux1", "aux2", "aux3", "aux4", "aux5", "aux6", "aux7"};
    const playerState_t *ps = SV_GameClientNum(0);
    const char *track = sv.configstrings[CS_MUSIC];
    float loud = ps->music_volume < 0 ? 1 : ps->music_volume;           // -1: nothing said
    int mood = ps->current_music_mood;
    soundAround(track && *track && mood > 0 && mood < mood_totalnumber ? va("%s/%s", track, moods[mood]) : nullptr, loud);
    soundTick(ears.ears, ears.count, [](int entity) { return middle(SV_GentityNum(entity)); });
}
