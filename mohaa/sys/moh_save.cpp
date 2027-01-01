// GPL 2 or later, like the engine.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/qcommon/cm_local.h"
#include "../../engine/mohaa/code/server/server.h"
#include "moh_game.h"
#include "moh_save.h"
#include "moh_pack.h"
#include "moh_anim.h"

namespace {
constexpr uint32_t kMagic = 0x3153484d, kFormat = 2;        // "MHS1"; another number for each change of what the game writes down
// 60 KB at the start of the mission, 110 KB at its end. It grows in pieces: there may be no room for it in one.
constexpr int kPart = 8192, kParts = 32;
int least(int a, int b) { return a < b ? a : b; }
struct Head { uint32_t magic, format, map, size, sum; int32_t classes, mapTime, raw; };
struct { Head head; uint8_t *data, *parts[kParts]; } kept;  // in one (then the head lies in front of it, too) or in parts

struct Out { Packer pack; unsigned short numbers[16384]; int size, classes, raw; bool failed; uint8_t *parts[kParts]; } *out;
struct In { Packer pack; int at, raw; } *in;
static_assert(sizeof(Out) <= 288 * 1024 - 32);              // the movements lend no more

// The game needs a little memory, too, and ends when there is none. Without so much more
// than this the movements of the figures make room; they come back from the disc.
constexpr int kLeft = 64 * 1024;
bool borrowed;
void *room(int size) {
    void *p = malloc(size + kLeft);
    borrowed = !p || getenv("MOH_BORROW");
    if (!borrowed) { if (void *fits = realloc(p, size)) p = fits; return p; }
    free(p);
    p = MOH_AnimLend((size + 31) & ~31);
    if (!p) borrowed = false;
    return p;
}
void giveBack(void *p) { if (borrowed) MOH_AnimReturn(); else free(p); }

uint32_t sum(const uint8_t *d, int n, uint32_t s = 2166136261u) { while (n-- > 0) s = (s ^ *d++) * 16777619u; return s; }
// Other files or another map: the scripts would go on at the wrong places.
uint32_t mapNumber() { const char *files = FS_LoadedPakChecksums(); return uint32_t(Cvar_VariableIntegerValue("sv_mapChecksum")) ^ sum(reinterpret_cast<const uint8_t *>(files), strlen(files)); }

void put(void *, uint8_t b) {
    if (out->failed) return;
    uint8_t *&part = out->parts[out->size / kPart];
    if (!(out->size % kPart) && (out->size == kPart * kParts - kPart || !(part = static_cast<uint8_t *>(malloc(kPart))))) { out->failed = true; return; }
    part[out->size++ % kPart] = b;
}
void drop(uint8_t **parts) { for (int i = 0; i < kParts; ++i) { free(parts[i]); parts[i] = nullptr; } }
bool whole(int left) {                                      // from parts to one, if there is room and so much more
    const int size = sizeof(Head) + kept.head.size;
    if (kept.data) return true;
    uint8_t *all = kept.parts[0] ? static_cast<uint8_t *>(malloc(size + left)) : nullptr;
    if (!all) return false;
    memcpy(all, &kept.head, sizeof(Head));
    for (int at = 0, n; at < int(kept.head.size); at += n) { n = least(kPart, int(kept.head.size) - at); memcpy(all + sizeof(Head) + at, kept.parts[at / kPart], n); }
    drop(kept.parts);
    if (void *fits = realloc(all, size)) all = static_cast<uint8_t *>(fits);
    kept.data = all;
    return true;
}
Packer *current() { return out ? &out->pack : in ? &in->pack : nullptr; }
int get(void *) { 
    if (in->at >= int(kept.head.size)) return 0;
    const int at = in->at++;
    return kept.data ? kept.data[sizeof(Head) + at] : kept.parts[at / kPart][at % kPart];
}
}

void (*saveMore)(bool loading);

