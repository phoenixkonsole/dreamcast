// GPL 2 or later, like the engine. After cg_commands.cpp and cg_tempmodels.cpp.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "../../engine/mohaa/code/tiki/tiki_files.h"
#include "../../engine/mohaa/code/tiki/tiki_shared.h"
#include "../../engine/mohaa/code/tiki/tiki_cache.h"
#include "../../engine/mohaa/code/tiki/tiki_anim.h"
#include "../../engine/mohaa/code/tiki/tiki_tag.h"
#include "moh_effects.h"
#include "moh_view.h"
#include "moh_draw.h"
#include "moh_play.h"

namespace {
enum { FADE = 1, LIT = 2, COLLIDE = 4, ALIGN = 8, ROLLS = 16, SPHERE = 32, CIRCLE = 64, INWARD = 128, CONE = 256, RADIAL = 512, ALONG = 1024,
       CLAMP = 2048, VARY = 4096, ROLL_SET = 8192, SWELLS = 16384 };
constexpr int kParticles = 320, kEmitters = 40, kHoles = 48, kTexts = 80;
constexpr float kDetail = 0.6f, kFar = 5000;

struct Range { float base, more; };
struct Spawn {                                              // what stands in a block
    int16_t what[4];                                        // number of a sprite, or -1 - number of a text
    int choices, flags, count;
    float life, lifeMore, scaleMin, scaleMax, scaleRate, alpha, fadeDelay, fadeIn, velocity, radius, cone, friction, bounce, rate, delay, nearest, farthest;
    float colour[3], accel[3], radial[3], low[3], high[3];
    Range offset[3], along[3], speed[3], roll, turning;
};
struct Particle {
    Vec at, v, accel, dir;
    float born, life, scale, grows, friction, fadeDelay, fadeIn, roll, turning, bounce, low, high;
    int16_t sprite, flags;
    uint8_t colour[3], alpha;
    bool near, used;
    signed char who;
} *particles;
struct Emitter { int16_t entity, tag; const dtiki_t *tiki; uint32_t name; float due; bool on; Spawn spawn; } *emitters;
struct Hole { Vec corner[4]; uint32_t colour; int16_t sprite; bool used; } holes[kHoles];
struct Text { uint32_t name; const char *start; } texts[kTexts];
struct Trace { Vec from, to; float born, life; } tracers[16];

const Map *map;
int textCount, nextParticle, nextHole, nextTracer, tracerSprite;
Spawn block;
Source source, elsewhere;                                   // elsewhere: a weapon in the eyes of the others
bool twice;
Emitter *target;                                            // the open block belongs to an emitter
enum State { NONE, SPAWN, EMIT, IGNORE } state;
int depth;                                                  // of texts in texts

float seconds() { return svs.time * 0.001f; }
float chance() { return (rand() & 0x7fff) / 32768.f; }
float pick(const Range &r) { return r.base + r.more * chance(); }
Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec unit(Vec v) { float l = sqrtf(dot(v, v)); return l > 1e-6f ? v * (1 / l) : Vec{1, 0, 0}; }
void ranges(const char *const *a, int n, Range *to, int count) {
    int i = 0;
    for (int k = 0; k < count && i < n; ++k) {
        const char *w = a[i++];
        float v = i < n ? atof(a[i]) : 0;
        if (!Q_stricmp(w, "crandom")) { to[k] = {-v, 2 * v}; ++i; }
        else if (!Q_stricmp(w, "random")) { to[k] = {0, v}; ++i; }
        else if (!Q_stricmp(w, "range")) { to[k] = {v, i + 1 < n ? float(atof(a[i + 1])) : 0}; i += 2; }
        else to[k] = {float(atof(w)), 0};
    }
}

int textOf(const char *name) {
    uint32_t h = nameHash(name);
    for (int i = 0; i < textCount; ++i) if (texts[i].name == h) return i;
    return -1;
}

void clear(Spawn &s) {
    s = {};
    s.count = 1;
    s.life = 1;
    s.scaleMin = s.scaleMax = s.alpha = 1;
    s.bounce = 0.3f;
    s.rate = 0.1f;
    s.farthest = kFar;
    for (float &c : s.colour) c = 1;
}

void property(Spawn &s, const char *const *a, int n) {
    const char *w = a[0];
    auto is = [&](const char *name) { return !Q_stricmp(w, name); };
    auto f = [&](int i) { return i < n ? float(atof(a[i])) : 0.f; };
    auto three = [&](float *to) { for (int i = 0; i < 3; ++i) to[i] = f(i + 1); };
    if (is("model")) {
        for (int i = 1; i < n && s.choices < 4; ++i) {
            int text = strstr(a[i], ".tik") ? textOf(a[i]) : -1, sprite = text < 0 ? map->sprite(a[i]) : -1;
            if (text >= 0) s.what[s.choices++] = int16_t(-1 - text);
            else if (sprite >= 0) s.what[s.choices++] = int16_t(sprite);
        }
    } else if (is("count")) s.count = atoi(n > 1 ? a[1] : "1");
    else if (is("life")) { s.life = f(1); s.lifeMore = f(2); if (n > 1 && !Q_stricmp(a[1], "autocalc")) s.life = 1; }
    else if (is("scale")) s.scaleMin = s.scaleMax = f(1);
    else if (is("scalemin")) { s.scaleMin = f(1); if (s.scaleMax < s.scaleMin) s.scaleMax = s.scaleMin; }
    else if (is("scalemax")) s.scaleMax = f(1);
    else if (is("scalerate")) s.scaleRate = f(1);
    else if (is("scaleupdown")) s.flags |= SWELLS;
    else if (is("alpha")) s.alpha = f(1);
    else if (is("color")) { three(s.colour); if (n > 4) s.alpha *= f(4); }
    else if (is("varycolor")) s.flags |= VARY;
    else if (is("fade")) s.flags |= FADE;
    else if (is("fadedelay")) { s.flags |= FADE; s.fadeDelay = f(1); }
    else if (is("fadein")) s.fadeIn = f(1);
    else if (is("velocity")) s.velocity = f(1);
    else if (is("accel")) three(s.accel);
    else if (is("friction")) s.friction = f(1);
    else if (is("radialvelocity")) { three(s.radial); s.radial[2] -= s.radial[1]; s.flags |= RADIAL; }
    else if (is("randvel")) ranges(a + 1, n - 1, s.speed, 3);
    else if (is("randvelaxis")) { s.flags |= ALONG; ranges(a + 1, n - 1, s.speed, 3); }
    else if (is("offset")) ranges(a + 1, n - 1, s.offset, 3);
    else if (is("offsetalongaxis")) ranges(a + 1, n - 1, s.along, 3);
    else if (is("angles")) { Range r[3] = {}; ranges(a + 1, n - 1, r, 3); s.roll = r[2]; }
    else if (is("avelocity")) { Range r[3] = {}; ranges(a + 1, n - 1, r, 3); s.turning = r[2]; }
    else if (is("randomroll")) s.flags |= ROLLS;
    else if (is("radius")) s.radius = f(1);
    else if (is("sphere")) s.flags |= SPHERE;
    else if (is("inwardsphere")) { s.flags |= INWARD; if (n > 1) s.radius = f(1); }
    else if (is("circle")) s.flags |= CIRCLE;
    else if (is("cone")) { s.flags |= CONE; s.cone = f(1); s.radius = f(2); }
    else if (is("align") || is("alignstretch")) s.flags |= ALIGN;
    else if (is("spritegridlighting")) s.flags |= LIT;
    else if (is("collision")) s.flags |= COLLIDE;
    else if (is("bouncefactor")) s.bounce = f(1);
    else if (is("spawnrate")) s.rate = f(1) > 0 ? 1 / f(1) : 1;
    else if (is("spawnrange")) { s.farthest = f(1) > f(2) ? f(1) : f(2); s.nearest = f(1) > f(2) ? f(2) : f(1); }
    else if (is("clampvel")) { s.flags |= CLAMP; for (int i = 0; i < 3; ++i) { s.low[i] = f(1 + 2 * i); s.high[i] = f(2 + 2 * i); } }
    else if (is("startoff") && target) target->on = false;
}

// Squared distance to the closest player, a scope brings it nearer.
float awayFrom(Vec at) {
    float best = 1e12f;
    for (int n = 0; n < playCount; ++n) {
        const playerState_t *ps = SV_GameClientNum(n);
        Vec d = at - Vec{ps->origin[0], ps->origin[1], ps->origin[2] + ps->viewheight};
        float zoom = ps->fov / 80;
        best = fminf(best, dot(d, d) * zoom * zoom);
    }
    return best;
}

void runText(int number, const Source &from);

void spawn(const Spawn &s, const Source &o, int count, float age) {
    float distance = awayFrom(o.at);
    if (!s.choices || distance > s.farthest * s.farthest || distance < s.nearest * s.nearest) return;
    if (count > 1) count = int(count * kDetail + 0.5f);
    if (count < 1) count = 1;
    float light[3] = {255, 255, 255}, size = o.scale;
    if (s.flags & LIT) map->lightAt(o.at, light);
    for (int n = 0; n < count; ++n) {
        int what = s.what[s.choices > 1 ? rand() % s.choices : 0];
        Vec at = o.at, ahead = o.axis[0];
        if (s.flags & SPHERE) ahead = Vec{chance() * 2 - 1, chance() * 2 - 1, chance() * 2 - 1};
        else if (s.flags & CIRCLE) {
            float a = (count == 1 ? chance() : float(n) / count) * 2 * float(M_PI);
            if (s.radius) { ahead = o.axis[1] * cosf(a) + o.axis[2] * sinf(a); at = at + ahead * (s.radius * size); }
        } else if (s.flags & CONE) {
            float h = chance(), r = chance(), a = chance() * 2 * float(M_PI);
            if (h < r) h = r;
            at = at + o.axis[0] * (h * s.cone) + o.axis[1] * (cosf(a) * s.radius) + o.axis[2] * (sinf(a) * s.radius);
        } else if (s.radius) {
            Vec d = unit({chance() * 2 - 1, chance() * 2 - 1, chance() * 2 - 1});
            if (s.flags & INWARD) d = d * chance();
            at = at + d * (s.radius * size);
            ahead = s.flags & INWARD ? d * -1 : d;
        }
        at = at + Vec{pick(s.offset[0]), pick(s.offset[1]), pick(s.offset[2])} * size;
        at = at + (o.axis[0] * pick(s.along[0]) + o.axis[1] * pick(s.along[1]) + o.axis[2] * pick(s.along[2])) * size;
        Vec v = ahead * (s.velocity * size);
        if (s.flags & RADIAL) {
            Vec d = at - o.at;
            float length = sqrtf(dot(d, d));
            v = length > 0 ? d * (s.radial[0] + (s.radial[1] + s.radial[2] * chance()) / length) : Vec{0, 0, 0};
        }
        Vec more{pick(s.speed[0]) * size, pick(s.speed[1]) * size, pick(s.speed[2]) * size};
        v = v + (s.flags & ALONG ? o.axis[0] * more.x + o.axis[1] * more.y + o.axis[2] * more.z : more);
        if (what < 0) {
            Source inner = o;
            inner.at = at;
            if (dot(v, v) > 1 && s.flags & ALIGN) inner.axis[0] = unit(v);
            inner.scale = size * (s.scaleMin + (s.scaleMax - s.scaleMin) * chance());
            runText(-1 - what, inner);
            continue;
        }
        Particle *p = nullptr;                              // a free one, or the next in turn
        for (int k = 0; k < kParticles; ++k) if (!particles[(nextParticle + k) % kParticles].used) { p = &particles[(nextParticle + k) % kParticles]; break; }
        if (!p) p = &particles[nextParticle];
        nextParticle = (int(p - particles) + 1) % kParticles;
        float scale = (s.scaleMin + (s.scaleMax - s.scaleMin) * chance()) * size, vary = s.flags & VARY ? 0.8f + 0.2f * chance() : 1;
        *p = {at + v * age, v, {s.accel[0], s.accel[1], s.accel[2]}, o.axis[0], seconds() - age + s.delay, s.life + s.lifeMore * chance(), scale, scale * s.scaleRate,
              s.friction, s.fadeDelay, s.fadeIn, pick(s.roll), pick(s.turning), s.bounce, 0, 0, int16_t(what), int16_t(s.flags), {}, 0, o.near, true, o.who};
        if (s.flags & CLAMP) { p->low = s.low[2]; p->high = s.high[2]; }
        for (int k = 0; k < 3; ++k) { float c = s.colour[k] * vary * light[k]; p->colour[k] = uint8_t(c < 0 ? 0 : c > 255 ? 255 : c); }
        p->alpha = uint8_t(s.alpha < 0 ? 0 : s.alpha > 1 ? 255 : s.alpha * 255);
    }
}

// the commands inside of an effect, also of one inside of another
bool command(const char *const *a, int n, Emitter *(*emitter)(const char *name, int tag)) {
    auto is = [&](const char *name) { return !Q_stricmp(a[0], name); };
    if (state != NONE) {
        if (is("(")) return true;
        if (is(")")) {
            if (state == SPAWN) {
                Spawn s = block;
                Source o = source, other = elsewhere;
                bool both = twice;
                state = NONE;
                twice = false;
                spawn(s, o, s.count, 0);
                if (both) spawn(s, other, s.count, 0);
            }
            state = NONE;
            target = nullptr;
            return true;
        }
        if (state != IGNORE) property(state == EMIT ? target->spawn : block, a, n);
        return true;
    }
    float delay = 0;
    if (is("sfx") && n > 1) { ++a; --n; }
    else if ((is("delayedsfx") || is("commanddelay")) && n > 2) { delay = atof(a[1]); a += 2; n -= 2; }
    bool tag = is("tagspawn") || is("tagspawnlinked") || is("tagemitter");
    if (is("originspawn") || is("tagspawn") || is("tagspawnlinked")) {
        clear(block);
        block.delay = delay;
        state = SPAWN;
        if (tag && n > 1 && !viewTag(source, a[1])) state = IGNORE;
        if (tag && n > 1 && twice) twice = viewTag(elsewhere, a[1]);
        return true;
    }
    if ((is("originemitter") || is("tagemitter")) && n > (tag ? 2 : 1)) {
        target = emitter ? emitter(a[tag ? 2 : 1], tag ? TIKI_Tag_NameToNum(source.tiki, a[1]) : -1) : nullptr;
        state = target ? EMIT : IGNORE;
        return true;
    }
    if (is("blockdlight") || is("tagbeamspawn") || is("originbeamspawn") || is("tagbeamemitter") || is("originbeamemitter")) { state = IGNORE; return true; }
    if (is("emitteron") || is("emitteroff")) {
        uint32_t name = nameHash(n > 1 ? a[1] : "");
        for (int i = 0; i < kEmitters; ++i) if (emitters[i].tiki && emitters[i].entity == source.entity && emitters[i].name == name) { emitters[i].on = is("emitteron"); emitters[i].due = seconds(); }
        return true;
    }
    return is("tagdlight") || is("origindlight") || is("dlight");
}

void runText(int number, const Source &from) {
    if (depth > 2) return;
    ++depth;
    Source before = source;
    bool wasTwice = twice;
    twice = false;
    State wasOpen = state;
    Spawn was = block;
    source = from;
    state = NONE;
    for (const char *at = texts[number].start; *at && *at != '\n';) {
        char line[160];
        const char *args[16];
        int count = 0, length = 0;
        while (at[length] && at[length] != '\n' && length < 159) { line[length] = at[length]; ++length; }
        line[length] = 0;
        at += length;
        while (*at && *at != '\n') ++at;
        if (*at) ++at;
        for (char *w = strtok(line, " "); w && count < 16; w = strtok(nullptr, " ")) args[count++] = w;
        if (count) command(args, count, nullptr);
    }
    source = before;
    twice = wasTwice;
    state = wasOpen;
    block = was;
    --depth;
}

Emitter *newEmitter(const char *name, int tag) {
    uint32_t h = nameHash(name);
    Emitter *free = nullptr;
    for (int i = 0; i < kEmitters; ++i) {
        Emitter &e = emitters[i];
        if (e.tiki && e.entity == source.entity && e.name == h) { free = &e; break; }
        if (!e.tiki && !free) free = &e;
    }
    if (!free) return nullptr;
    free->entity = int16_t(source.entity);
    free->tag = int16_t(tag);
    free->tiki = source.tiki;
    free->name = h;
    free->due = seconds();
    free->on = true;
    clear(free->spawn);
    return free;
}
}

