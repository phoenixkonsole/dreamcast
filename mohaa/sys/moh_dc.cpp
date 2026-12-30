// The game on the Dreamcast: loads a map, then server, player and picture in turns.
//
//   stick        look              Y A X B    forwards, back, left, right
//   R            fire              L          second fire
//   d-pad up     jump              d-pad down crouch
//   d-pad left   use               d-pad right next weapon, held: reload
//   START        menu
//
// With games.txt on the disc (tools/mohdata/make.py) two players at one console
// play against each other: a menu asks for map, kind of game and players first. Lines
// "map <folder> <title>", "kind <g_gametype> <title>", "set <variable> <value>".
//
// A disc with walk.txt plays for itself (moh_walk.h).
#include <initializer_list>
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "moh_game.h"
#include "moh_play.h"
#include "moh_walk.h"
#include "moh_view.h"
#include "moh_events.h"
#include "moh_sound.h"
#include "moh_effects.h"
#include "moh_hud.h"
#include "moh_disc.h"
#include "moh_draw.h"
#include "moh_party.h"
#include "moh_save.h"
#include "moh_card.h"
#define matrix_t kos_matrix_t
#include <kos.h>
#undef matrix_t
#include "../../dc/sys/dc_crash.h"

KOS_INIT_FLAGS(INIT_DEFAULT);
#ifdef MOH_DIRTY
extern "C" void MOH_dirty(), MOH_stacks();       // moh_small.cpp
#endif

