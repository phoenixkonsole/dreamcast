// Medal of Honor: Allied Assault on the Dreamcast: walking through a map.
//
//   stick       look          d-pad / Y A X B   walk
//   R           jump          Start             back to the start
//
// /cd/tour.txt (only on test discs): "x y z yaw pitch" per line, every place is
// shown for 90 frames; the log then holds the times.
#include "moh_draw.h"
#include <kos.h>
#include <cstdio>
#include <cstdlib>
#include <cmath>

KOS_INIT_FLAGS(INIT_DEFAULT);

namespace {
uint8_t *load(const char *name, size_t &size) {
    file_t f = fs_open(name, O_RDONLY);
    if (f == FILEHND_INVALID) return nullptr;
    size = fs_total(f);
    uint8_t *data = static_cast<uint8_t *>(aligned_alloc(32, (size + 31) & ~31u));
    if (data && fs_read(f, data, size) != ssize_t(size)) { free(data); data = nullptr; }
    fs_close(f);
    return data;
}

[[noreturn]] void stop(const char *why) {
    printf("[moh] Error: %s\n", why);
    vid_set_mode(DM_640x480, PM_RGB565);
    vid_clear(40, 0, 0);
    bfont_draw_str(vram_s + 640 * 200 + 40, 640, true, why);
    bfont_draw_str(vram_s + 640 * 240 + 40, 640, true, "Disc without data? See mohaa/README.md");
    for (;;) thd_sleep(1000);
}

float stick(int v) {
    float a = fabsf(float(v)) - 12;
    return a <= 0 ? 0 : (v < 0 ? -a : a) / 116;
}
}

int main() {
    Map map;
    size_t size = 0;
    printf("[moh] start\n");
    uint8_t *file = load("/cd/map.dat", size);
    if (!file) stop("map.dat is missing");
    if (const char *bad = map.open(file, size)) { printf("[moh] map: %s\n", bad); stop("map.dat is damaged"); }
    printf("[moh] map loaded, %u bytes\n", unsigned(size));
    if (!drawInit(map, "/cd/map.tex")) stop("map.tex does not fit");

    Player player;
    auto restart = [&] { player = {map.info->start, {0, 0, 0}, map.info->yaw * F_PI / 180, 0, false}; };
    restart();
    float tour[32][5];
    int places = 0;
    if (FILE *f = fopen("/cd/tour.txt", "r")) {
        while (places < 32 && fscanf(f, "%f %f %f %f %f", &tour[places][0], &tour[places][1], &tour[places][2], &tour[places][3], &tour[places][4]) == 5) ++places;
        fclose(f);
    }
    // /cd/walk.txt (only on test discs): walk ahead in a wide curve without a controller
    FILE *walk = fopen("/cd/walk.txt", "r");
    if (walk) fclose(walk);
    uint64_t before = timer_us_gettime64(), since = before, moving = 0;
    uint32_t frames = 0;
    for (;;) {
        uint64_t now = timer_us_gettime64();
        float seconds = (now - before) * 1e-6f;
        before = now;
        if (places) {
            const float *p = tour[frames / 90 % places];
            drawFrame(map, {p[0], p[1], p[2]}, p[3] * F_PI / 180, p[4] * F_PI / 180);
            ++frames;
            if (frames % 90 == 60) since = timer_us_gettime64();
            if (frames % 90 == 89) {
                printf("[moh] place %lu: %lu us, %d surfaces, %d models, %d vertices, %d dropped\n", (unsigned long)(frames / 90 % places),
                       (unsigned long)((timer_us_gettime64() - since) / 29), drawStats.surfaces, drawStats.models, drawStats.vertices, drawStats.dropped);
                thd_sleep(700);         // the picture stands still for tools/tour.sh
                if (frames / 90 + 1 == uint32_t(places)) printf("[moh] tour complete\n");
            }
            continue;
        }
        float forward = 0, side = 0;
        bool jump = false;
        maple_device_t *pad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
        if (cont_state_t *s = pad ? static_cast<cont_state_t *>(maple_dev_status(pad)) : nullptr) {
            player.yaw -= stick(s->joyx) * 2.6f * seconds;
            player.pitch -= stick(s->joyy) * 1.8f * seconds;
            player.pitch = fmaxf(-1.4f, fminf(1.4f, player.pitch));
            auto held = [&](uint32_t b) { return (s->buttons & b) != 0; };
            forward = float(held(CONT_DPAD_UP) || held(CONT_Y)) - float(held(CONT_DPAD_DOWN) || held(CONT_A));
            side = float(held(CONT_DPAD_RIGHT) || held(CONT_B)) - float(held(CONT_DPAD_LEFT) || held(CONT_X));
            jump = s->rtrig > 64;
            if (held(CONT_START)) restart();
        }
        if (walk) { forward = 1; jump = frames % 120 == 60; player.yaw += 0.35f * seconds; }
        uint64_t begin = timer_us_gettime64();
        player.move(map, forward, side, jump, seconds);
        moving += timer_us_gettime64() - begin;
        drawFrame(map, player.eye(), player.yaw, player.pitch);
        if (++frames % 300 == 0) {
            printf("[moh] 300 frames in %lu ms (walking %lu us each), at %d %d %d\n", (unsigned long)((now - since) / 1000), (unsigned long)(moving / 300), int(player.at.x), int(player.at.y), int(player.at.z));
            since = now;
            moving = 0;
        }
    }
}
