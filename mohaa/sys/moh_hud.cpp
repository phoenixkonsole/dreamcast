// GPL 2 or later, like the engine. The places are those of ui/hud_*.urc.
#include <initializer_list>
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "../../engine/mohaa/code/fgame/bg_public.h"
#include "moh_hud.h"
#include "moh_draw.h"
#include "moh_party.h"
#include "moh_card.h"
#include "moh_save.h"

Options options = {false, false, true, false, false, false, 5, 10, 8};

namespace {
constexpr uint32_t kWhite = 0xffffffff, kGold = 0xffb2990d, kYellow = 0xffffe060, kGrey = 0xffa0a0a0;
constexpr int kLines = 5, kShown = 5000;
const Map *map;
enum { BACK, FACE, NEEDLE, ARROW, BALL, HEALTH, METER, CROSS, SCOPE, WHITE, PICTURES };
int pictures[PICTURES], rifle, pistol, shotgun, bazooka, schreck, frag, stiel;
struct Line { char text[80]; int time; bool special; } lines[kLines];
bool shown, controls;                                   // controls: the page of the menu
bool asked;
int chosen, over, overTime, hurtTime, hurtFrom;             // over: 1 lost, 2 won

void put(int picture, float x, float y, float w, float h, uint32_t argb = kWhite, float turn = 0, float from = 0, float to = 1) {
    if (picture >= 0) drawPicture(map->sprites[picture], x, y, w, h, argb, turn, from, to);
}
void fill(float x, float y, float w, float h, uint32_t argb) { if (argb >> 24) put(pictures[WHITE], x, y, w, h, argb); }
void centred(const char *text, float y, uint32_t argb) { drawText(text, 320 - drawText(text, 0, 0, 0, false) / 2, y, argb); }
void rightOf(const char *text, float x, float y, uint32_t argb) { drawText(text, x - drawText(text, 0, 0, 0, false), y, argb); }

// Breaks at blanks. Returns the next line's y.
float wrapped(const char *text, float x, float y, float width, uint32_t argb, bool really) {
    char line[96];
    while (*text) {
        int length = 0, blank = 0;
        while (text[length] && text[length] != '\n' && length < 94) {
            line[length] = text[length];
            line[length + 1] = 0;
            if (text[length] == ' ') blank = length;
            if (drawText(line, 0, 0, 0, false) > width) { if (blank) length = blank; break; }
            ++length;
        }
        line[length] = 0;
        if (really) drawText(line, x, y, argb);
        y += 18;
        text += length;
        if (*text == '\n' || *text == ' ') ++text;
        else if (!length) break;
    }
    return y;
}

void message(const char *text, bool special) {
    memmove(lines, lines + 1, sizeof(lines) - sizeof(lines[0]));
    Line &l = lines[kLines - 1];
    int n = 0;
    for (; *text && n < int(sizeof(l.text)) - 1; ++text) if (uint8_t(*text) >= ' ') l.text[n++] = *text;
    l.text[n] = 0;
    l.time = svs.time;
    l.special = special;
}

// What the game has counted: the answer to "stats", in the words of the original.
struct { int objectives, completed, shots, hits, wounds, destroyed, killed, parts[7]; float accuracy; char weapon[32]; bool there; } stats;

void readStats() {
    auto number = [](int n) { return atoi(Cmd_Argv(n)); };
    stats.objectives = number(1); stats.completed = number(2); stats.shots = number(3); stats.hits = number(4);
    stats.accuracy = atof(Cmd_Argv(5));
    Q_strncpyz(stats.weapon, Cmd_Argv(6), sizeof(stats.weapon));
    stats.wounds = number(7); stats.destroyed = number(8); stats.killed = number(9);
    for (int i = 0; i < 7; ++i) stats.parts[i] = int(atof(Cmd_Argv(10 + i)) + 0.5f);
    stats.there = true;
}

void statistics(float y) {
    char text[48];
    auto row = [&](float x, const char *name) { drawText(name, x, y, kGold); rightOf(text, x + 220, y, kWhite); };
    if (!stats.there) return;
    fill(60, y - 14, 520, 2, kGold);
    const int numbers[] = {stats.shots, stats.hits, 0, stats.killed, stats.wounds, stats.destroyed};
    static const char *const names[] = {"Shots fired", "Hits", "Accuracy", "Enemies killed", "Times you were hit", "Objects destroyed"};
    static const char *const parts[] = {"Head", "Torso", "Left leg", "Right leg", "Groin", "Left arm", "Right arm"};
    float top = y;
    for (int i = 0; i < 6; ++i, y += 24) {
        if (i == 2) Com_sprintf(text, sizeof(text), "%.1f %%", stats.accuracy); else Com_sprintf(text, sizeof(text), "%d", numbers[i]);
        row(70, names[i]);
    }
    if (stats.objectives) { Com_sprintf(text, sizeof(text), "%d / %d", stats.completed, stats.objectives); row(70, "Objectives"); }
    y = top;
    for (int i = 0; i < 7; ++i, y += 24) { Com_sprintf(text, sizeof(text), "%d %%", stats.parts[i]); row(350, parts[i]); }
    y += 10;
    if (stats.hits) { Com_sprintf(text, sizeof(text), "Preferred weapon: %s", stats.weapon); centred(text, y, kWhite); }
    fill(60, y + 26, 520, 2, kGold);
}

const char *config(int n) { return sv.configstrings[n] ? sv.configstrings[n] : ""; }

float objectives(float x, float y, bool really) {
    int current = atoi(config(CS_CURRENT_OBJECTIVE));
    if (really) drawText("Mission Objectives:", x, y, kWhite);
    y += 24;
    for (int i = 0; i < MAX_OBJECTIVES; ++i) {
        const char *s = config(CS_OBJECTIVES + i);
        int flags = atoi(Info_ValueForKey(s, "flags"));
        if (!flags || flags & OBJ_FLAG_HIDDEN) continue;
        bool done = flags & OBJ_FLAG_COMPLETED;
        if (really) {
            static const int box[2] = {map->sprite("checkbox_unchecked"), map->sprite("checkbox_checked")};
            put(box[done], x, y, 16, 16);
        }
        y = wrapped(Info_ValueForKey(s, "text"), x + 24, y, 430, done ? kGrey : i == current ? kYellow : kWhite, really) + 4;
    }
    return y;
}

void ammunition(const playerState_t *ps) {
    const int *stat = ps->stats;
    const char *name = config(CS_WEAPONS + ps->activeItems[1]);
    if (ps->activeItems[1] < 0 || !*name) return;
    char text[24];
    rightOf(name, 552, 424, kGold);
    if (stat[STAT_MAXCLIPAMMO] <= 0 && stat[STAT_MAXAMMO] <= 0) return;
    struct { const char *part; int picture; } const kinds[] = {
        {"Thompson", pistol}, {"MP40", pistol}, {"Colt", pistol}, {"P38", pistol}, {"Hi-Standard", pistol}, {"Shotgun", shotgun},
        {"Bazooka", bazooka}, {"Panzerschreck", schreck}, {"Frag", frag}, {"Stiel", stiel}};
    int picture = rifle, clip = stat[STAT_CLIPAMMO], most = stat[STAT_MAXCLIPAMMO];
    for (auto &k : kinds) if (strstr(name, k.part)) picture = k.picture;
    bool thrown = picture == frag || picture == stiel || most <= 1;
    if (!thrown) {
        Com_sprintf(text, sizeof(text), "%d", clip);
        rightOf(text, 510, 444, kGold);
        drawText("|", 514, 444, kGold);
    }
    Com_sprintf(text, sizeof(text), "%d", stat[STAT_AMMO]);
    drawText(text, 522, 444, kGold);
    if (picture < 0) return;
    const Sprite &s = map->sprites[picture];                // tiles from the bottom, as many as are left
    float w = s.wide * 2, h = s.high * 2, x = 560, bottom = 462, high = most > 0 ? 80.f * clip / most : 0;
    if (thrown) { if (stat[STAT_AMMO] > 0 || clip > 0) put(picture, x + 32 - w / 2, bottom - h, w, h); return; }
    for (float y = 0; y < high - 0.5f; y += h) {
        float part = fminf(1, (high - y) / h);
        for (float at = 0; at + w <= 64.5f; at += w) put(picture, x + at, bottom - y - h, w, h, kWhite, 0, 1 - part, 1);
    }
}

void compass(const playerState_t *ps) {
    const int *stat = ps->stats;
    constexpr float x = 8, y = 8, r = 44;
    put(pictures[BACK], x, y, 128, 128);
    put(pictures[FACE], x, y, 128, 128, kWhite, ps->viewangles[YAW] - SHORT2ANGLE(stat[STAT_COMPASSNORTH]));
    if (stat[STAT_OBJECTIVECENTER]) {
        put(pictures[ARROW], x, y, 128, 128, kWhite, stat[STAT_OBJECTIVECENTER] / 10.f - 180);
        for (int which : {STAT_OBJECTIVELEFT, STAT_OBJECTIVERIGHT}) {
            float a = (stat[which] / 10.f - 180) * float(M_PI) / 180;
            put(pictures[BALL], x + 60 + sinf(a) * r, y + 60 - cosf(a) * r, 8, 8);
        }
    }
    if (stat[STAT_DAMAGEDIR] && stat[STAT_DAMAGEDIR] != hurtFrom) hurtTime = svs.time;
    hurtFrom = stat[STAT_DAMAGEDIR];
    if (hurtFrom && svs.time - hurtTime < 1000)             // from where the shot came
        put(pictures[NEEDLE], x, y, 128, 128, uint32_t(255 - (svs.time - hurtTime) / 4) << 24 | 0xff2010, hurtFrom / 10.f);
}

void scope() {
    static const struct { int x, y; bool right, down; } corners[] = {{0, 0, false, false}, {320, 0, true, false}, {0, 240, false, true}, {320, 240, true, true}};
    if (pictures[SCOPE] < 0) return;
    for (auto &c : corners) drawPictureMirrored(map->sprites[pictures[SCOPE]], c.x, c.y, 320, 240, kWhite, c.right, c.down);
    fill(80, 239.5f, 480, 1, 0xff000000);
    fill(319.5f, 0, 1, 480, 0xff000000);
}

enum { GO_ON, SAVE, LOAD, LOOK, SPEED, VOLUME, MUSIC, WORDS, CONTROLS, RESTART, ITEMS };

void menu() {
    static const char *const names[] = {"Continue", "Save", "Load", "Look up and down", "Speed of the view", "Volume", "Music", "Subtitles", "Controls", "Restart the mission"};
    fill(0, 0, 640, 480, 0xa0000000);
    if (controls) {
        fill(60, 80, 520, 2, kGold);
        drawText("Controls", 80, 94, kYellow);
        hudControls(80, 128, 24);
        fill(60, 128 + kControlLines * 24 + 8, 520, 2, kGold);
        drawText("B: back", 80, 128 + kControlLines * 24 + 22, kGrey);
        return;
    }
    fill(60, 40, 520, 2, kGold);
    float y = objectives(80, 54, true) + 14;
    fill(60, y, 520, 2, kGold);
    y += 14;
    for (int i = 0; i < ITEMS; ++i, y += 21) {
        uint32_t colour = i == chosen ? kYellow : kWhite;
        char text[40] = "";
        if (i == chosen) drawText(">", 80, y, colour);
        drawText(names[i], 100, y, colour);
        if (i == SAVE || i == LOAD) Q_strncpyz(text, cardBusy() ? "memory card is busy ..." : *cardLabel() ? cardLabel() : i == SAVE ? "memory card" : "no saved game", sizeof(text));
        if (i == WORDS) strcpy(text, options.subtitles ? "on" : "off");
        if (i == LOOK) strcpy(text, options.inverted ? "inverted" : "normal");
        if (i == SPEED) Com_sprintf(text, sizeof(text), "< %d >", options.speed);
        if (i == VOLUME) Com_sprintf(text, sizeof(text), "< %d >", options.volume);
        if (i == MUSIC) Com_sprintf(text, sizeof(text), "< %d >", options.music);
        drawText(text, i == SAVE || i == LOAD ? 200 : 340, y, i == LOAD && !*cardLabel() ? kGrey : colour);
    }
    drawText("D-pad: choose and change    A: select    B: back to the game", 80, fminf(y + 10, 440), kGrey);
}
}

