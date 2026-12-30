// GPL 2 or later, like the engine.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "../../engine/mohaa/code/server/server.h"
#include "../../engine/mohaa/code/fgame/bg_public.h"
#include "moh_party.h"
#include "moh_draw.h"
#include "moh_hud.h"
#include "moh_play.h"

Stick sticks[kPlayers] = {{false, 5}, {false, 5}};

namespace {
constexpr uint32_t kWhite = 0xffffffff, kGold = 0xffb2990d, kYellow = 0xffffe060, kGrey = 0xffa0a0a0;
constexpr uint32_t kColours[kPlayers] = {0xffff7060, 0xff70a0ff};
constexpr int kLines = 3, kShown = 4000;
const Map *map;
int cross, scopePicture, white, needle;

enum Page { SIDE, WEAPON, PLAY, MENU, CONTROLS };
struct Player {
    Page page;
    int chosen, hurtTime, hurtFrom;
    bool joined, onlyWeapon;            // onlyWeapon: chosen from the menu, not after the side
    struct { char text[64]; int time; bool special; } lines[kLines];
} players[kPlayers];
bool over;
int overTime;

constexpr struct { const char *name, *command; } kSides[] = {{"Allies", "join_team allies"}, {"Axis", "join_team axis"}, {"Automatic", "auto_join_team"}};
constexpr struct { const char *name, *command; } kWeapons[] = {{"Rifle", "primarydmweapon rifle"}, {"Submachine gun", "primarydmweapon smg"}, {"Machine gun", "primarydmweapon mg"},
    {"Sniper rifle", "primarydmweapon sniper"}, {"Shotgun", "primarydmweapon shotgun"}, {"Rocket launcher", "primarydmweapon heavy"}};
enum { M_BACK, M_WEAPON, M_SIDE, M_LOOK, M_SPEED, M_VOLUME, M_CONTROLS, M_END, M_ITEMS };
constexpr const char *kMenu[] = {"Continue", "Weapon", "Side", "Look", "Speed", "Volume", "Controls", "End the match"};

int entries(Page p) { return p == SIDE ? ARRAY_LEN(kSides) : p == WEAPON ? ARRAY_LEN(kWeapons) : p == CONTROLS ? kControlLines : M_ITEMS; }

float width(const char *text) { return drawText(text, 0, 0, 0, false); }
void put(int picture, float x, float y, float w, float h, uint32_t argb = kWhite, float turn = 0) { if (picture >= 0) drawPicture(map->sprites[picture], x, y, w, h, argb, turn); }
void fill(float x, float y, float w, float h, uint32_t argb) { if (argb >> 24) put(white, x, y, w, h, argb); }
void centred(const char *text, float x, float y, uint32_t argb) { drawText(text, x - width(text) / 2, y, argb); }

// Cuts off what does not fit.
void fitted(const char *text, float x, float y, float room, uint32_t argb) {
    char line[64];
    Q_strncpyz(line, text, sizeof(line));
    while (*line && width(line) > room) line[strlen(line) - 1] = 0;
    drawText(line, x, y, argb);
}

bool teams() { return Cvar_VariableIntegerValue("g_gametype") >= GT_TEAM; }

void menu(int n, const Player &p, const Part2D &a) {
    const int count = entries(p.page), step = 18;
    const char *title = p.page == SIDE ? "Choose a side" : p.page == WEAPON ? "Choose a weapon" : p.page == CONTROLS ? "Controls" : "Menu";
    const float wide = p.page == CONTROLS ? 340 : 200;
    float x = (a.w - wide) / 2, y = (a.h - (count + 1) * step) / 2;
    fill(x - 10, y - 8, wide + 20, (count + 1) * step + 16, 0xb0000000);
    drawText(title, x, y, kColours[n]);
    y += step;
    if (p.page == CONTROLS) { hudControls(x, y, step); return; }
    for (int i = 0; i < count; ++i, y += step) {
        uint32_t colour = i == p.chosen ? kYellow : kWhite;
        if (i == p.chosen) drawText(">", x, y, colour);
        drawText(p.page == SIDE ? kSides[i].name : p.page == WEAPON ? kWeapons[i].name : kMenu[i], x + 14, y, colour);
        char text[24] = "";
        if (p.page == MENU && i == M_LOOK) Q_strncpyz(text, sticks[n].inverted ? "inverted" : "normal", sizeof(text));
        if (p.page == MENU && i == M_SPEED) Com_sprintf(text, sizeof(text), "< %d >", sticks[n].speed);
        if (p.page == MENU && i == M_VOLUME) Com_sprintf(text, sizeof(text), "< %d >", options.volume);
        drawText(text, x + 125, y, colour);
    }
}
}

void partyInit(const Map &m) {
    map = &m;
    cross = m.sprite("crosshair"); scopePicture = m.sprite("zoomoverlay"); white = m.sprite("white"); needle = m.sprite("compassneedle");
}

bool partyOn() { static const bool on = Cvar_VariableIntegerValue("g_gametype") != GT_SINGLE_PLAYER; return on; }

