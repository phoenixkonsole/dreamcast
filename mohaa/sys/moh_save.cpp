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
constexpr uint32_t kMagic = 0x3153484d, kFormat = 1;        // "MHS1"; another number for each change of what the game writes down
constexpr int kMost = 96 * 1024;
struct Head { uint32_t magic, format, map, size, sum; int32_t classes, mapTime, raw; };
struct { Head head; uint8_t *data; } kept;                  // the head lies in front of the data, too

struct Out { Packer pack; unsigned short numbers[16384]; int size, classes, raw; bool failed; uint8_t data[sizeof(Head) + kMost]; } *out;
struct In { Packer pack; int at, raw; } *in;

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

uint32_t sum(const uint8_t *d, int n) { uint32_t s = 2166136261u; while (n-- > 0) s = (s ^ *d++) * 16777619u; return s; }
// Other files or another map: the scripts would go on at the wrong places.
uint32_t mapNumber() { const char *files = FS_LoadedPakChecksums(); return uint32_t(Cvar_VariableIntegerValue("sv_mapChecksum")) ^ sum(reinterpret_cast<const uint8_t *>(files), strlen(files)); }

void put(void *, uint8_t b) { if (out->size < kMost) out->data[sizeof(Head) + out->size++] = b; else out->failed = true; }
Packer *current() { return out ? &out->pack : in ? &in->pack : nullptr; }
int get(void *) { return in->at < int(kept.head.size) ? kept.data[sizeof(Head) + in->at++] : 0; }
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

bool saveThere() { return kept.data != nullptr; }

bool saveGame() {
    const playerState_t *ps = SV_GameClientNum(0);
    if (sv.state != SS_GAME || ps->stats[STAT_HEALTH] <= 0) return false;
    Out *o = static_cast<Out *>(room(sizeof(Out)));
    if (!o) return false;
    o->size = o->classes = o->raw = 0;
    o->failed = false;
    memset(o->numbers, 0, sizeof(o->numbers));
    out = o;
    o->pack.start(true, put, nullptr, nullptr);
    byte *none = nullptr;
    size_t size = 0;
    ge->WriteLevel("save", qfalse, &none, &size);
    MOH_SaveWrite(cm.areaPortals, cm.numAreas * cm.numAreas * sizeof(*cm.areaPortals));
    if (saveMore) saveMore(false);
    o->pack.end();
    out = nullptr;
    uint8_t *data = o->failed ? nullptr : static_cast<uint8_t *>(malloc(sizeof(Head) + o->size));
    if (data) {
        free(kept.data);
        kept.data = data;
        kept.head = {kMagic, kFormat, mapNumber(), uint32_t(o->size), sum(o->data + sizeof(Head), o->size), o->classes, svs.time - svs.startTime, o->raw};
        memcpy(o->data, &kept.head, sizeof(Head));
        memcpy(data, o->data, sizeof(Head) + o->size);
        printf("[moh] saved: %d bytes, packed %d, %d objects%s\n", o->raw, o->size, o->classes, borrowed ? ", in the room of the movements" : "");
    }
    giveBack(o);
    return data != nullptr;
}

int saveBytes(const uint8_t *&data) { data = kept.data; return data ? sizeof(Head) + kept.head.size : 0; }

bool savePut(const uint8_t *data, int size) {
    Head h;
    if (size < int(sizeof(h))) return false;
    memcpy(&h, data, sizeof(h));
    if (h.magic != kMagic || h.format != kFormat || h.map != mapNumber() || h.size > size - sizeof(h) || h.sum != sum(data + sizeof(h), h.size)) return false;
    uint8_t *mine = static_cast<uint8_t *>(malloc(sizeof(h) + h.size));
    if (!mine) return false;
    memcpy(mine, data, sizeof(h) + h.size);
    free(kept.data);
    kept = {h, mine};
    return true;
}

bool saveLoad() {
    if (!kept.data || sv.state != SS_GAME || !(in = static_cast<In *>(room(sizeof(In))))) return false;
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
