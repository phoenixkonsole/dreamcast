#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "../../engine/mohaa/code/fgame/bg_public.h"
#include "moh_walk.h"
#include "moh_hud.h"
#include "moh_map.h"

namespace {
struct Step { float seconds, forward, side, up, yaw, pitch; int buttons; char command[80]; } steps[96];
int stepCount;
bool (*own)(const char *);
void (*ready)(bool);
float way[128][3];                      // of ": to"
int wayCount, wayAt;
float burst, rest;                      // of ": fight"

bool german(const gentity_t *e) {
    if (!e->inuse || !e->r.contents || (e->r.contents & CONTENTS_TRIGGER) || (e->s.renderfx & RF_DONTDRAW)) return false;
    const char *model = sv.configstrings[CS_MODELS + e->s.modelindex];
    return model && strstr(model, "human/") && strstr(model, "german");
}

// The middle of a near living German in sight. Only a few looks at a time: they take long.
bool enemy(Vec eye, Vec &at) {
    static int target, next;
    int looks = 3, count = ge->num_entities, begin = sv_maxclients->integer;
    vec3_t from = {eye.x, eye.y, eye.z};
    auto look = [&](int i, float &best) {
        const gentity_t *e = SV_GentityNum(i);
        if (i < begin || !german(e)) return false;
        vec3_t to = {(e->r.absmin[0] + e->r.absmax[0]) / 2, (e->r.absmin[1] + e->r.absmax[1]) / 2, e->r.absmin[2] + (e->r.absmax[2] - e->r.absmin[2]) * 0.7f};
        float d = DistanceSquared(from, to);
        if (d >= best) return false;
        --looks;
        if (!CM_BoxSightTrace(from, to, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_FENCE, qfalse)) return false;
        trace_t t;
        SV_Trace(&t, from, vec3_origin, vec3_origin, to, 0, MASK_SHOT & ~CONTENTS_TRIGGER, qfalse, qfalse);
        if (t.fraction < 1 && t.entityNum != i) return false;
        best = d;
        at = {to[0], to[1], to[2]};
        return true;
    };
    float best = 2600 * 2600;
    if (!look(target, best)) target = 0;
    for (int i = 0; i < count && looks > 0; ++i) {
        if (++next >= count) next = begin;
        if (next != target && look(next, best)) target = next;
    }
    return target != 0;
}

// Turns like a hand at the stick.
void turnTo(Vec eye, Vec at, float &yaw, float &pitch, float seconds, float quick, float &off) {
    const playerState_t *ps = SV_GameClientNum(0);
    vec3_t d = {at.x - eye.x, at.y - eye.y, at.z - eye.z}, a;
    vectoangles(d, a);
    float y = AngleNormalize180(a[YAW] - SHORT2ANGLE(ps->delta_angles[YAW]) - yaw), p = AngleNormalize180(a[PITCH] - SHORT2ANGLE(ps->delta_angles[PITCH]) - pitch);
    off = sqrtf(y * y + p * p);
    float part = fminf(1, quick * seconds), most = 200 * seconds;
    yaw += Com_Clamp(-most, most, y * part);
    pitch += Com_Clamp(-most, most, p * part);
}

}

int (*walkRoute)(const float *from, const float *to, float (*points)[3], int most);
bool (*walkFind)(const char *name, float *at, float *health);
bool walkFilm;
static float yaw, pitch, past;
static int step, kept, deaths;
void walkAnew() { yaw = pitch = past = 0; step = kept; wayCount = 0; }
void walkKept() { kept = step; }