void partyOver() { if (!over) { over = true; overTime = svs.time; } }

void partyMessage(int player, const char *text, bool special) {
    Player &p = players[player];
    memmove(p.lines, p.lines + 1, sizeof(p.lines) - sizeof(p.lines[0]));
    auto &l = p.lines[kLines - 1];
    int n = 0;
    while (*text && n < int(sizeof(l.text)) - 1) {
        if (!strncmp(text, "Player ", 7) && text[7] >= '1' && text[7] <= '0' + kPlayers) { l.text[n++] = 'P'; text += 7; }      // as in the band
        else if (!strncmp(text, "'s' ", 4)) { l.text[n++] = '\''; text += 2; if (n < int(sizeof(l.text)) - 1) l.text[n++] = 's'; ++text; }
        else if (uint8_t(*text) >= ' ') l.text[n++] = *text++;
        else ++text;
    }
    l.text[n] = 0;
    l.time = svs.time;
    l.special = special;
}

bool partyMenu(int n, unsigned pressed) {
    Player &p = players[n];
    if (over) {
        if (pressed & (HUD_START | HUD_YES) && svs.time > overTime + 2000) options.restart = true;
        return true;
    }
    if (p.page == PLAY) {
        if (!(pressed & HUD_START)) return false;
        p.page = MENU;
        p.chosen = 0;
        return true;
    }
    const int count = entries(p.page);
    if (pressed & HUD_UP) p.chosen = (p.chosen + count - 1) % count;
    if (pressed & HUD_DOWN) p.chosen = (p.chosen + 1) % count;
    if (p.page == SIDE && pressed & HUD_YES) {
        playSay(n, kSides[p.chosen].command);
        p.page = WEAPON;
        p.chosen = 0;
        p.onlyWeapon = false;
    } else if (p.page == WEAPON && pressed & HUD_YES) {
        playSay(n, kWeapons[p.chosen].command);
        p.page = PLAY;
        p.joined = true;
    } else if (p.page != MENU && p.joined && pressed & HUD_START) {
        p.page = PLAY;
    } else if (p.page == WEAPON && pressed & HUD_NO) {
        p.page = p.onlyWeapon ? MENU : SIDE;
        p.chosen = p.onlyWeapon ? M_WEAPON : 0;
    } else if (p.page == SIDE && p.joined && pressed & HUD_NO) {
        p.page = MENU;
        p.chosen = M_SIDE;
    } else if (p.page == CONTROLS) {
        if (pressed & (HUD_YES | HUD_NO)) { p.page = MENU; p.chosen = M_CONTROLS; }
    } else if (p.page == MENU) {
        int step = !!(pressed & (HUD_RIGHT | HUD_YES)) - !!(pressed & HUD_LEFT), chosen = p.chosen;
        if (step && chosen == M_LOOK) sticks[n].inverted = !sticks[n].inverted;
        if (step && chosen == M_SPEED) sticks[n].speed = int(Com_Clamp(1, 10, sticks[n].speed + step));
        if (step && chosen == M_VOLUME) options.volume = int(Com_Clamp(0, 10, options.volume + step));
        if (pressed & HUD_YES && (chosen == M_WEAPON || chosen == M_SIDE)) { p.page = chosen == M_WEAPON ? WEAPON : SIDE; p.chosen = 0; p.onlyWeapon = chosen == M_WEAPON; }
        else if (pressed & HUD_YES && chosen == M_CONTROLS) p.page = CONTROLS;
        else if (pressed & HUD_YES && chosen == M_END) partyOver();
        else if (pressed & (HUD_NO | HUD_START) || (pressed & HUD_YES && chosen == M_BACK)) p.page = PLAY;
    }
    return true;
}

