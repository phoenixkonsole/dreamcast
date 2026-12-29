// The movements of the figures: 20 MB in the original game. Here only their key
// data stays in memory, the rest is read from the disc when a figure needs it.
// GPL 2 or later, like the engine.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/skeletor/skeletor.h"
#include "../../engine/mohaa/code/tiki/tiki_files.h"
#include "moh_anim.h"
#include "moh_disc.h"
#include "moh_game.h"

static Disc file;
static int count, loaded, readings;
static unsigned *hashes, use, bytes;
static skelAnimDataGameHeader_t *anims;
#ifndef MOH_ANIM_ROOM                       // less for tests on maps that hardly fit
#define MOH_ANIM_ROOM 288
#endif
int MOH_animCache =
#ifdef __DREAMCAST__
    MOH_ANIM_ROOM * 1024;
#else
    1024 * 1024;                            // more than the test needs
#endif

// The movements in memory lie one after another in a room of their own. In the
// heap they would leave holes between small blocks that nothing fits into.
static byte *room;
static unsigned at;                         // the end of the last one

static void Open() {
    AnimFileHead head;
    if (count) return;
    if (!discOpen(file, va("%s/main/anims.dat", Cvar_VariableString("fs_basepath")))) Com_Error(ERR_FATAL, "anims.dat is missing");
    discRead(file, &head, sizeof(head));
    if (memcmp(head.magic, "MOHA", 4)) Com_Error(ERR_FATAL, "anims.dat is of another version");
    for (unsigned i = 0; i < head.channels; ++i) {
        char name[32];
        discRead(file, name, sizeof(name));
        if (skeletor_c::m_channelNames.RegisterChannel(name) != int(i)) Com_Error(ERR_FATAL, "anims.dat must be opened before the models");
    }
    count = head.anims;
    hashes = static_cast<unsigned *>(malloc(count * 4));
    discRead(file, hashes, count * 4);
    anims = static_cast<skelAnimDataGameHeader_t *>(calloc(count, sizeof(*anims)));
    for (int i = 0; i < count; ++i) {
        AnimEntry e;
        discRead(file, &e, sizeof(e));
        skelAnimDataGameHeader_t &a = anims[i];
        a.flags = e.flags;
        a.frameTime = e.frameTime;
        a.totalDelta.set(e.totalDelta[0], e.totalDelta[1], e.totalDelta[2]);
        a.totalAngleDelta = e.totalAngleDelta;
        a.bounds[0].set(e.bounds[0], e.bounds[1], e.bounds[2]);
        a.bounds[1].set(e.bounds[3], e.bounds[4], e.bounds[5]);
        a.numFrames = e.frames;
        a.nTotalChannels = e.channels;
        a.bHasDelta = e.hasDelta;
        a.bHasMorph = e.hasMorph;
        a.bHasUpper = e.hasUpper;
        a.offset = e.offset;
        a.size = e.size;
    }
    if (const char *small = getenv("MOH_ANIMS")) MOH_animCache = atoi(small);      // PC test
    room = static_cast<byte *>(malloc(MOH_animCache));
    if (!room) Com_Error(ERR_FATAL, "no memory for the movements");
}

extern "C" {
bool SkeletorCacheFindFilename(const char *path, int *index) {
    Open();
    unsigned h = AnimHash(path);
    int low = 0, high = count;
    while (low < high) {
        int middle = (low + high) / 2;
        if (hashes[middle] < h) low = middle + 1; else high = middle;
    }
    if (index) *index = low;
    return low < count && hashes[low] == h;
}
bool SkeletorCacheLoadData(const char *, bool, int) { return false; }
void SkeletorCacheUnloadData(int) {}
void SkeletorCacheCleanCache() {}
void TIKI_AnimList_f() { Com_Printf("%d animations, %d in memory with %u bytes, %d read\n", count, loaded, bytes, readings); }
skelAnimDataGameHeader_t *SkeletorCacheGetData(int index) { return index < 0 || index >= count ? nullptr : &anims[index]; }
}

static skelAnimDataGameHeader_t *order[512];

static void Remove(int i) {
    bytes -= order[i]->size;
    order[i]->data = nullptr;
    memmove(order + i, order + i + 1, (--loaded - i) * sizeof(*order));
}

// The room serves for something else for a while: its last bytes, the movements move together in the rest.
static void Together() {
    at = 0;
    for (int i = 0; i < loaded; ++i) {
        if (order[i]->data != room + at) memmove(room + at, order[i]->data, order[i]->size);
        order[i]->data = room + at;
        at += order[i]->size;
    }
}

static void Oldest() {                      // not used for longest
    int old = 0;
    for (int i = 1; i < loaded; ++i) if (order[i]->lastUse < order[old]->lastUse) old = i;
    Remove(old);
}

static int lent;
void *MOH_AnimLend(int size) {
    if (lent || size > MOH_animCache) return nullptr;
    lent = size;
    MOH_animCache -= size;
    while (bytes > unsigned(MOH_animCache)) Oldest();
    Together();
    return room + MOH_animCache;
}
void MOH_AnimReturn() { MOH_animCache += lent; lent = 0; }