PlayInput walkInput(float seconds) {
    static float shooting, still, dead;
    if (step == stepCount) return {0, 0, 0, yaw, pitch, 0};
    const Step &s = steps[step];
    if (playCount == 1 && SV_GameClientNum(0)->stats[STAT_HEALTH] <= 0) {        // START: back to the last checkpoint, and on from there
        if (dead == 0) printf("[moh] death %d in step %d at %d s, the checkpoint was in step %d\n", ++deaths, step, svs.time / 1000, kept);
        dead += seconds;
        if (dead > 3) { dead = 0.01f; if (own) own("menu 1"); }
        return {0, 0, 0, yaw, pitch, 0};
    }
    dead = 0;
    static int said = -1;
    if (deaths != said && step == kept && past > 0.5f) { said = deaths; printf("[moh] on with health %d\n", SV_GameClientNum(0)->stats[STAT_HEALTH]); }
    if (past == 0 && s.command[0]) {
        const playerState_t *ps = SV_GameClientNum(0);
        if (sscanf(s.command, "view %f %f", &yaw, &pitch) == 2) {
            yaw -= SHORT2ANGLE(ps->delta_angles[YAW]);
            pitch -= SHORT2ANGLE(ps->delta_angles[PITCH]);
        } else {
            if (!strcmp(s.command, "film")) walkFilm = true;
            else if (!strncmp(s.command, "fight ", 6)) { burst = rest = 0; sscanf(s.command + 6, "%f %f", &burst, &rest); }
            else if (!strncmp(s.command, "go ", 3) || !strcmp(s.command, "run") || !strncmp(s.command, "look ", 5) || !strncmp(s.command, "to ", 3) || !strncmp(s.command, "press ", 6) || !strncmp(s.command, "shoot ", 6)) wayCount = 0;
            else if (!strncmp(s.command, "server ", 7)) { Cbuf_AddText(s.command + 7); Cbuf_AddText("\n"); }
            else if (!own || !own(s.command)) { Cmd_TokenizeString(s.command); ge->ClientCommand(SV_GentityNum(0)); }
        }
    }
    yaw += s.yaw * seconds;
    pitch += s.pitch * seconds;
    past += seconds;
    PlayInput in = {s.forward, s.side, s.up, 0, 0, unsigned(s.buttons)};
    const bool run = !strcmp(s.command, "run");
    const playerState_t *me = SV_GameClientNum(0);
    Vec eye{me->origin[0], me->origin[1], me->origin[2] + me->viewheight}, at;
    float x, y, z, off;
    static bool foe;
    static Vec seen;
    static int looked;
    if (looked != svs.time) { looked = svs.time; foe = burst > 0 && enemy(eye, seen); }
    at = seen;
    if (foe) {
        turnTo(eye, at, yaw, pitch, seconds, 7, off);
        shooting += seconds;
        if (off < 4 && fmodf(shooting, burst + rest) < burst) in.buttons |= BUTTON_ATTACKLEFT;
    }
    if (sscanf(s.command, "look %f %f %f", &x, &y, &z) == 3 && !foe) turnTo(eye, {x, y, z}, yaw, pitch, seconds, 3, off);
    if (sscanf(s.command, "go %f %f", &x, &y) == 2) {
        float dx = x - eye.x, dy = y - eye.y, far = sqrtf(dx * dx + dy * dy), a = me->viewangles[YAW] * float(M_PI) / 180;
        if (far < 40) past = s.seconds;
        if (!foe && far > 60) turnTo(eye, {x, y, eye.z}, yaw, pitch, seconds, 3, off);
        in.forward = (dx * cosf(a) + dy * sinf(a)) / (far + 1);
        in.side = (dx * sinf(a) - dy * cosf(a)) / (far + 1);
        still = me->velocity[0] * me->velocity[0] + me->velocity[1] * me->velocity[1] < 900 ? still + seconds : 0;
        if (still > 0.4f) in.up = 1;
        if (still > 0.6f) still = 0;
    }
    if (sscanf(s.command, "press %f %f %f", &x, &y, &z) == 3) {
        turnTo(eye, {x, y, z}, yaw, pitch, seconds, 5, off);
        if (off < 5 && fmodf(past, 1) < 0.3f) in.buttons |= BUTTON_USE;
    }
    float goal[3], health;
    const bool shoot = !strncmp(s.command, "shoot ", 6);
    bool go = !strncmp(s.command, "to ", 3), known = false;
    if (go) known = sscanf(s.command + 3, "%f %f %f", goal, goal + 1, goal + 2) == 3 || walkFind(s.command + 3, goal, &health);
    if (shoot) {
        known = walkFind(s.command + 6, goal, &health);
        if (past <= seconds) printf("[moh] %s: health %d, ammunition %d\n", s.command, known ? int(health) : -1, me->stats[STAT_CLIPAMMO] + me->stats[STAT_AMMO]);
        if (!known || health <= 0) { printf("[moh] %s: destroyed, ammunition %d\n", s.command, me->stats[STAT_CLIPAMMO] + me->stats[STAT_AMMO]); past = s.seconds; }
        else {
            trace_t t;
            vec3_t from = {eye.x, eye.y, eye.z}, small = {-6, -6, -6}, big = {6, 6, 6};
            SV_Trace(&t, from, small, big, goal, 0, MASK_SHOT & ~CONTENTS_TRIGGER, qfalse, qfalse);
            go = Distance(t.endpos, goal) > 220 || Distance(from, goal) > 2600;
            if (!go) {
                turnTo(eye, {goal[0], goal[1], goal[2]}, yaw, pitch, seconds, 5, off);
                if (off < 1 && fmodf(past, 1) < 0.3f) in.buttons |= BUTTON_ATTACKLEFT;
            }
        }
    }
    if (go && past < s.seconds) {
        static float lost, best;
        const float left = known ? hypotf(goal[0] - eye.x, goal[1] - eye.y) : 0;
        if (!wayCount || lost > 3) {
            if (wayCount) printf("[moh] stuck at %d %d %d, on the way to %d %d %d\n", int(eye.x), int(eye.y), int(me->origin[2]), int(way[wayAt][0]), int(way[wayAt][1]), int(way[wayAt][2]));
            lost = wayAt = 0;
            best = 1e9f;
            wayCount = known ? walkRoute(me->origin, goal, way, 127) : 0;
            if (!wayCount) { printf("[moh] no way: %s\n", s.command); past = s.seconds; }
            else { VectorCopy(goal, way[wayCount]); ++wayCount; }
        }
        auto far = [&](int i) { return hypotf(way[i][0] - eye.x, way[i][1] - eye.y); };
        while (wayCount && wayAt < wayCount - 1 && far(wayAt) < 28) { ++wayAt; best = 1e9f; }
        if (left < 40) past = s.seconds;
        else if (wayCount) {
            const float *p = way[wayAt], dx = p[0] - eye.x, dy = p[1] - eye.y, d = hypotf(dx, dy) + 1, a = me->viewangles[YAW] * float(M_PI) / 180;
            if (d < best - 4) { best = d; lost = 0; } else lost += seconds;
            if (!foe) turnTo(eye, {p[0], p[1], eye.z + (p[2] - me->origin[2]) * 0.5f}, yaw, pitch, seconds, 6, off);
            in.forward = (dx * cosf(a) + dy * sinf(a)) / d;
            in.side = (dx * sinf(a) - dy * cosf(a)) / d;
            in.buttons |= BUTTON_RUN;
            if (lost > 0.5f) {                          // a door or a step
                if (fmodf(lost, 1) < 0.3f) in.buttons |= BUTTON_USE;
                if (fmodf(lost, 1) > 0.6f) in.up = 1;
            }
        }
    }
    if (me->pm_flags & PMF_TURRET && strncmp(s.command, "press", 5)) in.buttons = fmodf(past, 1) < 0.3f ? BUTTON_USE : 0;     // off the machine gun again
    in.yaw = yaw;
    in.pitch = pitch;
    if (run) in = walkOther(0, seconds);
    if (past >= s.seconds) {
        past = 0;
        ++step;
        if (!walkFilm) printf("[moh] place %d at %d %d %d turned %d %d\n", step, int(me->origin[0]), int(me->origin[1]), int(me->origin[2]), int(me->viewangles[YAW]), int(me->viewangles[PITCH]));
        if (ready) ready(step == stepCount);
    }
    return in;
}