void partyDraw(int n) {
    const Part2D a = drawPart(n, playCount);
    const playerState_t *ps = SV_GameClientNum(n);
    const int *stat = ps->stats;
    Player &p = players[n];
    const bool alive = stat[STAT_HEALTH] > 0 && !(ps->pm_flags & PMF_SPECTATING), low = a.h < 480;
    const float middle = a.w / 2.f, centre = a.h / 2.f;
    char text[48];
    bool zoomed = alive && stat[STAT_INZOOM] && stat[STAT_INZOOM] <= 30;
    if (zoomed && scopePicture >= 0) {
        const float side = fminf(a.w, a.h * 4 / 3.f), from = (a.w - side) / 2;     // the round picture keeps its shape
        fill(0, 0, from, a.h, 0xff000000);
        fill(from + side, 0, from, a.h, 0xff000000);
        for (int k = 0; k < 4; ++k) drawPictureMirrored(map->sprites[scopePicture], from + (k & 1 ? side / 2 : 0), k & 2 ? centre : 0, side / 2, centre, kWhite, k & 1, k & 2);
        fill(from + side / 8, centre, side * 0.75f, 1, 0xff000000);
        fill(middle, 0, 1, a.h, 0xff000000);
    }
    if (ps->blend[3] > 0) {
        auto part = [&](int i) { return uint32_t(fmaxf(0, fminf(1, ps->blend[i])) * 255); };
        fill(0, 0, a.w, a.h, part(3) << 24 | part(0) << 16 | part(1) << 8 | part(2));
    }
    if (alive) {
        if (!zoomed && stat[STAT_CROSSHAIR]) put(cross, middle - 8, centre - 8, 16, 16);
        if (stat[STAT_DAMAGEDIR] && stat[STAT_DAMAGEDIR] != p.hurtFrom) p.hurtTime = svs.time;
        p.hurtFrom = stat[STAT_DAMAGEDIR];
        if (p.hurtFrom && svs.time - p.hurtTime < 1000)                 // from where the shot came
            put(needle, middle - 48, centre - 48, 96, 96, uint32_t(255 - (svs.time - p.hurtTime) / 4) << 24 | 0xff2010, p.hurtFrom / 10.f);
        float health = stat[STAT_MAXHEALTH] > 0 ? fminf(1, float(stat[STAT_HEALTH]) / stat[STAT_MAXHEALTH]) : 0, y = a.h - 26;
        fill(14, y + 4, 64, 8, 0x80000000);
        fill(14, y + 4, 64 * health, 8, health > 0.35f ? 0xff40b040 : 0xffd03020);
        Com_sprintf(text, sizeof(text), "%d", stat[STAT_HEALTH]);
        drawText(text, 84, y, kGold);
        const char *weapon = ps->activeItems[1] >= 0 ? sv.configstrings[CS_WEAPONS + ps->activeItems[1]] : nullptr;
        if (weapon && *weapon) {
            if (stat[STAT_MAXCLIPAMMO] > 1) Com_sprintf(text, sizeof(text), "%d | %d", stat[STAT_CLIPAMMO], stat[STAT_AMMO]);
            else if (stat[STAT_MAXAMMO] > 0) Com_sprintf(text, sizeof(text), "%d", stat[STAT_AMMO]);
            else text[0] = 0;
            drawText(text, a.w - 14 - width(text), y, kGold);
            if (!low || p.page == PLAY) drawText(weapon, a.w - 14 - width(weapon), y - 17, kGrey);
        }
    } else if (p.page == PLAY && !over) {
        centred(stat[STAT_HEALTH] > 0 ? "R: into the game" : "R: again", middle, centre + 30, kWhite);
    }
    float y = 8;
    for (const auto &l : p.lines) {
        int age = svs.time - l.time;
        if (!*l.text || age > kShown) continue;
        uint32_t alpha = age > kShown - 500 ? (kShown - age) * 255 / 500 : 255;
        fitted(l.text, 14, y, a.w - 28, alpha << 24 | ((l.special ? kYellow : kWhite) & 0xffffff));
        y += 17;
    }
    if (p.page != PLAY && !over) menu(n, p, a);
}

void partyShared() {
    char text[48];
    if (SV_GameClientNum(0)->pm_flags & PMF_INTERMISSION) partyOver();     // time or points reached
    if (playCount > 1) {
        fill(0, kBandTop, 640, kBandHigh, 0xff181c20);
        const float wide = 540.f / playCount;
        for (int n = 0; n < playCount; ++n) {
            const playerState_t *ps = SV_GameClientNum(n);
            const char *side = !teams() ? "" : ps->stats[STAT_TEAM] == TEAM_ALLIES ? " Allies" : ps->stats[STAT_TEAM] == TEAM_AXIS ? " Axis" : "";
            Com_sprintf(text, sizeof(text), "P%d%s %d:%d", n + 1, side, ps->stats[STAT_KILLS], ps->stats[STAT_DEATHS]);
            drawText(text, 12 + n * wide, kBandTop + 8, kColours[n]);
        }
        if (int limit = Cvar_VariableIntegerValue("timelimit")) {
            int left = limit * 60 - svs.time / 1000;
            if (left < 0) left = 0;
            Com_sprintf(text, sizeof(text), "%d:%02d", left / 60, left % 60);
            drawText(text, 628 - width(text), kBandTop + 8, kWhite);
        }
    }
    if (!over) return;
    int order[kPlayers] = {0, 1};
    auto points = [](int n) { const int *s = SV_GameClientNum(n)->stats; return s[STAT_KILLS] * 1000 - s[STAT_DEATHS]; };
    if (playCount > 1 && points(1) > points(0)) { order[0] = 1; order[1] = 0; }
    fill(140, 120, 360, 240, 0xe0000000);
    centred("The match is over", 320, 140, kYellow);
    for (int i = 0; i < playCount; ++i) {
        const int *s = SV_GameClientNum(order[i])->stats;
        Com_sprintf(text, sizeof(text), "%d.  Player %d", i + 1, order[i] + 1);
        drawText(text, 180, 180 + i * 26, kColours[order[i]]);
        Com_sprintf(text, sizeof(text), "%d kills, %d deaths", s[STAT_KILLS], s[STAT_DEATHS]);
        drawText(text, 320, 180 + i * 26, kWhite);
    }
    if (svs.time > overTime + 2000) centred("START: new match", 320, 320, kWhite);
}