void hudControls(float x, float y, float step) {
    static const char *const lines[kControlLines][2] = {{"Stick", "look around"}, {"Y / A", "walk forwards / back"}, {"X / B", "step left / right"}, {"R", "fire"},
        {"L", "aim or second fire"}, {"D-pad up / down", "jump / crouch"}, {"D-pad left", "use"}, {"D-pad right", "next weapon, hold: reload"}, {"START", "menu"}};
    for (auto &l : lines) { drawText(l[0], x, y, kWhite); drawText(l[1], x + 130, y, kGrey); y += step; }
}

void hudInit(const Map &m) {
    static const char *const names[PICTURES] = {"compassback", "compassface", "compassneedle", "compassobjarrow", "compassobjball", "healthback", "healthmeter", "crosshair", "zoomoverlay", "white"};
    map = &m;
    partyInit(m);
    for (int i = 0; i < PICTURES; ++i) pictures[i] = m.sprite(names[i]);
    rifle = m.sprite("clip_rifle"); pistol = m.sprite("clip_pistol"); shotgun = m.sprite("clip_shotgun"); bazooka = m.sprite("clip_bazooka");
    schreck = m.sprite("clip_panzerschreck"); frag = m.sprite("clip_fraggrenade"); stiel = m.sprite("clip_steilhandgranate");
}

