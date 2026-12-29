// The converter for what only the engine can read: writes anims.dat.
//   mohbake OUTPUT-FOLDER [+set fs_basepath FOLDER]        (PC, folder main/ with the pk3 files)
// GPL 2 or later, like the engine.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/skeletor/skeletor.h"
#include "../../engine/mohaa/code/tiki/tiki_files.h"
#include "moh_anim.h"
#include "moh_game.h"
#include <algorithm>
#include <map>
#include <string>
#include <vector>
extern "C" void MOH_Posture(int, struct dtiki_s *, const struct frameInfo_s **, float *) {}
int (*walkRoute)(const float *, const float *, float (*)[3], int);     // moh_route.cpp, nobody walks here
bool (*walkFind)(const char *, float *, float *);

static void Put(std::vector<byte> &to, const void *p, size_t n) { to.insert(to.end(), static_cast<const byte *>(p), static_cast<const byte *>(p) + n); }
static void Align(std::vector<byte> &to) { while (to.size() & 3) to.push_back(0); }
static int irregular;
int ChannelNameTable::NumChannels() const { return m_iNumChannels; }     // declared, but nowhere defined

static std::vector<byte> Data(skelAnimDataGameHeader_t *a, short &channels) {
    std::vector<byte> out, values;
    for (int i = 0; i < a->numFrames; ++i) {
        const skelAnimGameFrame_t &f = a->m_frame[i];
        float v[5] = {f.radius, f.delta[0], f.delta[1], f.delta[2], f.angleDelta};
        Put(out, v, sizeof(v));
    }
    std::vector<AnimChannel> list;
    channels = 0;
    for (int g = 0; g < skeletor_c::m_channelNames.NumChannels(); ++g) {
        int local = a->channelList.GetLocalFromGlobal(g);
        if (local < 0 || local >= a->nTotalChannels) continue;
        const char *name = skeletor_c::m_channelNames.FindName(g);
        int type = GetBoneChannelType(name), floats = type == CHANNEL_ROTATION ? 4 : type == CHANNEL_POSITION ? 3 : 1;
        const skanChannelHdr &h = a->ary_channels[local];
        if (type == CHANNEL_NONE || !h.nFramesInChannel) continue;
        const byte *base = reinterpret_cast<const byte *>(h.ary_frames);
        AnimChannel c = {unsigned(values.size()), (unsigned short)h.nFramesInChannel, (unsigned short)(type == CHANNEL_ROTATION ? 0 : type == CHANNEL_POSITION ? 1 : 2), 0};
        unsigned short number = g;
        Put(out, &number, 2);
        ++channels;
        float most = 1e-6f;
        for (int k = 0; k < c.keys; ++k) {
            auto *f = reinterpret_cast<const skanGameFrame *>(base + k * (4 + floats * 4));
            unsigned short n = f->nFrameNum;
            Put(values, &n, 2);
            if (k && f->nPrevFrameIndex != k - 1) ++irregular;
            for (int i = 0; i < floats; ++i) most = std::max(most, fabsf(f->pChannelData[i]));
        }
        Align(values);
        c.scale = most / 32767;
        for (int k = 0; k < c.keys; ++k) {
            auto *f = reinterpret_cast<const skanGameFrame *>(base + k * (4 + floats * 4));
            for (int i = 0; i < floats; ++i) {
                float v = f->pChannelData[i];
                if (floats == 1) { Put(values, &v, 4); continue; }
                short s = lrintf(floats == 4 ? std::max(-1.0f, std::min(1.0f, v)) * 32767 : v / c.scale);
                Put(values, &s, 2);
            }
        }
        Align(values);
        list.push_back(c);
    }
    Align(out);
    unsigned start = out.size() + list.size() * sizeof(AnimChannel);
    for (AnimChannel &c : list) c.offset += start;
    Put(out, list.data(), list.size() * sizeof(AnimChannel));
    Put(out, values.data(), values.size());
    return out;
}

static void Anims(const std::string &to) {
    struct Anim { std::string path; AnimEntry entry; std::vector<byte> data; };
    std::map<unsigned, Anim> all;
    int n;
    char **files = FS_ListFilteredFiles("", ".skc", nullptr, qtrue, &n, qfalse);
    // The numbers of the channels must be the same for all: first read everything
    std::map<unsigned, std::pair<std::string, skelAnimDataGameHeader_t *>> read;
    for (int i = 0; i < n; ++i) {
        std::string path = files[i];
        if (!strncasecmp(path.c_str(), "newanim/", 8)) path = path.substr(8);
        unsigned h = AnimHash(path.c_str());
        auto old = read.find(h);
        if (old != read.end()) {
            if (strcasecmp(old->second.first.c_str(), path.c_str())) Sys_Error("same hash: %s and %s", path.c_str(), old->second.first.c_str());
            continue;
        }
        if (skelAnimDataGameHeader_t *a = SkeletorCacheFileCallback(path.c_str())) read[h] = {path, a};
    }
    for (auto &[h, pair] : read) {
        skelAnimDataGameHeader_t *a = pair.second;
        Anim &r = all[h];
        AnimEntry &e = r.entry;
        memset(&e, 0, sizeof(e));
        e.flags = a->flags;
        e.frameTime = a->frameTime;
        for (int i = 0; i < 3; ++i) { e.totalDelta[i] = a->totalDelta[i]; e.bounds[i] = a->bounds[0][i]; e.bounds[i + 3] = a->bounds[1][i]; }
        e.totalAngleDelta = a->totalAngleDelta;
        e.frames = a->numFrames;
        e.hasDelta = a->bHasDelta;
        e.hasMorph = a->bHasMorph;
        e.hasUpper = a->bHasUpper;
        r.data = Data(a, e.channels);
        e.size = r.data.size();
    }
    AnimFileHead head = {{'M', 'O', 'H', 'A'}, unsigned(skeletor_c::m_channelNames.NumChannels()), unsigned(all.size())};
    unsigned at = sizeof(head) + head.channels * 32 + head.anims * (4 + sizeof(AnimEntry));
    std::vector<byte> out;
    Put(out, &head, sizeof(head));
    for (unsigned i = 0; i < head.channels; ++i) {
        char name[32] = {};
        strncpy(name, skeletor_c::m_channelNames.FindName(i), 31);
        Put(out, name, 32);
    }
    for (auto &[h, a] : all) Put(out, &h, 4);
    for (auto &[h, a] : all) { a.entry.offset = at; at += a.entry.size; Put(out, &a.entry, sizeof(a.entry)); }
    for (auto &[h, a] : all) Put(out, a.data.data(), a.data.size());
    FILE *f = fopen((to + "/anims.dat").c_str(), "wb");
    if (!f || fwrite(out.data(), 1, out.size(), f) != out.size() || fclose(f)) Sys_Error("cannot write anims.dat");
    printf("[bake] anims.dat: %u movements, %u channels, %zu bytes; %d irregular keys\n", head.anims, head.channels, out.size(), irregular);
}

int main(int argc, char **argv) {
    static char line[MAX_STRING_CHARS];
    if (argc < 2) return 2;
    for (int i = 2; i < argc; ++i) { Q_strcat(line, sizeof(line), argv[i]); Q_strcat(line, sizeof(line), " "); }
    Q_strcat(line, sizeof(line), "+set dedicated 1");
    MOH_testClock = 0;
    Com_Init(line);
    Anims(argv[1]);
    fflush(stdout);
    _Exit(0);
}