extern "C" {
void CM_FloodAreaConnections(void);
void MOH_SaveWrite(const void *data, size_t size) { out->pack.bytes(const_cast<void *>(data), size); out->raw += size; }
void MOH_SaveRead(void *data, size_t size) { in->pack.bytes(data, size); in->raw += size; }
void MOH_SaveHint(const void *data, size_t size) { if (Packer *p = current()) p->hint(data, size); }
void MOH_SaveMark(int number) { if (Packer *p = current()) p->mark(number); }
void MOH_SaveObject(const char *name) { if (Packer *p = current()) p->object(name); }
unsigned short *MOH_SaveNumbers() { return out->numbers; }
int MOH_SaveClasses(int count) { return count < 0 ? kept.head.classes : out->classes = count; }

qboolean MOH_SaveLevel(qboolean loading) {                  // called while the map starts again
    byte *none = nullptr;
    size_t size = 0;
    if (!loading || !in || !ge->ReadLevel("save", &none, &size)) return qfalse;
    MOH_SaveRead(cm.areaPortals, cm.numAreas * cm.numAreas * sizeof(*cm.areaPortals));
    CM_FloodAreaConnections();
    if (saveMore) saveMore(true);
    return qtrue;
}
}

bool saveThere() { return kept.data || kept.parts[0]; }

void (*playerAtLeast)(float part);
bool saveGame() {
    const playerState_t *ps = SV_GameClientNum(0);
    if (sv.state != SS_GAME || ps->stats[STAT_HEALTH] <= 0) return false;
    Out *o = static_cast<Out *>(room(sizeof(Out)));
    if (!o) return false;
    o->size = o->classes = o->raw = 0;
    o->failed = false;
    memset(o->numbers, 0, sizeof(o->numbers));
    memset(o->parts, 0, sizeof(o->parts));
    out = o;
    o->pack.start(true, put, nullptr, nullptr);
    byte *none = nullptr;
    size_t size = 0;
    ge->WriteLevel("save", qfalse, &none, &size);
    MOH_SaveWrite(cm.areaPortals, cm.numAreas * cm.numAreas * sizeof(*cm.areaPortals));
    if (saveMore) saveMore(false);
    o->pack.end();
    out = nullptr;
    const bool good = !o->failed;
    if (good) {
        uint32_t check = 2166136261u;
        for (int at = 0; at < o->size; at += kPart) check = sum(o->parts[at / kPart], least(kPart, o->size - at), check);
        free(kept.data);
        kept.data = nullptr;
        drop(kept.parts);
        kept.head = {kMagic, kFormat, mapNumber(), uint32_t(o->size), check, o->classes, svs.time - svs.startTime, o->raw};
        memcpy(kept.parts, o->parts, sizeof(kept.parts));
    } else drop(o->parts);
    printf("[moh] %s: %d bytes, packed %d, %d objects%s\n", good ? "saved" : "NOT saved", o->raw, o->size, o->classes, borrowed ? ", in the room of the movements" : "");
    giveBack(o);
    if (good) whole(kLeft);
    return good;
}

int saveBytes(const uint8_t *&data) { whole(0); data = kept.data; return data ? sizeof(Head) + kept.head.size : 0; }

bool savePut(const uint8_t *data, int size) {
    Head h;
    if (size < int(sizeof(h))) return false;
    memcpy(&h, data, sizeof(h));
    if (h.magic != kMagic || h.format != kFormat || h.map != mapNumber() || h.size > size - sizeof(h) || h.sum != sum(data + sizeof(h), h.size)) return false;
    uint8_t *mine = static_cast<uint8_t *>(malloc(sizeof(h) + h.size));
    if (!mine) return false;
    memcpy(mine, data, sizeof(h) + h.size);
    free(kept.data);
    drop(kept.parts);
    kept.head = h;
    kept.data = mine;
    return true;
}

bool saveLoad() {
    if (!saveThere() || sv.state != SS_GAME || !(in = static_cast<In *>(room(sizeof(In))))) return false;
    in->at = in->raw = 0;
    in->pack.start(false, nullptr, get, nullptr);
    Cvar_SaveGameRestart_f();
    svs.mapTime = kept.head.mapTime;
    svs.clients[0].state = CS_CONNECTED;            // tells it nothing until the map is there again
    SV_SpawnServer(svs.mapName, qtrue, qfalse, qfalse);
    const bool good = in->raw == kept.head.raw && sv.state == SS_GAME;
    printf("[moh] loaded: %d of %d bytes, state %d\n", in->raw, kept.head.raw, sv.state);
    giveBack(in);
    in = nullptr;
    return good;
}