void hudCommand(int player, const char *text) {
    auto message = [&](const char *t, bool special) { if (partyOn()) partyMessage(player, t, special); else ::message(t, special); };
    Cmd_TokenizeString(text);
    const char *what = Cmd_Argv(0);
    // the first character says how the message is shown
    if (!strcmp(what, "printdeathmsg") && strchr("sSpPwW", *Cmd_Argv(5))) {      // what, with what ("x": nothing), who, whom, kind
        const bool other = tolower(*Cmd_Argv(5)) == 'p';
        const char *with = *Cmd_Argv(2) == 'x' || !other ? "" : Cmd_Argv(2);
        message(va("%s %s%s%s%s", Cmd_Argv(4), Cmd_Argv(1), other ? " " : "", other ? Cmd_Argv(3) : "", with), false);
    } else if (!strcmp(what, "print") || !strcmp(what, "printdeathmsg")) { const char *t = Cmd_Argv(1); if (*t) message(t, uint8_t(*t) < ' ' && *t != '\n'); }
    else if (!strcmp(what, "cp")) message(Cmd_Argv(1), true);
    else if (!strcmp(what, "stats")) readStats();
}

struct Words { char text[200]; int until; } said[3];           // time of the server

void hudSubtitle(const char *text, int ms) {
    for (const Words &w : said) if (w.until > svs.time && !strcmp(w.text, text)) return;
    memmove(said, said + 1, sizeof(said) - sizeof(said[0]));
    int n = 0;
    for (; *text && n < int(sizeof(said[2].text)) - 1; ++text) if (uint8_t(*text) >= ' ') said[2].text[n++] = *text;
    said[2].text[n] = 0;
    said[2].until = svs.time + ms + 700;
#ifdef MOH_SOUNDLOG
    printf("[moh] subtitle: %s\n", said[2].text);
#endif
}