namespace {

bool picture(const char *path) {
    Disc disc;
    return discOpen(disc, path) && discRead(disc, vram_s, 640 * 480 * 2) == 640 * 480 * 2;
}

void loaded(int percent) {                  // the bar at the bottom of the briefing
    for (int y = 456; y < 468; ++y)
        for (int x = 0; x < 260; ++x) vram_s[y * 640 + 190 + x] = y < 458 || y > 465 || x < 2 || x > 257 ? 0x4208 : (x - 2) * 100 < percent * 256 ? 0x9800 : 0;
}

constexpr int kPorts = 4;
constexpr float kPushed = 64;
bool anyone = true;                         // one player, or before the game: every controller works

cont_state_t *plug(int n) {                 // whatever the ports are
    maple_device_t *device = maple_enum_type(n, MAPLE_FUNC_CONTROLLER);
    return device ? static_cast<cont_state_t *>(maple_dev_status(device)) : nullptr;
}

cont_state_t *controller(int player) {      // the one in the lowest port is player 1
    static int used;                        // the last that somebody touched
    if (!anyone || player) return plug(player);
    if (!plug(used)) used = 0;
    auto touched = [](const cont_state_t *s) { return s && (s->buttons || abs(s->joyx) > kPushed || abs(s->joyy) > kPushed || s->ltrig > 64 || s->rtrig > 64); };
    if (!touched(plug(used))) for (int n = 0; n < kPorts; ++n) if (touched(plug(n))) { used = n; break; }
    return plug(used);
}

uint32_t buttons(int player = 0) {
    cont_state_t *s = controller(player);
    return s ? s->buttons : 0;
}

bool waitForStart(const char *text, bool orY = false) {      // true: it was Y
    bfont_draw_str(vram_s + 640 * 420 + 320 - int(strlen(text)) * 6, 640, true, text);
    printf("[moh] waiting for START\n");
    auto pause = [] { soundVolume(1, options.music * 0.1f); thd_sleep(20); };
    soundMusic("sound/music/mus_maintheme.mp3");
    const uint32_t keys = CONT_START | CONT_A | (orY ? CONT_Y : 0);
    while (buttons() & keys) pause();
    uint32_t pressed;
    while (!(pressed = buttons() & keys)) pause();
    const bool y = !(pressed & (CONT_START | CONT_A));
    soundMusic(nullptr);
    for (int i = 0; i < 40; ++i) pause();       // until it is silent
    return y;
}

unsigned menuButtons(int player = 0) {       // the stick works like the d-pad
    static uint32_t all[kPlayers];
    const cont_state_t *s = controller(player);
    uint32_t now = s ? s->buttons : 0;
    if (s && s->joyy < -kPushed) now |= CONT_DPAD_UP;
    if (s && s->joyy > kPushed) now |= CONT_DPAD_DOWN;
    if (s && s->joyx < -kPushed) now |= CONT_DPAD_LEFT;
    if (s && s->joyx > kPushed) now |= CONT_DPAD_RIGHT;
    uint32_t &before = all[player], pressed = now & ~before;
    unsigned out = 0;
    before = now;
    static const struct { uint32_t from; unsigned to; } keys[] = {{CONT_START, HUD_START}, {CONT_DPAD_UP, HUD_UP}, {CONT_DPAD_DOWN, HUD_DOWN},
        {CONT_DPAD_LEFT, HUD_LEFT}, {CONT_DPAD_RIGHT, HUD_RIGHT}, {CONT_A, HUD_YES}, {CONT_B, HUD_NO}};
    for (auto &k : keys) if (pressed & k.from) out |= k.to;
    return out;
}

void write(int line, const char *text) { bfont_draw_str(vram_s + 640 * (200 + line * 30) + 40, 640, true, text); }

void credit(int y) {                        // at the bottom of the title
    static const char text[] = "Dreamcast Port by Pascal Papara";
    bfont_set_foreground_color(0xff0c);
    bfont_draw_str(vram_s + 640 * y + 320 - int(sizeof(text) - 1) * 6, 640, true, text);
    bfont_set_foreground_color(0xffff);
}

[[noreturn]] void stop(const char *why) {
    printf("[moh] Error: %s\n", why);
    DC_CrashText(va("%s\nIs all data on the disc? See mohaa/README.md", why));
    for (;;) {}
}

float stick(int v) {
    float a = fabsf(float(v)) - 12;
    return a <= 0 ? 0 : (v < 0 ? -a : a) / 116;
}

uint32_t ignored[kPlayers] = {~0u, ~0u};   // what closed a menu does nothing in the game until it is let go

bool looksAnew;                          // a saved game brings its own direction

PlayInput pad(int player, float seconds, bool stands) {
    static struct { float yaw, pitch, since; } all[kPlayers];       // since: of the d-pad to the right
    auto &[yaw, pitch, since] = all[player];
    const playerState_t *ps = SV_GameClientNum(player);
    if (looksAnew) { yaw = pitch = 0; since = -1; looksAnew = false; }
    auto command = [player](const char *text) { playSay(player, text); };
    const Stick look = partyOn() ? sticks[player] : Stick{options.inverted, options.speed};
    PlayInput in = {0, 0, 0, yaw, pitch, BUTTON_RUN};
    cont_state_t *s = controller(player);
    if (!s || stands) { since = -1; return in; }
    ignored[player] &= s->buttons;
    auto held = [&](uint32_t b) { return (s->buttons & ~ignored[player] & b) != 0; };
    float delta = SHORT2ANGLE(ps->delta_angles[PITCH]);
    float fine = look.speed * 0.2f * (ps->fov < 60 ? ps->fov / 80 : 1);    // slower with the scope
    yaw -= stick(s->joyx) * 150 * fine * seconds;
    pitch += stick(s->joyy) * (look.inverted ? -100 : 100) * fine * seconds;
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
    if (held(CONT_DPAD_RIGHT)) {
        if (since >= 0 && (since += seconds) > 0.35f) { command("reload"); since = -1; }
    } else {
        if (since > 0) command("weapnext");
        since = 0;
    }
    return in;
}

// the test disc plays for itself
bool checkpoint;                        // a script wants one
unsigned menuKeys;                      // ": menu 1" presses START and so on
bool waited;                            // for a picture of the place: no time for the game
void crashTest(const char *how) {           // to look at the screen of dc/sys/dc_crash.cpp
    if (!strcmp(how, "error")) Com_Error(ERR_FATAL, "a test");
    if (!strcmp(how, "abort")) abort();
    if (!strcmp(how, "hang")) for (;;) {}
    __asm__(".word 0xfffd");                // no such instruction
}

bool ownCommand(const char *text) {
    if (!strncmp(text, "menu ", 5)) menuKeys = atoi(text + 5);
    else if (!strcmp(text, "checkpoint")) checkpoint = true;
    else if (!strcmp(text, "back")) options.again = true;
    else if (!strcmp(text, "save")) options.save = true;
    else if (!strcmp(text, "load")) options.load = true;
    else if (!strncmp(text, "crash ", 6)) crashTest(text + 6);
    else if (!strncmp(text, "effect ", 7)) {                // "effect name distance", in front of the player
        const playerState_t *ps = SV_GameClientNum(0);
        char name[64];
        float far = 100, a = ps->viewangles[YAW] * float(M_PI) / 180;
        if (sscanf(text + 7, "%63s %f", name, &far) < 1) name[0] = 0;
        Vec at{ps->origin[0] + cosf(a) * far, ps->origin[1] + sinf(a) * far, ps->origin[2] + 60};
        if (!strcmp(name, "grenade") || !strcmp(name, "rocket")) eventExplosion(*name == 'r', at);
        else effectAt(va("models/fx/%s.tik", name), at, {-cosf(a), -sinf(a), 0});
    } else return false;
    return true;
}

void placed(bool last) {
#ifdef MOH_DIRTY
    MOH_stacks();
#endif
    if (walkFilm) {                         // the log takes time, and nobody shall see that
        if (last) printf("[moh] tour complete\n");
        return;
    }
    printf("[moh] %d surfaces, %d models, %d movers, %d figures, %d vertices, %d dropped\n",
           drawStats.surfaces, drawStats.models, drawStats.movers, drawStats.figures, drawStats.vertices, drawStats.dropped);
    MOH_Memory("place");
    thd_sleep(500);
    waited = true;
    if (last) printf("[moh] tour complete\n");
}

// 30 pictures a second, evenly: every one begins two pictures of the screen after
// the last, and is handed over in the same 16 ms before the screen takes it. So a
// step of the server may take longer without a jerk. What is too slow takes three.
// A picture may be made a little ahead: a quick one leaves its time to the next.
constexpr int64_t kScreen = 16683, kPhase = 13300, kOpen = 20600, kClosed = 36000,
    kCatchUp = 11000, kAhead = 12000;   // in us; after the start: handed over from here, until here
volatile uint64_t screenAt;
uint64_t pictureBegan;
int pictureScreen;                      // the same, counted in screens
unsigned late;                          // pictures that missed their time

void screenBegins(uint32_t, void *) { screenAt = timer_us_gettime64(); }
void waitUntil(uint64_t time) { while (timer_us_gettime64() < time) thd_pass(); }

// Returns the time since the last picture.
unsigned nextPicture() {
    int64_t now = timer_us_gettime64(), wanted = pictureBegan + 2 * kScreen;
    int64_t start = now > wanted + kCatchUp ? now : wanted, first = screenAt + kPhase;
    int64_t steps = (start - first + kScreen / 2) / kScreen;    // in step with the screen
    if (start < first - kScreen / 2) steps = 0;
    start = first + steps * kScreen;
    waitUntil(start - kAhead);
    int64_t passed = start - int64_t(pictureBegan);
    pictureBegan = start;
    pictureScreen += (passed + kScreen / 2) / kScreen;
    return passed < 0 ? 0 : passed > 200000 ? 200000 : passed;
}

// The screen that takes this picture, for the film.
int markNow() {
    int64_t over = int64_t(timer_us_gettime64() - pictureBegan) - kClosed;
    return (pictureScreen + (over > 0 ? over / kScreen + 1 : 0)) & 0xfffff;
}

void handOver() {
    int64_t used = timer_us_gettime64() - pictureBegan;
    if (used > kClosed) ++late;
    waitUntil(pictureBegan + kOpen);
}

Map map;

// ------------------------------------------------ several players: before the map

struct Setup {
    struct { char folder[24], title[40]; } maps[8];
    struct { int number; char title[32]; } kinds[6];
    char settings[256];
    int mapCount, kindCount, map, kind, players;
} setup;

bool readGames() {
    FILE *f = fopen("/cd/games.txt", "r");
    if (!f) return false;
    char text[128];
    while (fgets(text, sizeof(text), f)) {
        text[strcspn(text, "\r\n")] = 0;
        char value[80];
        if (setup.mapCount < 8 && sscanf(text, "map %23s %39[^\n]", setup.maps[setup.mapCount].folder, setup.maps[setup.mapCount].title) == 2) ++setup.mapCount;
        else if (setup.kindCount < 6 && sscanf(text, "kind %d %31[^\n]", &setup.kinds[setup.kindCount].number, setup.kinds[setup.kindCount].title) == 2) ++setup.kindCount;
        else if (sscanf(text, "set %79[^\n]", value) == 1) { Q_strcat(setup.settings, sizeof(setup.settings), " +set "); Q_strcat(setup.settings, sizeof(setup.settings), value); }
    }
    fclose(f);
    return setup.mapCount && setup.kindCount;
}

int plugged() {
    int n = 0;
    while (n < kPlayers && plug(n)) ++n;
    return n ? n : 1;
}

void chooseGame() {
    int row = 0;
    setup.players = plugged();
    printf("[moh] waiting for the choice of the game\n");
    while (buttons() & CONT_START) thd_sleep(20);
    menuButtons();
    credit(446);
    for (bool fresh = true;; fresh = false) {
        unsigned pressed = menuButtons();
        const int most = plugged();
        int *value[] = {&setup.map, &setup.kind, &setup.players};
        const int from[] = {0, 0, 1}, to[] = {setup.mapCount - 1, setup.kindCount - 1, most};
        if (pressed & HUD_START) return;
        if (pressed & HUD_UP) row = (row + 2) % 3;
        if (pressed & HUD_DOWN) row = (row + 1) % 3;
        int step = !!(pressed & (HUD_RIGHT | HUD_YES)) - !!(pressed & HUD_LEFT);
        if (step) { int &v = *value[row]; v += step; if (v > to[row]) v = from[row]; if (v < from[row]) v = to[row]; }
        if (setup.players > most) { setup.players = most; fresh = true; }
        if (fresh || pressed) {
            char line[80];
            static const char *const names[] = {"Map", "Game", "Players"};
            for (int i = 0; i < 3; ++i) {
                const char *what = i == 0 ? setup.maps[setup.map].title : i == 1 ? setup.kinds[setup.kind].title : va("%d", setup.players);
                Com_sprintf(line, sizeof(line), "%c %-8s < %s >", i == row ? '>' : ' ', names[i], what);
                Com_sprintf(line, sizeof(line), "%-46s", va("%s", line));
                bfont_set_foreground_color(i == row ? 0xff0c : 0xffff);
                bfont_draw_str(vram_s + 640 * (298 + i * 27) + 44, 640, true, line);
            }
            bfont_set_foreground_color(0xffff);
            bfont_draw_str(vram_s + 640 * 384 + 44, 640, true, "D-pad: choose and change    START: play");
            bfont_draw_str(vram_s + 640 * 410 + 44, 640, true, most > 1 ? va("%-39s", "") : "Two players: plug in another controller");
        }
        thd_sleep(20);
    }
}

// The test disc plays with everybody it asks for: ": players n" cannot be, the game is loaded by then.
void chosenByTour(FILE *f) {
    char text[128];
    long at = ftell(f);
    setup.players = kPlayers;
    if (fgets(text, sizeof(text), f) && sscanf(text, "# %d %d %d", &setup.map, &setup.kind, &setup.players) == 3) return;
    fseek(f, at, SEEK_SET);
}

const char *inFolder(const char *name) {        // the files of the chosen map; the last four stay valid
    static char paths[4][64];
    static unsigned next;
    char *path = paths[next++ % 4];
    if (setup.mapCount) Com_sprintf(path, sizeof(paths[0]), "/cd/%s/%s", setup.maps[setup.map].folder, name);
    else Com_sprintf(path, sizeof(paths[0]), "/cd/%s", name);
    return path;
}

// The scripts of the maps order the music from the console of the player.
void musicOrder(const char *text) {
    Cmd_TokenizeString(text);
    if (strcmp(Cmd_Argv(0), "stufftext")) return;
    static char order[128];
    Q_strncpyz(order, Cmd_Argv(1), sizeof(order));
    Cmd_TokenizeString(order);
    if (!strncmp(Cmd_Argv(0), "tmstart", 7)) soundMusic(Cmd_Argv(1));
    else if (!strcmp(Cmd_Argv(0), "tmstop")) soundMusic(nullptr);
}

// ------------------------------------------------------------- saved games


const char *describe() {                // what lies on the card, 32 letters
    const int s = (svs.time - svs.startTime) / 1000;
    int done = 0, all = 0;
    for (int i = 0; i < MAX_OBJECTIVES; ++i) {
        const char *o = sv.configstrings[CS_OBJECTIVES + i];
        const int flags = o ? atoi(Info_ValueForKey(o, "flags")) : 0;
        all += flags != 0; done += (flags & OBJ_FLAG_COMPLETED) != 0;
    }
    return va("Mission 3-3, %d:%02d, %d/%d done", s / 60, s % 60, done, all);
}

bool goBack() {                         // to the game in memory
    const uint64_t began = timer_ms_gettime64();
    soundReset();
    MOH_smallOn = false;
    const bool good = saveLoad();
    MOH_smallOn = true;
    // The mission saves by itself, also just before a death: with 10 of 100 nobody gets on from there.
    const int had = SV_GameClientNum(0)->stats[STAT_HEALTH];
    if (good) playerAtLeast(0.5f);
    eventsReset();
    hudReset();
    playerState_t *ps = SV_GameClientNum(0);
    for (int i = 0; i < 3; ++i) ps->delta_angles[i] = ANGLE2SHORT(ps->viewangles[i]);      // the pad begins at 0
    looksAnew = true;
    walkAnew();
    viewTick();
    printf("[moh] back in %d ms, saved with health %d\n", int(timer_ms_gettime64() - began), had);
    return good;
}

bool fromCard() {
    int size = 0;
    uint8_t *data = cardRead(size);
    const bool good = data && savePut(data, size);
    free(data);
    if (!good) hudSay(data ? "This saved game is from another version" : "The memory card could not be read");
    return good && goBack();
}

void saves() {                          // between two pictures
    char text[80];
    if (cardSaid(text, sizeof(text))) hudSay(text);
    if (options.load) { options.load = false; fromCard(); return; }
    if (options.again) { options.again = false; if (!goBack()) { while (cardBusy()) thd_sleep(10); arch_reboot(); } return; }
    static int soon;                    // first a picture with the news, then it stands still for a moment
    if ((!checkpoint && !options.save) || cardBusy()) { soon = 0; return; }       // what the card writes must not change
    if (!soon) hudSay(options.save ? "Saving ... do not switch off" : "Checkpoint");
    if (++soon < 4) return;
    soon = 0;
    const uint64_t began = timer_ms_gettime64();
#ifdef MOH_SAMPLE
    MOH_SampleReset();
#endif
    const bool good = saveGame();
#ifdef MOH_SAMPLE
    MOH_SamplePrint("saving");
#endif
    printf("[moh] saving took %d ms, health %d\n", int(timer_ms_gettime64() - began), SV_GameClientNum(0)->stats[STAT_HEALTH]);
    if (good) walkKept(); else hudSay("The game cannot be saved now");
    if (good && options.save) { const uint8_t *data; const int size = saveBytes(data); if (data) cardWrite(data, size, describe()); else hudSay("Not saved: not enough memory"); }
    checkpoint = options.save = false;
}

// -------------------------------------------------------------- settings
// Both games use one file. Written when a menu closes, if something has changed.

struct Settings {
    uint8_t version, inverted, speed, volume, music, subtitles;
    struct { uint8_t inverted, speed; } sticks[kPlayers];
} stored;

Settings settingsNow() {
    Settings s = {1, options.inverted, uint8_t(options.speed), uint8_t(options.volume), uint8_t(options.music), options.subtitles, {}};
    for (int n = 0; n < kPlayers; ++n) s.sticks[n] = {sticks[n].inverted, uint8_t(sticks[n].speed)};
    return s;
}

void settingsLoad() {
    Settings s;
    stored = settingsNow();
    if (!settingsRead(&s, sizeof(s)) || s.version != stored.version) { printf("[moh] no settings on a memory card\n"); return; }
    auto within = [](int v, int least, int most) { return v < least ? least : v > most ? most : v; };
    options.inverted = s.inverted; options.subtitles = s.subtitles;
    options.speed = within(s.speed, 1, 10); options.volume = within(s.volume, 0, 10); options.music = within(s.music, 0, 10);
    for (int n = 0; n < kPlayers; ++n) sticks[n] = {s.sticks[n].inverted != 0, within(s.sticks[n].speed, 1, 10)};
    stored = settingsNow();
    printf("[moh] settings from the memory card\n");
}

void settingsStore() {                  // the card must not be busy
    const Settings now = settingsNow();
    if (!memcmp(&now, &stored, sizeof(now))) return;
    stored = now;                       // also without a card: not again for the same
    settingsWrite(&now, sizeof(now));
}

[[noreturn]] void reboot(bool store) {  // what goes to the card arrives there first
    while (cardBusy()) thd_sleep(10);
    if (store) settingsStore();
    while (cardBusy()) thd_sleep(10);
    arch_reboot();
    __builtin_unreachable();
}

void *game(void *) {
    static char line[512];
    MOH_Memory("start");
    uint64_t begin = timer_ms_gettime64();
    MOH_SampleStart();
    if (!soundOpen("/cd/streams.dat")) printf("[moh] no voices and no music\n");
    FILE *tour = fopen("/cd/walk.txt", "r");
    const bool party = readGames();
    if (!tour) settingsLoad();
    if (picture("/cd/title.565") && !tour && !party) { credit(446); waitForStart("Press START"); }
    if (party) {
        if (tour) chosenByTour(tour); else chooseGame();
        Com_sprintf(line, sizeof(line), "+set dedicated 1 +set sv_maxclients %d +set g_gametype %d +set g_maxintermission 1000000%s +map %s", kPlayers, setup.kinds[setup.kind].number, setup.settings, setup.maps[setup.map].folder);
        for (char *c = line; (c = strstr(c, "+map ")); ++c) for (char *d = c + 5; *d; ++d) if (*d == '-') *d = '/';      // "dm-mohdm1" is maps/dm/mohdm1
    } else {
        setup.players = 1;
        Q_strncpyz(line, "+set dedicated 1 +set g_gametype 0 +map m3l3", sizeof(line));
    }
    if (!picture(inFolder("briefing.565"))) write(0, "Medal of Honor: loading the map ...");
    loaded(5);
    Com_Init(line);
    MOH_Memory("engine ready");
    discLog("engine ready");
    NET_Init();
    Com_Frame();
    if (!ge || !sv.state) stop("the map does not start");
    MOH_Memory("map ready");
    discLog("map ready");
    // the end of the mission would load the next map or an old game
    for (const char *name : {"gamemap", "map", "spmap", "devmap"}) { Cmd_RemoveCommand(name); Cmd_AddCommand(name, [] { hudOver(true); }); }
    for (const char *name : {"restart", "loadlastgame", "loadgame"}) { Cmd_RemoveCommand(name); Cmd_AddCommand(name, [] { hudOver(false); }); }
    if (!party) { Cmd_RemoveCommand("savegame"); Cmd_AddCommand("savegame", [] { checkpoint = true; }); saveMore = soundArchive; }
    loaded(50);
    if (const char *bad = map.open(inFolder("map.dat"))) stop(bad);
    MOH_Memory("meshes ready");
    discLog("meshes ready");
    loaded(65);
    if (!drawInit(map, inFolder("map.tex"), [] { picture(inFolder("briefing.565")); loaded(65); }, setup.players)) stop("map.tex does not fit");
    MOH_Memory("picture ready");
    discLog("picture ready");
    loaded(85);
    hudInit(map);
    if (!effectsInit(map)) stop("no memory for the effects");
    soundInit(inFolder("sounds.dat"));
    MOH_Memory("sounds ready");
    MOH_smallOn = true;
    discLog("sounds ready");
    discLoaded();
    if (!party) eventsInit();
    for (int n = 0; n < setup.players; ++n) if (!playJoin()) stop("the player cannot join");
    printf("[moh] %d players\n", playCount);
    loaded(100);
    if (FILE *f = tour) {
        walkLoad(f, ownCommand, placed);
        fclose(f);
        Cvar_Set("thereisnomonkey", "1");       // test commands are allowed
        Cvar_Set("cheats", "1");
    }
    viewTick();
    printf("[moh] loaded in %lu ms, %d entities\n", (unsigned long)(timer_ms_gettime64() - begin), ge->num_entities);
    MOH_SamplePrint("loading");
    MOH_stage = "loaded";

    bool resumed = false;
    if (!party) {
        saveGame();                     // the start is the first checkpoint
        cardLook();
        while (cardBusy()) thd_sleep(10);
    }
    if (!tour) resumed = waitForStart(!party && *cardLabel() ? "START: new mission    Y: saved game" : "Press START", !party && *cardLabel());
    anyone = setup.players == 1;
    if (resumed) fromCard();
    vblank_handler_add(screenBegins, nullptr);
    thd_sleep(40);
    pictureBegan = timer_us_gettime64();
    uint64_t since = pictureBegan, forServer = 0, forPlayer = 0, forPicture = 0;
    unsigned left = 0;
    MOH_stage = "running";
    for (int frame = 1;; ++frame) {
        unsigned passed = nextPicture();
        uint64_t now = timer_us_gettime64();
        if (waited) passed = 20000;
        waited = false;
        bool stands[kPlayers] = {}, stopped = false;
        if (partyOn()) for (int n = 0; n < playCount; ++n) stands[n] = partyMenu(n, menuButtons(n) | (tour ? walkButtons(n) : 0) | (n ? 0 : menuKeys));
        else stopped = hudMenu(menuButtons() | menuKeys);
        for (int n = 0; n < playCount; ++n) if (stopped || stands[n]) ignored[n] = ~0u;
        menuKeys = 0;
        if (options.restart) reboot(!tour);
        static bool open[kPlayers], closed;
        for (int n = 0; n < playCount; ++n) {
            const bool now = stopped || stands[n];
            closed |= open[n] && !now;
            open[n] = now;
        }
        if (closed && !cardBusy()) { closed = false; if (!tour) settingsStore(); }
        char news[80];
        if (party && cardSaid(news, sizeof(news))) for (int n = 0; n < playCount; ++n) partyMessage(n, news, true);
        if (!party) saves();
        soundVolume(options.volume * 0.1f, options.music * 0.1f);
        left += stopped ? 0 : passed;
        int ms = left / 1000, tick = svs.time;
        left %= 1000;
        com_frameTime += ms;
        Cbuf_Execute(ms);
        SV_Frame(ms);
        if (svs.time != tick) { viewTick(); eventsTick(); }
        for (int n = 0; n < playCount; ++n) while (const char *text = playCommand(n)) {
            if (tour) printf("[to player %d] %s\n", n + 1, text);
            if (!n) musicOrder(text);       // everybody is told, once is enough
            hudCommand(n, text);
        }
        uint64_t a = timer_us_gettime64();
        if (tour || !stopped) for (int n = 0; n < playCount; ++n)
            playMove(n, !tour ? pad(n, passed * 1e-6f, stands[n]) : n ? walkOther(n, passed * 1e-6f) : walkInput(passed * 1e-6f), svs.time + sv.timeResidual);
        uint64_t b = timer_us_gettime64();
        if (walkFilm) drawMark = markNow;
        viewFrame(map, sv.timeResidual / 50.f, handOver);
        uint64_t c = timer_us_gettime64();
        drawPace(c - now - drawStats.held);
#ifdef MOH_COMPARE
        static unsigned both[2][8];         // pictures, world, entities, all of the view, corners, player, server, surfaces
        if (frame > 330 && (frame & 15) > 1 && c - now < 200000) {
            unsigned *s = both[compareOff];
            const unsigned more[8] = {1, compareTime[0], compareTime[1], unsigned(c - b - drawStats.held), unsigned(drawStats.vertices), unsigned(b - a), unsigned(a - now), unsigned(drawStats.surfaces)};
            for (int k = 0; k < 8; ++k) s[k] += more[k];
        }
        compareTime[0] = compareTime[1] = 0;
        compareOff = frame >> 4 & 1;
        if (frame % 300 == 0 && both[0][0] && both[1][0]) for (int i = 0; i < 2; ++i) {
            const unsigned *s = both[i], n = s[0];
            printf("[compare %d] %s: world %u, entities %u, drawing %u, picture %u us, %u corners, %u surfaces, player %u, server %u (%u pictures)\n", kCompare, i ? "without" : "with   ",
                   s[1] / n, s[2] / n, (s[3] - s[1] - s[2]) / n, s[3] / n, s[4] / n, s[7] / n, s[5] / n, s[6] / n, n);
        }
#endif
        static unsigned slowest, waits, sums[4], drops; 
        if (c - now - drawStats.held > slowest) slowest = c - now - drawStats.held;
        waits += drawStats.waited; drops += drawStats.dropped > 0;
        for (int k = 0; k < 4; ++k) sums[k] += drawStats.part[k];
#ifdef MOH_SAMPLE                               // the pictures that came too late, and why
        static struct { int frame, server, player, picture; } bad[60];
        static int bads;
        if (int64_t(c - pictureBegan - drawStats.held) > kClosed && bads < 60) bad[bads++] = {frame, int(a - now), int(b - a), int(c - b - drawStats.held)};
        if (frame % 300 == 0) { for (int i = 0; i < bads; ++i) printf("[late] %d %d %d %d\n", bad[i].frame, bad[i].server, bad[i].player, bad[i].picture); bads = 0; }
        if (frame == MOH_SAMPLE) MOH_SampleReset();
        if (frame == MOH_SAMPLE + 60) MOH_SamplePrint("running");
#endif
        forServer += a - now; forPlayer += b - a; forPicture += c - b - drawStats.held;
        if (tour && !walkFilm && frame % 300 == 0) {       // the serial line is slow: a jerk
            const playerState_t *ps = SV_GameClientNum(0);
            discLog("300 frames");
            printf("[moh] 300 frames in %lu ms (server %lu, player %lu, picture %lu us each), at %d %d %d\n", (unsigned long)((c - since) / 1000), (unsigned long)(forServer / 300),
                   (unsigned long)(forPlayer / 300), (unsigned long)(forPicture / 300), int(ps->origin[0]), int(ps->origin[1]), int(ps->origin[2]));
            printf("[moh] slowest %u us, waited %u us, corners: world %u, models %u, figures %u, light %u; %u pictures incomplete, %u late, sight %d\n", slowest, waits / 300, sums[0] / 300, sums[1] / 300, sums[2] / 300, sums[3] / 300, drops, late, drawStats.far);
            late = 0;
            slowest = waits = drops = 0; memset(sums, 0, sizeof(sums));
            since = c;
            forServer = forPlayer = forPicture = 0;
            if (frame == 600) MOH_Memory("running");
        }
    }
}
}

int main() {
#ifdef MOH_DIRTY
    MOH_dirty();
#endif
    kthread_attr_t attr = {};
    attr.stack_size = 160 * 1024;           // the engine has large local arrays
    attr.label = "game";
    kthread_t *engine = thd_create_ex(&attr, game, nullptr);
    DC_CrashInit(engine);
    thd_join(engine, nullptr);
}