// A side and a weapon for everybody: allies and axis in turns, rifle, submachine gun, ...
unsigned walkButtons(int player) {
    static int calls[kPlayers];
    const int n = ++calls[player];
    if (n % 20 || n > 300) return 0;
    const int step = n / 20, side = player & 1;
    if (step <= side) return HUD_DOWN;
    if (step == side + 1) return HUD_YES;
    if (step <= side + 1 + player) return HUD_DOWN;
    return step == side + 2 + player ? HUD_YES : 0;
}

PlayInput walkOther(int player, float seconds) {
    static struct { float yaw, pitch, past; Vec last; } all[kPlayers];
    auto &w = all[player];
    const playerState_t *me = SV_GameClientNum(player);
    PlayInput in = {1, 0, 0, 0, 0, BUTTON_RUN};
    w.past += seconds;
    Vec eye{me->origin[0], me->origin[1], me->origin[2] + me->viewheight};
    int foe = -1;
    for (int n = 0; n < playCount && foe < 0; ++n) {
        const playerState_t *o = SV_GameClientNum(n);
        if (n == player || o->stats[STAT_HEALTH] <= 0 || o->pm_flags & PMF_SPECTATING) continue;
        vec3_t from = {eye.x, eye.y, eye.z}, to = {o->origin[0], o->origin[1], o->origin[2] + 50};
        if (DistanceSquared(from, to) < 2000 * 2000 && CM_BoxSightTrace(from, to, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, qfalse)) foe = n;
    }
    if (foe >= 0) {
        const playerState_t *o = SV_GameClientNum(foe);
        vec3_t d = {o->origin[0] - eye.x, o->origin[1] - eye.y, o->origin[2] + 50 - eye.z}, a;
        vectoangles(d, a);
        w.yaw += AngleNormalize180(a[YAW] - SHORT2ANGLE(me->delta_angles[YAW]) - w.yaw) * fminf(1, 6 * seconds);
        w.pitch += AngleNormalize180(a[PITCH] - SHORT2ANGLE(me->delta_angles[PITCH]) - w.pitch) * fminf(1, 6 * seconds);
        in.forward = 0;
    } else if (w.past > 0.5f) {
        const float dx = eye.x - w.last.x, dy = eye.y - w.last.y;
        if (dx * dx + dy * dy < 30 * 30) w.yaw += 70 + 25 * player;         // a wall
        w.last = eye;
        w.past = 0;
    }
    if (me->stats[STAT_HEALTH] <= 0 || me->pm_flags & PMF_SPECTATING || foe >= 0) in.buttons |= svs.time / 200 & 1 ? BUTTON_ATTACKLEFT : 0;
    in.yaw = w.yaw;
    in.pitch = w.pitch;
    return in;
}

void walkLoad(FILE *f, bool (*platform)(const char *), void (*after)(bool)) {
    char text[128];
    Step s = {};
    own = platform;
    ready = after;
    while (stepCount < 96 && fgets(text, sizeof(text), f)) {
        text[strcspn(text, "\r\n")] = 0;
        if (text[0] == ':') { Q_strncpyz(s.command, text + 2, sizeof(s.command)); continue; }
        if (sscanf(text, "%f %f %f %f %f %f %d", &s.seconds, &s.forward, &s.side, &s.up, &s.yaw, &s.pitch, &s.buttons) != 7) break;
        steps[stepCount++] = s;
        s.command[0] = 0;
    }
}
