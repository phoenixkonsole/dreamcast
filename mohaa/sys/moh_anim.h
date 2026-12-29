// anims.dat: all movements of the figures, written by the converter (moh_bake.cpp)
// and read by moh_anim.cpp. Little endian, see docs/FORMAT.md.
#pragma once
struct AnimFileHead {
    char     magic[4];                      // MOHA
    unsigned channels, anims;
    // then: channel names (32 bytes each), hashes of the paths (ascending),
    // AnimEntry for every movement, and their data
};
struct AnimEntry {
    int      flags;
    float    frameTime, totalDelta[3], totalAngleDelta, bounds[6];
    short    frames, channels;
    unsigned char hasDelta, hasMorph, hasUpper, unused;
    unsigned offset, size;
};
// Data of a movement: float[5] per frame (radius, movement, turn); channel
// numbers (unsigned short, ascending); padding to 4 bytes; AnimChannel for each;
// frame numbers and values.
struct AnimChannel {
    unsigned       offset;                  // of the frame numbers (unsigned short), then the values
    unsigned short keys, type;              // 0 rotation: short[4] / 32767, 1 position: short[3] * scale, 2 value: float
    float          scale;
};
static inline unsigned AnimHash(const char *path) {     // without case, / and \ are the same
    unsigned h = 2166136261u;
    for (; *path; ++path) {
        unsigned char c = *path == '\\' ? '/' : *path >= 'A' && *path <= 'Z' ? *path + 32 : *path;
        h = (h ^ c) * 16777619u;
    }
    return h;
}
// A figure keeps its last posture until the movement for the next one is there: the game never waits for the
// disc because of it. "who": the number of an entity, or more for the hands of a player.
#define MOH_HANDS 1024
#ifdef __cplusplus
extern "C"
#endif
void MOH_Posture(int who, struct dtiki_s *tiki, const struct frameInfo_s **frames, float *action);
void *MOH_AnimLend(int size);        // memory for a moment, a multiple of 32 bytes; null: not so much. Then:
void MOH_AnimReturn();