bool effectsInit(const Map &m) {
    map = &m;
    particles = static_cast<Particle *>(calloc(kParticles, sizeof(Particle)));
    emitters = static_cast<Emitter *>(calloc(kEmitters, sizeof(Emitter)));
    tracerSprite = m.sprite("tracer");
    for (const char *at = m.effects.data; *at && textCount < kTexts;) {     // "hash", lines, an empty line
        texts[textCount].name = strtoul(at, nullptr, 16);
        at = strchr(at, '\n');
        if (!at) break;
        texts[textCount++].start = at + 1;
        at = strstr(at, "\n\n");
        if (!at) break;
        at += 2;
    }
    printf("[moh] %d effects, %d small pictures\n", textCount, int(m.sprites.count));
    return particles && emitters;
}

bool effectCommand(int entity, const char *const *args, int count) {
    if (state == NONE) {
        const char *w = args[0];
        if (!strstr(w, "spawn") && !strstr(w, "emitter") && !strstr(w, "light") && !strstr(w, "sfx") && strcmp(w, "commanddelay")) return false;
        if (!strcmp(w, "commanddelay")) w = count > 2 ? args[2] : "";
        if (!viewPlace(entity, source)) { source.tiki = nullptr; state = strstr(w, "spawn") || strstr(w, "blockd") || (strstr(w, "emitter") && !strstr(w, "emittero")) ? IGNORE : NONE; return true; }
        source.entity = entity;
        twice = source.near && viewPlace(entity, elsewhere, true);
    }
    return command(args, count, newEmitter);
}