// From the bottom up, above health and ammunition.
static void subtitles() {
    float y = 420;
    for (int i = 2; i >= 0; --i) {
        if (said[i].until <= svs.time || !options.subtitles) continue;
        const float width = fminf(380, drawText(said[i].text, 0, 0, 0, false)), high = wrapped(said[i].text, 0, 0, 380, 0, false);
        y -= high + 8;
        fill(314 - width / 2, y - 2, width + 12, high + 4, 0x90000000);
        wrapped(said[i].text, 320 - width / 2, y, 380, kWhite, true);
    }
}

void hudSay(const char *text) { message(text, true); }

void hudReset() {
    shown = controls = false;
    over = 0;
    asked = false;
    stats.there = false;
    memset(lines, 0, sizeof(lines));
    memset(said, 0, sizeof(said));
    Cvar_Set("g_failed", "0");
    Cvar_Set("g_success", "0");
}

void hudOver(bool won) {
    if (partyOn()) { partyOver(); return; }
    if (over) return;
    over = won ? 2 : 1;
    overTime = svs.time;
}

bool hudMenu(unsigned pressed) {
    if (!over && Cvar_VariableIntegerValue("g_failed")) hudOver(false);
    if (!over && Cvar_VariableIntegerValue("g_success")) hudOver(true);
    if (over) {
        bool ready = svs.time > overTime + (over == 2 ? 2500 : 1000);   // the picture fades out first
        if (!asked) { asked = true; Cmd_TokenizeString("stats"); ge->ClientCommand(SV_GentityNum(0)); }
        if (pressed & (HUD_START | HUD_YES) && ready) (over == 1 && saveThere() ? options.again : options.restart) = true;
        if (pressed & HUD_NO && ready) options.restart = true;
        return over == 2 && ready;
    }
    if (pressed & HUD_START) { shown = !shown; controls = false; chosen = 0; if (shown) cardLook(); return shown; }
    if (!shown) return false;
    if (controls) { if (pressed & (HUD_YES | HUD_NO)) controls = false; return true; }
    if (pressed & HUD_UP) chosen = (chosen + ITEMS - 1) % ITEMS;
    if (pressed & HUD_DOWN) chosen = (chosen + 1) % ITEMS;
    int step = !!(pressed & (HUD_RIGHT | HUD_YES)) - !!(pressed & HUD_LEFT);
    if (step && chosen == LOOK) options.inverted = !options.inverted;
    if (step && chosen == WORDS) options.subtitles = !options.subtitles;
    if (step && chosen == SPEED) options.speed = int(Com_Clamp(1, 10, options.speed + step));
    if (step && chosen == VOLUME) options.volume = int(Com_Clamp(0, 10, options.volume + step));
    if (step && chosen == MUSIC) options.music = int(Com_Clamp(0, 10, options.music + step));
    if (pressed & HUD_NO || (pressed & HUD_YES && chosen == GO_ON)) shown = false;
    if (pressed & HUD_YES && chosen == CONTROLS) controls = true;
    if (pressed & HUD_YES && chosen == RESTART) options.restart = true;
    if (pressed & HUD_YES && !cardBusy() && (chosen == SAVE || (chosen == LOAD && *cardLabel()))) { (chosen == SAVE ? options.save : options.load) = true; shown = false; }
    return shown;
}

