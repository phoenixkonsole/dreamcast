// The game on the Dreamcast: loads a map, then server, player and picture in turns.
//
//   stick        look              Y A X B    forwards, back, left, right
//   R            fire              L          second fire
//   d-pad up     jump              d-pad down crouch
//   d-pad left   use               d-pad right next weapon, held: reload
//   START        menu
//
// /cd/walk.txt (only on test discs): lines "seconds forward side up yaw pitch
// buttons" (turns in degrees per second) play instead of a controller; after
// every line the picture stands still for tools/tour.sh. A line ": command" is
// a command of the player before the next step ("tele", "testthread", ...),
// ": view yaw pitch" turns the player, ": menu 1" presses START (moh_hud.h),
// ": server text" is a command of the server,
// ": effect name distance" shows an effect of models/fx, "grenade" or "rocket".
#include <initializer_list>
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "moh_game.h"
#include "moh_play.h"
#include "moh_view.h"
#include "moh_events.h"
#include "moh_sound.h"
#include "moh_effects.h"
#include "moh_hud.h"
#include "moh_disc.h"
#include "moh_draw.h"
#define matrix_t kos_matrix_t
#include <kos.h>
#undef matrix_t

KOS_INIT_FLAGS(INIT_DEFAULT);

namespace {
struct Step { float seconds, forward, side, up, yaw, pitch; int buttons; char command[80]; } steps[32];
int stepCount;

bool picture(const char *path) {
    Disc disc;
    return discOpen(disc, path) && discRead(disc, vram_s, 640 * 480 * 2) == 640 * 480 * 2;
}

void loaded(int percent) {                  // the bar at the bottom of the briefing
    for (int y = 456; y < 468; ++y)
        for (int x = 0; x < 260; ++x) vram_s[y * 640 + 190 + x] = y < 458 || y > 465 || x < 2 || x > 257 ? 0x4208 : (x - 2) * 100 < percent * 256 ? 0x9800 : 0;
}

uint32_t buttons() {
    maple_device_t *device = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    cont_state_t *s = device ? static_cast<cont_state_t *>(maple_dev_status(device)) : nullptr;
    return s ? s->buttons : 0;
}

void waitForStart(const char *text) {
    bfont_draw_str(vram_s + 640 * 420 + 320 - int(strlen(text)) * 6, 640, true, text);
    printf("[moh] waiting for START\n");
    while (buttons() & CONT_START) thd_sleep(20);
    while (!(buttons() & CONT_START)) thd_sleep(20);
}

unsigned menuButtons() {
    static uint32_t before;
    uint32_t now = buttons(), pressed = now & ~before;
    unsigned out = 0;
    before = now;
    static const struct { uint32_t from; unsigned to; } keys[] = {{CONT_START, HUD_START}, {CONT_DPAD_UP, HUD_UP}, {CONT_DPAD_DOWN, HUD_DOWN},
        {CONT_DPAD_LEFT, HUD_LEFT}, {CONT_DPAD_RIGHT, HUD_RIGHT}, {CONT_A, HUD_YES}, {CONT_B, HUD_NO}};
    for (auto &k : keys) if (pressed & k.from) out |= k.to;
    return out;
}

void write(int line, const char *text) { bfont_draw_str(vram_s + 640 * (200 + line * 30) + 40, 640, true, text); }

[[noreturn]] void stop(const char *why) {
    printf("[moh] Error: %s\n", why);
    vid_set_mode(DM_640x480, PM_RGB565);
    vid_clear(40, 0, 0);
    write(0, why);
    write(1, "Disc without data? See mohaa/README.md");
    for (;;) thd_sleep(1000);
}

float stick(int v) {
    float a = fabsf(float(v)) - 12;
    return a <= 0 ? 0 : (v < 0 ? -a : a) / 116;
}

void command(const char *text) { Cmd_TokenizeString(text); ge->ClientCommand(SV_GentityNum(0)); }

PlayInput pad(float seconds) {
    static float yaw, pitch;
    PlayInput in = {0, 0, 0, yaw, pitch, BUTTON_RUN};
    maple_device_t *device = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    cont_state_t *s = device ? static_cast<cont_state_t *>(maple_dev_status(device)) : nullptr;
    if (!s) return in;
    auto held = [&](uint32_t b) { return (s->buttons & b) != 0; };
    float delta = SHORT2ANGLE(SV_GameClientNum(0)->delta_angles[PITCH]);
    float fine = options.speed * 0.2f * (SV_GameClientNum(0)->fov < 60 ? SV_GameClientNum(0)->fov / 80 : 1);    // slower with the scope
    yaw -= stick(s->joyx) * 150 * fine * seconds;
    pitch += stick(s->joyy) * (options.inverted ? -100 : 100) * fine * seconds;
    float view = AngleNormalize180(pitch + delta);
    if (view > 85) pitch -= view - 85;
    if (view < -85) pitch -= view + 85;
    in.yaw = yaw = AngleNormalize180(yaw);
    in.pitch = pitch = AngleNormalize180(pitch);
    in.forward = float(held(CONT_Y)) - float(held(CONT_A));
    in.side = float(held(CONT_B)) - float(held(CONT_X));
    in.up = float(held(CONT_DPAD_UP)) - float(held(CONT_DPAD_DOWN));
    if (s->rtrig > 64) in.buttons |= BUTTON_ATTACKLEFT;
    if (s->ltrig > 64) in.buttons |= BUTTON_ATTACKRIGHT;
    if (held(CONT_DPAD_LEFT)) in.buttons |= BUTTON_USE;
    static float since;                     // of the d-pad to the right
    if (held(CONT_DPAD_RIGHT)) {
        if (since >= 0 && (since += seconds) > 0.35f) { command("reload"); since = -1; }
    } else {
        if (since > 0) command("weapnext");
        since = 0;
    }
    return in;
}

// the test disc plays for itself
unsigned menuKeys;                      // ": menu 1" presses START and so on
bool waited;                            // for a picture of the place: no time for the game
PlayInput played(float seconds) {
    static int step;
    static float past, yaw, pitch;
    if (step == stepCount) return {0, 0, 0, yaw, pitch, 0};
    const Step &s = steps[step];
    if (past == 0 && s.command[0]) {
        const playerState_t *ps = SV_GameClientNum(0);
        if (sscanf(s.command, "view %f %f", &yaw, &pitch) == 2) {
            yaw -= SHORT2ANGLE(ps->delta_angles[YAW]);
            pitch -= SHORT2ANGLE(ps->delta_angles[PITCH]);
        } else {
            if (!strncmp(s.command, "menu ", 5)) menuKeys = atoi(s.command + 5);
            else if (!strncmp(s.command, "server ", 7)) { Cbuf_AddText(s.command + 7); Cbuf_AddText("\n"); }
            else if (!strncmp(s.command, "effect ", 7)) {         // "effect name distance", in front of the player
                char name[64];
                float far = 100, a = ps->viewangles[YAW] * float(M_PI) / 180;
                if (sscanf(s.command + 7, "%63s %f", name, &far) < 1) name[0] = 0;
                Vec at{ps->origin[0] + cosf(a) * far, ps->origin[1] + sinf(a) * far, ps->origin[2] + 60};
                if (!strcmp(name, "grenade") || !strcmp(name, "rocket")) eventExplosion(*name == 'r', at);
                else effectAt(va("models/fx/%s.tik", name), at, {-cosf(a), -sinf(a), 0});
            } else command(s.command);
        }
    }
    yaw += s.yaw * seconds;
    pitch += s.pitch * seconds;
    past += seconds;
    if (past >= s.seconds) {
        past = 0;
        const playerState_t *ps = SV_GameClientNum(0);
        printf("[moh] place %d at %d %d %d turned %d %d: %d surfaces, %d models, %d movers, %d figures, %d vertices, %d dropped\n", ++step,
               int(ps->origin[0]), int(ps->origin[1]), int(ps->origin[2]), int(ps->viewangles[YAW]), int(ps->viewangles[PITCH]), drawStats.surfaces, drawStats.models, drawStats.movers, drawStats.figures, drawStats.vertices, drawStats.dropped);
        MOH_Memory("place");
        thd_sleep(500);
        waited = true;
        if (step == stepCount) printf("[moh] tour complete\n");
    }
    return {s.forward, s.side, s.up, yaw, pitch, unsigned(s.buttons)};
}

Map map;

void *game(void *) {
    static char line[] = "+set dedicated 1 +set g_gametype 0 +map m3l3";
    MOH_Memory("start");
    uint64_t begin = timer_ms_gettime64();
    MOH_SampleStart();
    FILE *tour = fopen("/cd/walk.txt", "r");
    if (picture("/cd/title.565") && !tour) waitForStart("Press START");
    if (!picture("/cd/briefing.565")) write(0, "Medal of Honor: loading the map ...");
    loaded(5);
    Com_Init(line);
    MOH_Memory("engine ready");
    NET_Init();
    Com_Frame();
    if (!ge || !sv.state) stop("the map does not start");
    MOH_Memory("map ready");
    // the end of the mission would load the next map or an old game
    for (const char *name : {"gamemap", "map", "spmap", "devmap"}) { Cmd_RemoveCommand(name); Cmd_AddCommand(name, [] { hudOver(true); }); }
    for (const char *name : {"restart", "loadlastgame", "loadgame"}) { Cmd_RemoveCommand(name); Cmd_AddCommand(name, [] { hudOver(false); }); }
    loaded(50);
    if (const char *bad = map.open("/cd/map.dat")) stop(bad);
    MOH_Memory("meshes ready");
    loaded(65);
    if (!drawInit(map, "/cd/map.tex", [] { picture("/cd/briefing.565"); loaded(65); })) stop("map.tex does not fit");
    MOH_Memory("picture ready");
    loaded(85);
    hudInit(map);
    if (!effectsInit(map)) stop("no memory for the effects");
    soundInit("/cd/sounds.dat");
    MOH_Memory("sounds ready");
    if (!playJoin()) stop("the player cannot join");
    loaded(100);
    if (FILE *f = tour) {
        char text[128];
        Step s = {};
        while (stepCount < 32 && fgets(text, sizeof(text), f)) {
            if (text[0] == ':') { Q_strncpyz(s.command, text + 2, sizeof(s.command)); continue; }
            if (sscanf(text, "%f %f %f %f %f %f %d", &s.seconds, &s.forward, &s.side, &s.up, &s.yaw, &s.pitch, &s.buttons) != 7) break;
            steps[stepCount++] = s;
            s.command[0] = 0;
        }
        fclose(f);
        Cvar_Set("thereisnomonkey", "1");       // test commands are allowed
        Cvar_Set("cheats", "1");
    }
    viewTick();
    printf("[moh] loaded in %lu ms, %d entities\n", (unsigned long)(timer_ms_gettime64() - begin), ge->num_entities);
    MOH_SamplePrint("loading");

    if (!tour) waitForStart("Press START");
    uint64_t before = timer_us_gettime64(), since = before, forServer = 0, forPlayer = 0, forPicture = 0;
    unsigned left = 0;
    for (int frame = 1;; ++frame) {
        uint64_t now = timer_us_gettime64();
        unsigned passed = now - before > 200000 ? 200000 : now - before;
        if (waited) passed = 20000;
        waited = false;
        before = now;
        bool stopped = hudMenu(menuButtons() | menuKeys);
        menuKeys = 0;
        if (options.restart) arch_reboot();
        soundVolume(options.volume * 0.1f);
        left += stopped ? 0 : passed;
        int ms = left / 1000, tick = svs.time;
        left %= 1000;
        com_frameTime += ms;
        Cbuf_Execute(ms);
        SV_Frame(ms);
        if (svs.time != tick) { viewTick(); eventsTick(); }
        while (const char *text = playCommand()) { if (stepCount) printf("[to player] %s\n", text); hudCommand(text); }
        uint64_t a = timer_us_gettime64();
        if (stepCount || !stopped) playMove(stepCount ? played(passed * 1e-6f) : pad(passed * 1e-6f), svs.time + sv.timeResidual);
        uint64_t b = timer_us_gettime64();
        viewFrame(map, sv.timeResidual / 50.f);
        uint64_t c = timer_us_gettime64();
        forServer += a - now; forPlayer += b - a; forPicture += c - b;
        if (frame % 300 == 0) {
            const playerState_t *ps = SV_GameClientNum(0);
            printf("[moh] 300 frames in %lu ms (server %lu, player %lu, picture %lu us each), at %d %d %d\n", (unsigned long)((c - since) / 1000), (unsigned long)(forServer / 300),
                   (unsigned long)(forPlayer / 300), (unsigned long)(forPicture / 300), int(ps->origin[0]), int(ps->origin[1]), int(ps->origin[2]));
            since = c;
            forServer = forPlayer = forPicture = 0;
            if (frame == 600) { MOH_SamplePrint("running"); MOH_Memory("running"); }
        }
    }
}
}

int main() {
    kthread_attr_t attr = {};
    attr.stack_size = 160 * 1024;           // the engine has large local arrays
    attr.label = "game";
    thd_join(thd_create_ex(&attr, game, nullptr), nullptr);
}