void effectAt(const char *name, Vec at, Vec normal) {
    int number = textOf(name);
    if (number < 0) return;
    Vec side = unit(cross(fabsf(normal.z) > 0.9f ? Vec{0, 1, 0} : Vec{0, 0, 1}, normal));
    runText(number, {ENTITYNUM_NONE, nullptr, {normal, side, cross(normal, side)}, at, 1, false});
}

void effectHole(const char *name, Vec at, Vec normal, float radius, float turn) {
    int sprite = map->sprite(name);
    if (sprite < 0) return;
    Vec side = unit(cross(fabsf(normal.z) > 0.9f ? Vec{0, 1, 0} : Vec{0, 0, 1}, normal)), up = cross(normal, side);
    float c = cosf(turn) * radius, s = sinf(turn) * radius;
    Vec x = side * c + up * s, y = up * c - side * s;
    at = at + normal * 0.25f;
    float light[3];
    map->lightAt(at + normal * 8, light);
    uint32_t colour = 0xff;
    for (float l : light) colour = colour << 8 | uint32_t(l > 255 || map->sprites[sprite].kind == SPRITE_FILTER ? 255 : l);
    holes[nextHole] = {{at - x + y, at + x + y, at - x - y, at + x - y}, colour, int16_t(sprite), true};
    nextHole = (nextHole + 1) % kHoles;
}