void hudShared() { partyShared(); }

void hudDraw(int view) {
    if (partyOn()) { partyDraw(view); return; }
    const playerState_t *ps = SV_GameClientNum(0);
    const int *stat = ps->stats;
    bool alive = stat[STAT_HEALTH] > 0, camera = ps->pm_flags & PMF_CAMERA_VIEW;
    bool zoomed = stat[STAT_INZOOM] && stat[STAT_INZOOM] <= 30 && !camera;
    if (zoomed) scope();
    if (ps->blend[3] > 0) {
        auto part = [&](int i) { return uint32_t(fmaxf(0, fminf(1, ps->blend[i])) * 255); };
        fill(0, 0, 640, 480, part(3) << 24 | part(0) << 16 | part(1) << 8 | part(2));
    }
    if (int bar = stat[STAT_LETTERBOX] * 480 / 0x7fff) { fill(0, 0, 640, bar, 0xff000000); fill(0, 480 - bar, 640, bar, 0xff000000); }
    else if (alive && !camera && !(ps->pm_flags & PMF_NO_HUD)) {
        if (!zoomed && stat[STAT_CROSSHAIR]) put(pictures[CROSS], 312, 232, 16, 16);
        compass(ps);
        put(pictures[HEALTH], 16, 384, 16, 64);
        float part = stat[STAT_MAXHEALTH] > 0 ? fminf(1, float(stat[STAT_HEALTH]) / stat[STAT_MAXHEALTH]) : 0;
        put(pictures[METER], 16, 384, 16, 64, kWhite, 0, 1 - part, 1);
        char text[16];
        Com_sprintf(text, sizeof(text), "%d", stat[STAT_HEALTH]);
        drawText("Health", 40, 410, kGold);
        drawText(text, 40, 432, kGold);
        ammunition(ps);
    }
    if (!shown && !over) {
        float y = 150;
        for (const Line &l : lines) {
            int age = svs.time - l.time;
            if (!*l.text || age > kShown) continue;
            uint32_t alpha = age > kShown - 500 ? (kShown - age) * 255 / 500 : 255;
            y = wrapped(l.text, 24, y, 420, alpha << 24 | ((l.special ? kYellow : kWhite) & 0xffffff), true);
        }
    }
    if (!shown && !over) subtitles();
    if (over == 1 && svs.time > overTime + 1000) { fill(0, 0, 640, 480, 0xa0000000); centred("You have failed the mission.", 70, kWhite); statistics(134); centred(saveThere() ? "START: back to the last checkpoint    B: restart the mission" : "START: try again", 390, kYellow); }
    if (over == 2 && svs.time > overTime + 2500) { fill(0, 0, 640, 480, 0xc0000000); centred("Mission complete", 70, kYellow); statistics(134); centred("START: play again", 390, kWhite); }
    if (shown) menu();
}