static const byte *Load(skelAnimDataGameHeader_t *a) {
    a->lastUse = ++use;
    if (a->data) return a->data;
    unsigned size = (a->size + 3) & ~3u;
    if (size > unsigned(MOH_animCache)) Com_Error(ERR_FATAL, "a movement of %u bytes", size);
    while (bytes + size > unsigned(MOH_animCache) || loaded == int(sizeof(order) / sizeof(*order))) Oldest();
    if (at + size > unsigned(MOH_animCache)) Together();
    a->size = size;
    a->data = room + at;
    file.at = a->offset;
    discUse = DISC_ANIMS;
    discRead(file, a->data, size);
    discUse = DISC_REST;
    at += size;
    bytes += size;
    order[loaded++] = a;
    ++readings;
    return a->data;
}

static bool Ready(skelAnimDataGameHeader_t *a) {
    if (a->data || !discThread || a->size > 48 * 1024 || discHas(file, a->offset, a->size)) { Load(a); return true; }
    discAhead(file, a->offset, a->size);
    return false;
}

static struct Posture { int who, time; dtiki_t *tiki; frameInfo_t frames[MAX_FRAMEINFOS]; float action; } postures[32];
static int postureClock;

static bool AllReady(dtiki_t *tiki, const frameInfo_t *frames) {
    bool all = true;
    float most = 0;
    for (int i = 0; i < MAX_FRAMEINFOS; ++i) if (frames[i].weight > most) most = frames[i].weight;
    for (int i = 0; i < MAX_FRAMEINFOS && all; ++i) {       // like skeletor_c::SetPose
        const frameInfo_t &f = frames[i];
        if (f.weight <= most * 0.01f || f.index < 0 || f.index >= tiki->a->num_anims) continue;
        skelAnimDataGameHeader_t *a = SkeletorCacheGetData(tiki->a->m_aliases[f.index]);
        if (a && !Ready(a)) all = false;
    }
    return all;
}

extern "C" void MOH_Posture(int who, dtiki_t *tiki, const frameInfo_t **frames, float *action) {
    if (!discThread) return;
    Posture *p = postures;
    for (Posture &q : postures) {
        if (q.tiki && q.who == who) { p = &q; break; }
        if (q.time < p->time) p = &q;
    }
    const bool mine = p->tiki == tiki && p->who == who;
    if (AllReady(tiki, *frames)) {
        p->who = who; p->tiki = tiki; p->action = *action; p->time = ++postureClock;
        memcpy(p->frames, *frames, sizeof(p->frames));
    } else if (mine && AllReady(tiki, p->frames)) {
        p->time = ++postureClock;
        *frames = p->frames;
        *action = p->action;
    }                                       // else it is new: this once the game waits
}

// The way of a movement that is not there yet: as if it went on evenly.
bool skelAnimDataGameHeader_s::Even(float time1, float time2, float &part) {
    if (Ready(this)) return false;
    part = numFrames > 1 ? (time2 - time1) / (frameTime * numFrames) : 0;
    return true;
}

const skelAnimDataGameHeader_t::Frame &skelAnimDataGameHeader_s::GetFrame(int frame) { return reinterpret_cast<const Frame *>(Load(this))[frame]; }

int skelAnimDataGameHeader_s::LocalChannel(int globalChannel) {
    auto *list = reinterpret_cast<const unsigned short *>(Load(this) + numFrames * sizeof(Frame));
    int low = 0, high = nTotalChannels;
    while (low < high) {
        int middle = (low + high) / 2;
        if (list[middle] < globalChannel) low = middle + 1; else high = middle;
    }
    return low < nTotalChannels && list[low] == globalChannel ? low : -1;
}

// The key of a frame, or the one before it
static const AnimChannel &Find(skelAnimDataGameHeader_t *a, int channel, int frame, int &key, const byte *&values) {
    const byte *data = Load(a);
    unsigned at = a->numFrames * sizeof(skelAnimDataGameHeader_t::Frame) + ((a->nTotalChannels + 1) & ~1) * 2;
    const AnimChannel &c = reinterpret_cast<const AnimChannel *>(data + at)[channel];
    auto *frames = reinterpret_cast<const unsigned short *>(data + c.offset);
    int low = 0, high = c.keys;
    while (low < high) {
        int middle = (low + high) / 2;
        if (frames[middle] <= frame) low = middle + 1; else high = middle;
    }
    key = low ? low - 1 : 0;
    values = data + c.offset + ((c.keys + 1) & ~1) * 2;
    return c;
}

float *skelAnimDataGameHeader_s::GetRotation(int channel, int frame) {
    static float result[4];
    const byte *values;
    int key;
    Find(this, channel, frame, key, values);
    auto *v = reinterpret_cast<const short *>(values) + key * 4;
    for (int i = 0; i < 4; ++i) result[i] = v[i] * (1.0f / 32767);
    return result;
}
float *skelAnimDataGameHeader_s::GetPosition(int channel, int frame) {
    static float result[3];
    const byte *values;
    int key;
    const AnimChannel &c = Find(this, channel, frame, key, values);
    auto *v = reinterpret_cast<const short *>(values) + key * 3;
    for (int i = 0; i < 3; ++i) result[i] = v[i] * c.scale;
    return result;
}
float skelAnimDataGameHeader_s::GetValue(int channel, int frame) {
    const byte *values;
    int key;
    Find(this, channel, frame, key, values);
    return reinterpret_cast<const float *>(values)[key];
}