void effectTracer(Vec from, Vec to) {
    Vec way = to - from;
    float length = sqrtf(dot(way, way));
    if (length < 150) return;
    tracers[nextTracer] = {from, to, seconds(), fmaxf(length / 12000, 0.05f)};
    nextTracer = (nextTracer + 1) % 16;
}

void effectsTick() {
    float now = seconds();
    for (int i = 0; i < kEmitters; ++i) {
        Emitter &e = emitters[i];
        if (!e.tiki) continue;
        gentity_t *g = SV_GentityNum(e.entity);
        if (!g->inuse || g->tiki != e.tiki) { e.tiki = nullptr; continue; }
        if (!e.on || e.due > now) continue;
        Source o;
        if (!viewSees(e.entity)) { e.due = now; continue; }
        if (!viewPlace(e.entity, o) || (e.tag >= 0 && !viewTag(o, TIKI_Tag_NumToName(g->tiki, e.tag)))) { e.due = now; continue; }
        float each = e.spawn.rate / kDetail;
        for (int n = 0; n < 8 && e.due <= now; ++n, e.due += each) spawn(e.spawn, o, 1, now - e.due);
        if (e.due <= now) e.due = now + each;
    }
}

void effectsDraw(int player, const Vec camera[3], Vec eye, float passed) {
    static float now;
    float server = seconds();
    now += passed;                                          // the server only counts in steps
    if (now < server - 0.01f || now > server + 0.1f) now = server;
    for (const Hole &h : holes) if (h.used) {
        Vec d = h.corner[0] - eye;
        if (dot(d, d) < 1500 * 1500) drawSprite(map->sprites[h.sprite], h.corner, h.colour, false, 1.002f);
    }
    for (int i = 0; i < kParticles; ++i) {
        Particle &p = particles[i];
        if (!p.used) continue;
        float age = now - p.born;
        if (age < 0) continue;
        if (age > p.life || p.scale <= 0) { p.used = false; continue; }
        Vec next = p.at + p.v * passed;
        p.v = p.v + p.accel * passed;
        if (p.friction) p.v = p.v * fmaxf(0, 1 - p.friction * passed);
        if (p.flags & CLAMP) p.v.z = fmaxf(p.low, fminf(p.high, p.v.z));
        if (passed > 0 && p.flags & COLLIDE && p.accel.z < -100 && ((i ^ svs.time / 50) & 1)) {   // smoke does not need it
            trace_t t;
            vec3_t from = {p.at.x, p.at.y, p.at.z}, to = {next.x, next.y, next.z};
            SV_Trace(&t, from, vec3_origin, vec3_origin, to, ENTITYNUM_NONE, CONTENTS_SOLID, qfalse, qfalse);
            if (t.fraction < 1) {
                Vec n{t.plane.normal[0], t.plane.normal[1], t.plane.normal[2]};
                next = Vec{t.endpos[0], t.endpos[1], t.endpos[2]} + n * 0.5f;
                p.v = (p.v - n * (2 * dot(p.v, n))) * p.bounce;
                p.turning *= -p.bounce;
                if (n.z > 0 && p.v.z < 45) { p.v = p.accel = {0, 0, 0}; p.turning = 0; p.flags &= ~COLLIDE; }
            }
        }
        p.at = next;
        p.scale += p.grows * passed;
        p.roll = p.flags & ROLLS ? chance() * 360 : p.roll + p.turning * passed;
        if (p.who >= 0 && (p.who == player) != p.near) continue;
        Vec d = p.at - eye;
        float ahead = dot(d, camera[0]);
        if (ahead < 2 || p.scale <= 0) continue;
        float alpha = p.alpha, size = p.scale;
        if (p.fadeIn > 0 && age < p.fadeIn) alpha *= age / p.fadeIn;
        else if (p.flags & FADE && age > p.fadeDelay) alpha *= p.life > p.fadeDelay ? (p.life - age) / (p.life - p.fadeDelay) : 1;
        if (p.flags & SWELLS) size *= sinf(float(M_PI) * age / p.life);
        const Sprite *s = &map->sprites[p.sprite];
        if (s->frames > 1) { int step = int(age * s->rate); s += step < s->frames ? step : s->frames - 1; }
        float wide = s->wide * size, high = s->high * size;
        if (alpha < 2 || !drawBallInside(p.at, wide + high)) continue;
        if (ahead < wide * 0.7f && s->look == SPRITE_FACE) alpha *= ahead / (wide * 0.7f);     // inside of the cloud
        uint32_t argb = uint32_t(alpha) << 24 | p.colour[0] << 16 | p.colour[1] << 8 | p.colour[2];
        if (s->kind == SPRITE_ADD) argb = 0xff000000u | uint32_t(p.colour[0] * alpha / 255) << 16 | uint32_t(p.colour[1] * alpha / 255) << 8 | uint32_t(p.colour[2] * alpha / 255);
        Vec x, y, at = p.at;
        if (s->look == SPRITE_BEAM || p.flags & ALIGN) {
            Vec along = p.flags & ALIGN && dot(p.v, p.v) > 1 ? unit(p.v) : p.dir;
            x = along * wide;
            y = unit(cross(along, d)) * high;
            at = at + along * (s->middle * size);
        } else {
            float a = p.roll * float(M_PI) / 180, c = cosf(a), n = sinf(a);
            Vec right = camera[1] * -1;
            x = (right * c + camera[2] * n) * wide;
            y = (camera[2] * c - right * n) * high;
        }
        const Vec corner[4] = {at - x + y, at + x + y, at - x - y, at + x - y};
        drawSprite(*s, corner, argb, p.near, 1);
    }
    if (tracerSprite >= 0) for (const Trace &t : tracers) {
        float part = (now - t.born) / (t.life + 0.03f);
        if (t.life <= 0 || part < 0 || part > 1) continue;
        Vec way = t.to - t.from;
        float length = sqrtf(dot(way, way)), trail = fminf(400, length * 0.5f), head = part * (length + trail), tail = fmaxf(0, head - trail);
        if (head > length) head = length;
        if (tail >= head) continue;
        way = way * (1 / length);
        Vec a = t.from + way * tail, b = t.from + way * head, y = unit(cross(way, a - eye)) * 1.5f;
        const Vec corner[4] = {a + y, b + y, a - y, b - y};
        drawSprite(map->sprites[tracerSprite], corner, 0xffffffff, false, 1);
    }
}
