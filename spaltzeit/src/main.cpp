// SPALTZEIT, Kapitel 1. Start, Eingabe, Ton und Zeitmessung.
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <dc/maple.h>
#include <dc/flashrom.h>
#include <dc/maple/controller.h>
#include <dc/maple/keyboard.h>
#include <dc/maple/mouse.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/sound.h>
#include "music.h"
#include "score.h"
#include <kos.h>
#include <malloc.h>

#include "assets.h"
#include "render.h"
#include "save.h"
#include "text.h"
#if defined PILOT || defined TOUR
#include "../tests/pilot.h"
#endif

namespace {
Game game;
sfxhnd_t sfx[SOUNDS], ambient, hum, rotor, blaze, drum, wind, din, market;
int ambientChannel = -1, humChannel = -1, rotorChannel = -1, blazeChannel = -1, drumChannel = -1, dinChannel = -1, marketChannel = -1;

constexpr int LOOPING = 8, TONES = SOUNDS + LOOPING;
constexpr const char *SFX[SOUNDS] = {"shot", "screech", "bark", "roar", "call", "step", "stomp", "reload", "hurt", "whistle", "ak", "gun", "boom", "jet", "scream", "agony", "agony2", "whoosh", "snap", "bowshot", "thunk", "shout", "chant", "bolts", "tearing", "clash", "block", "cut", "horn", "crack", "splash", "gallop", "neigh", "cheer", "bells", "creak", "stepstone", "stepsnow", "musketshot", "muskets", "ramrod", "cannonshot", "shell", "garandshot", "ping", "tommyshot", "karshot", "mgburst", "rampfall", "plane", "hound", "gnarl", "yelp", "beneath", "ringing", "yap", "shriek", "growl", "zap", "plasmashot", "klaxon", "gatehum", "shiphum", "fallin", "thunder", "rumble", "railshot", "laser", "servo", "beamshot", "scrap", "chime", "charge", "groan", "hover", "pulseshot", "sentryshot", "gong", "alienhorn", "chains"};
struct Loop { const char *name; sfxhnd_t *handle; } LOOPS[] = {{"ambient", &ambient}, {"rift", &hum}, {"rotor", &rotor}, {"fire", &blaze}, {"drums", &drum}, {"wind", &wind}, {"din", &din}, {"market", &market}};
bool kept[TONES];                  // aus dem gemeinsamen Paket, bleibt im Tonspeicher
int loaded;                             // Kapitel im Speicher

sfxhnd_t &slot(int k) { return k < SOUNDS ? sfx[k] : *LOOPS[k - SOUNDS].handle; }

// Texturen und Töne eines Pakets, während es gelesen wird
void take(const char *name, const uint8_t *data, size_t size) {
    if (gfx::pass(name, data, size)) return;
    const char *dot = strrchr(name, '.');
    for (int k = 0; k < TONES; ++k) {
        const char *want = k < SOUNDS ? SFX[k] : LOOPS[k - SOUNDS].name;
        if (dot && !strncmp(want, name, dot - name) && !want[dot - name]) {
            if (slot(k) != SFXHND_INVALID && !kept[k]) snd_sfx_unload(slot(k));       // zweiter Anlauf nach einem Lesefehler
            slot(k) = snd_sfx_load_buf(const_cast<char *>(reinterpret_cast<const char *>(data)));
            if (slot(k) == SFXHND_INVALID) printf("[spaltzeit] Kein Platz für %s\n", name);
        }
    }
}

const char *const TITLES[] = {"", "SPALTZEIT", "Kapitel 2\nDie Pyramide", "Kapitel 3\nDas Eis", "Kapitel 4\nCamelot", "Kapitel 5\nRauch und Musketen", "Kapitel 6\nDer Strand", "Kapitel 7\nDer letzte Tag", "Kapitel 8\nNeonregen", "Kapitel 9\nDer Ring"};
void progress(float done) {
    static float shown = 0;
    if (done < shown) shown = 0;
    if (done - shown < .04f && done < 1) return;
    shown = done;
    gfx::loading(TITLES[loaded], done);
}

void load(int chapter) {
    if (loaded == chapter) return;
    const uint64_t begin = timer_us_gettime64();
    loaded = chapter;
    // Das Titelstück bleibt immer im Speicher und trägt über das Laden; alles andere wird gleich überschrieben
    size_t length;
    const uint8_t *const theme = asset("titel.snm", length);
    music::drop(theme);
    music::play(theme, .7f);
    for (int k = 0; k < 3; ++k) gfx::loading(TITLES[chapter], 0);      // das alte Bild ist damit sicher fertig
    for (int *c : {&ambientChannel, &humChannel, &rotorChannel, &blazeChannel, &drumChannel, &dinChannel, &marketChannel}) if (*c >= 0) { snd_sfx_stop(*c); snd_sfx_chn_free(*c); *c = -1; }
    for (int k = 0; k < TONES; ++k) if (!kept[k] && slot(k) != SFXHND_INVALID) { snd_sfx_unload(slot(k)); slot(k) = SFXHND_INVALID; }
    gfx::clear();
    for (World &w : maps) w = World{};
    char name[16];
    snprintf(name, sizeof name, "kapitel%d", chapter);
    bool ok = openPack(CHAPTER, name, take, progress);
    static const char *const file[] = {"night.bin", "world.bin", "valley.bin", "ice.bin", "city.bin", "war.bin", "shore.bin", "impact.bin", "neon.bin", "ring.bin"};
    size_t size;
    for (int act = 0; ok && act < Game::ACTS; ++act)
        if (const uint8_t *data = asset(file[act], size)) ok = maps[act].load(data, size);
    if (const uint8_t *data = ok ? asset("city.dat", size) : nullptr) ok = city::plans[0].load(data, size);
    if (const uint8_t *data = ok ? asset("neon.dat", size) : nullptr) ok = city::plans[1].load(data, size);
    if (const uint8_t *data = ok ? asset("ring.dat", size) : nullptr) ok = city::plans[2].load(data, size);
    if (!ok) for (;;) gfx::loading("Die Disc lässt sich nicht lesen.\nBitte neu starten.", 0);
    gfx::chapter();
    const struct mallinfo mem = mallinfo();
    printf("[spaltzeit] Kapitel %d geladen in %u ms, Heap %d KB, Texturspeicher frei %u KB, Tonspeicher frei %u KB\n", chapter,
           unsigned((timer_us_gettime64() - begin) / 1000), mem.uordblks / 1024, unsigned(pvr_mem_available() / 1024), unsigned(snd_mem_available() / 1024));
}

// Alle Geräusche gemeinsam; so bleibt in der Belagerung Luft, wenn vieles zugleich klingt
constexpr float EFFECTS = .5f;

void loopSound(int &channel, sfxhnd_t h, int volume) {
    if (h == SFXHND_INVALID) return;
    if (channel < 0) {
        if ((channel = snd_sfx_chn_alloc()) < 0) return;
        sfx_play_data_t d{};
        d.chn = channel;
        d.idx = h;
        d.vol = int(volume * EFFECTS);
        d.pan = 128;
        d.loop = 1;
        snd_sfx_play_ex(&d);
    }
}

void endLoop(int &channel) {
    if (channel < 0) return;
    snd_sfx_stop(channel);
    snd_sfx_chn_free(channel);
    channel = -1;
}

// Schleife, deren Lautstärke in Stufen folgt; neu gestartet wird nur beim Stufenwechsel
void followSound(int &channel, sfxhnd_t h, float volume) {
    static int levels[5];
    int &level = levels[&channel == &blazeChannel ? 1 : &channel == &drumChannel ? 2 : &channel == &dinChannel ? 3 : &channel == &marketChannel ? 4 : 0], now = int(clamp(volume, 0, 1) * 4 + .5f);
    if (now == level && (channel >= 0) == (now > 0)) return;
    endLoop(channel);
    level = now;
    if (now) loopSound(channel, h, now * 55);
}

void playSounds() {
    size_t length;
    const char *want = score::track(game);
    const float clear = 1 - .85f * game.deaf;            // taube Ohren und unter Wasser
    music::play(want ? asset(want, length) : nullptr, score::level(game) * clear);
    // Getöse der Schlacht und das Leben auf dem Markt
    const bool play = game.screen == Game::PLAY, field = play && game.act == Game::ICE && game.lake >= ice::MELEE && game.lake <= ice::BREAKING, front = play && game.act == Game::WAR && game.field >= war::HOLD && game.field <= war::VILLAGE, coast = play && game.act == Game::DDAY, doomed = play && game.act == Game::DOOMSDAY, storm = play && game.act == Game::CITY && game.town >= city::ALARM && game.town <= city::STREET, neon8 = play && game.act == Game::NEON, ring9 = play && game.act == Game::RING;
    followSound(dinChannel, din, ring9 ? game.arc == ring::REVOLT ? .5f : game.arc == ring::FRONT ? .4f : game.arc >= ring::LINE1 && game.arc <= ring::STEPS ? .75f : game.arc == ring::CHAINS ? .3f : 0 : neon8 ? game.era == neon::TURN || game.era == neon::RIDE ? .45f : game.era == neon::BARRICADE || game.era == neon::WALKERS ? .65f : game.era == neon::ALLEYS ? .35f : 0 : doomed ? game.aboard ? .75f : 0 : coast ? game.beach == shore::BOAT ? .45f : game.beach == shore::HOLD ? .3f : game.beach >= shore::OPEN ? .1f : game.beach >= shore::TRENCHES_ ? .35f : .7f * clear : field ? .8f : front ? game.field == war::WOODS || game.field == war::BATTERY ? .35f : .6f : !storm ? 0 : game.town == city::RAMPART ? .75f : game.town == city::BREACH ? .6f : .3f);
    followSound(marketChannel, market, ring9 ? game.arc == ring::ARRIVE ? .4f : game.arc == ring::COUNCIL ? .55f : game.arc == ring::ARENA ? .5f : 0 : neon8 ? game.era == neon::ARRIVE ? .55f : game.era == neon::SUPPER && game.stageTime < neon::WAR_AT - 2 ? .7f : 0 : play && game.act == Game::CITY && game.town <= city::FEAST ? clamp(1.05f - flat(game.me.pos, city::MARKET) / 70, 0, .7f) : 0);
    if (doomed && game.aboard) endLoop(ambientChannel);     // im Schiff gibt es keinen Dschungel
    else loopSound(ambientChannel, wind != SFXHND_INVALID ? wind : ambient, wind != SFXHND_INVALID ? 120 : 105);     // im Winter schweigt der Dschungel
    const bool vale = game.act == Game::VALLEY, tear = (game.act == Game::WAR || coast || doomed || neon8 || ring9) && game.tearSize > 0;
    float near = doomed ? 0 : flat(game.me.pos, tear ? ring9 ? Vec{900, 900} : neon8 ? neon::RIFT : coast ? shore::RIFT : war::RIFT : vale ? valley::RIFT : story::RIFT);
    // Trommeln: im Tal fern, am Dorf laut, sie verstummen mit dem Hohepriester
    followSound(drumChannel, drum, vale && game.screen == Game::PLAY && game.vale < valley::RIFT_OPEN ? clamp(1.15f - flat(game.me.pos, valley::VILLAGE) / 170, .3f, .8f) * (game.vale == valley::PRIEST ? 0 : .8f) : 0);      // beim Hohepriester trommelt die Musik
    if ((vale || tear || game.goal == story::REACH_RIFT) && near < (vale ? 30 : 60)) loopSound(humChannel, hum, 150);
    else endLoop(humChannel);
    const bool on = game.screen == Game::PLAY && game.prologue(), siege = game.screen == Game::PLAY && (doomed || game.act == Game::CITY || game.act == Game::WAR || coast || neon8 || ring9);
    followSound(rotorChannel, rotor, coast ? game.beach == shore::BOAT ? .8f : 0 : !on ? 0 : game.riding() ? game.stage == night::FALL && game.black >= 1 ? 0 : 1 : 1.1f - flat(game.me.pos, night::LZ) / 130);
    float close = 60;
    if ((on || siege) && !game.riding()) for (const Fire &f : game.fire) if (f.size > 0) close = fminf(close, flat(f.pos, game.me.pos) - f.size * 3);
    followSound(blazeChannel, blaze, (on || siege) && !game.riding() ? 1.1f - close / 26 : 0);
    for (int k = 0; k < game.heardCount; ++k) {
        const Heard &h = game.heard[k];
        float volume = h.loud * (h.sound == BENEATH || h.sound == RINGING || h.sound == RUMBLE ? 1 : clear), pan = 128;
        if (h.world) {
            Vec to = h.at - game.eye();
            float d = sqrtf(to.x * to.x + to.y * to.y);
            volume *= clamp(1.15f - d / (h.sound == ROAR || h.sound == CALL || h.sound == GONG || h.sound == ALIENHORN || h.sound == BOOM || h.sound == JET || h.sound == HORN || h.sound == BELLS || h.sound == CRACK || h.sound == FALLIN || h.sound == THUNDER || h.sound == GROAN || h.sound == BEAMSHOT || h.sound == CHARGE8 || h.sound == HOVER ? 230.f : h.sound == CANNONSHOT || h.sound == MUSKETS || h.sound == PLANE || h.sound == MGBURST ? 260.f : h.sound == AK || h.sound == SHOT || h.sound == GARANDSHOT || h.sound == KARSHOT || h.sound == TOMMYSHOT || h.sound == PULSESHOT || h.sound == SENTRYSHOT || h.sound == RAMPFALL || h.sound == MUSKETSHOT || h.sound == SHELL ? 120.f : 75.f), 0, 1);
            const Vec f = game.forward();
            if (d > 1) pan += 105 * (to.x * f.y - to.y * f.x) / (d * fmaxf(sqrtf(f.x * f.x + f.y * f.y), .2f));
        }
        const Sound s = h.sound != STEP ? h.sound : game.act == Game::ICE ? STEPSNOW : game.act == Game::CITY || game.act == Game::NEON || game.act == Game::RING ? STEPSTONE : STEP;
        if (volume <= .02f || sfx[s] == SFXHND_INVALID) continue;
        // Jedes Mal ein wenig höher oder tiefer; Glocke, Horn, Gesang und Flugzeug bleiben gestimmt
        static uint32_t dice = 77;
        dice = dice * 1664525 + 1013904223;
        const bool tuned = s == BELLS || s == HORN || s == CHANT || s == JET || s == PLANE || s == WHISTLE || s == KLAXON || s == CHIME || s == GONG || s == ALIENHORN || s == CHARGE8;
        sfx_play_data_t d{};
        d.chn = -1;
        d.idx = sfx[s];
        d.vol = int(fminf(volume * 250, 255) * EFFECTS);
        d.pan = int(clamp(pan, 0, 255));
        d.freq = tuned ? 11025 : 11025 + int(dice >> 20) * 1500 / 4096 - 750;
        snd_sfx_play_ex(&d);
    }
}

float axis(int v) {                     // Totzone, dann weich ansteigend
    float a = fabsf(v / 128.f);
    if (a < .12f) return 0;
    a = (a - .12f) / .88f;
    a = a * a * .7f + a * .3f;
    return v < 0 ? -a : a;
}

// Die Maus meldet je Bildwechsel ihren Weg seit dem letzten. Gesammelt wird im
// Bildwechsel selbst, sonst ginge bei 30 Bildern je Sekunde die Hälfte verloren.
volatile int mouseX, mouseY;
void collectMouse(uint32_t, void *) {
    maple_device_t *m = maple_enum_type(0, MAPLE_FUNC_MOUSE);
    if (!m || !m->valid || !m->status) return;
    mouse_state_t *s = static_cast<mouse_state_t *>(m->status);
    mouseX = mouseX + s->dx;
    mouseY = mouseY + s->dy;
    s->dx = s->dy = 0;
}

// Controller, Tastatur und Maus gelten zugleich
Input readInput() {
    static uint32_t before, clicked;
    static bool crouch, run, down[KBD_MAX_KEYS], tilted;
    Input in;
    const bool play = game.screen == Game::PLAY && !game.paused;
    if (maple_device_t *pad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER)) {
        const cont_state_t *s = static_cast<const cont_state_t *>(maple_dev_status(pad));
        if (s) {
            const uint32_t pressed = s->buttons & ~before;
            before = s->buttons;
            in.turn = axis(s->joyx);
            in.look = -axis(s->joyy);
            in.forward = float(!!(s->buttons & CONT_Y)) - !!(s->buttons & CONT_A);
            in.side = float(!!(s->buttons & CONT_B)) - !!(s->buttons & CONT_X);
            in.fire = s->rtrig > 90;
            in.aim = s->ltrig > 90;
            if (play) {
                if (pressed & CONT_DPAD_DOWN) crouch = !crouch;
                if (pressed & CONT_DPAD_LEFT) run = !run;
                if (pressed & CONT_DPAD_UP) { in.jump = !crouch; crouch = false; }
                in.reload = pressed & CONT_DPAD_RIGHT;
            }
            in.use = pressed & CONT_START;
            in.ok = pressed & CONT_A;
            in.back = pressed & CONT_B;
            // Menü: Steuerkreuz oder ein Ausschlag des Sticks
            const bool far = abs(s->joyx) > 70 || abs(s->joyy) > 70;
            in.dx = !!(pressed & CONT_DPAD_RIGHT) - !!(pressed & CONT_DPAD_LEFT);
            in.dy = !!(pressed & CONT_DPAD_DOWN) - !!(pressed & CONT_DPAD_UP);
            if (far && !tilted) { if (abs(s->joyx) > abs(s->joyy)) in.dx = s->joyx > 0 ? 1 : -1; else in.dy = s->joyy > 0 ? 1 : -1; }
            tilted = far;
            if (pressed || far || in.fire || in.aim) game.keys = false;
        }
    }
    bool sprint = false;
    maple_device_t *board = maple_enum_type(0, MAPLE_FUNC_KEYBOARD);
    if (kbd_state_t *s = board ? kbd_get_state(board) : nullptr) {
        auto held = [&](int k) { return bool(s->key_states[k].is_down); };
        bool any = false;
        auto hit = [&](int k) { const bool h = held(k), fresh = h && !down[k]; down[k] = h; any |= fresh; return fresh; };
        const kbd_mods_t mods = s->cond.modifiers;
        if (!in.forward) in.forward = float(held(KBD_KEY_W)) - held(KBD_KEY_S);
        if (!in.side) in.side = float(held(KBD_KEY_D)) - held(KBD_KEY_A);
        if (!in.turn) in.turn = .6f * (float(held(KBD_KEY_RIGHT)) - held(KBD_KEY_LEFT));       // ohne Maus: umsehen mit den Pfeilen
        if (!in.look) in.look = .6f * (float(held(KBD_KEY_UP)) - held(KBD_KEY_DOWN));
        const bool space = hit(KBD_KEY_SPACE), low = hit(KBD_KEY_C), enter = hit(KBD_KEY_ENTER), out = hit(KBD_KEY_ESCAPE), load = hit(KBD_KEY_R);
        const bool w = hit(KBD_KEY_W) | hit(KBD_KEY_UP), a = hit(KBD_KEY_A) | hit(KBD_KEY_LEFT), d = hit(KBD_KEY_D) | hit(KBD_KEY_RIGHT), z = hit(KBD_KEY_S) | hit(KBD_KEY_DOWN);
        if (play) {
            if (low) crouch = !crouch;
            if (space) { in.jump = !crouch; crouch = false; }
            in.reload |= load;
            sprint = mods.lshift || mods.rshift;
        }
        if (d || a) in.dx = d ? 1 : -1;
        if (w || z) in.dy = z ? 1 : -1;
        in.use |= out;
        in.back |= out;
        in.ok |= enter || space;
        if (any) game.keys = true;
    }
    if (maple_device_t *mouse = maple_enum_type(0, MAPLE_FUNC_MOUSE)) {
        const mouse_state_t *s = static_cast<const mouse_state_t *>(maple_dev_status(mouse));
        const int old = irq_disable();
        const int dx = mouseX, dy = mouseY;
        mouseX = 0;
        mouseY = 0;
        irq_restore(old);
        if (play) {
            in.turnBy = clamp(dx * .0032f, -1.2f, 1.2f);
            in.lookBy = clamp(dy * -.0026f, -1, 1);
        }
        if (s) {
            in.fire |= bool(s->buttons & MOUSE_LEFTBUTTON);
            in.aim |= bool(s->buttons & MOUSE_RIGHTBUTTON);
            if (s->buttons & ~clicked) { game.keys = true; in.ok |= !play && (s->buttons & ~clicked & MOUSE_LEFTBUTTON); }
            clicked = s->buttons;
        }
    }
    if (play) {
        const float rate = game.handling.rate(), up = game.handling.flip ? -rate : rate;
        in.turn *= rate; in.turnBy *= rate;
        in.look *= up; in.lookBy *= up;
    }
    if (in.forward <= 0) run = false;
    in.crouch = crouch;
    in.run = run || sprint;
    return in;
}

// Pause: weiterspielen, Steuerung oder zurück zum Titelbild
void pause(Input &in) {
    if (game.screen != Game::PLAY) { game.paused = false; return; }
    if (!game.paused) {
        if (in.use) { game.paused = true; game.choice = Game::RESUME; game.panel = false; }
        return;
    }
    game.stepPause(in);
    in = Input{};
}

// Spielstand: gesichert wird still, sobald ein neuer Abschnitt erreicht ist
save::Data known;
void start() {
    save::Data d;
    if (save::load(d)) { game.saved = d.mark; text::english = d.english; game.handling = d.handling; }
    else {
        flashrom_syscfg_t sys{};
        text::english = flashrom_get_syscfg(&sys) < 0 || sys.language != FLASHROM_LANG_GERMAN;
        if (!save::card()) game.notice = Game::NO_CARD;
    }
    known = {game.saved, text::english, game.handling};
    printf("[spielstand] Kapitel %d, Karte %d, Abschnitt %d, %s, %s\n", game.saved.chapter, game.saved.act, game.saved.stage, text::english ? "Englisch" : "Deutsch", save::card() ? "Karte da" : "keine Karte");
}

void keep(float dt) {
    game.noticeTime -= dt;
    if (const Game::Notice n = save::state(); n != Game::NO_NOTICE) {
        if (n != Game::WRITING || game.notice != Game::WRITING) game.noticeTime = n == Game::WRITTEN ? 1.6f : 5;
        game.notice = n;
    }
    if (game.noticeTime <= 0) game.notice = game.screen == Game::TITLE && !save::card() ? Game::NO_CARD : Game::NO_NOTICE;
    // Der Anfang eines Kapitels überschreibt nichts: Wer nur hineinschaut, behält seinen Stand
    if (game.screen == Game::PLAY || game.screen == Game::OUTRO) {
        const Mark m = game.mark();
        if (m.stage != Mark::FRESH || game.screen == Game::OUTRO) game.saved = m;
    }
    const bool settled = !game.panel && (game.screen != Game::TITLE || game.row != Game::LANGUAGE);      // beim Verstellen nicht jedes Mal schreiben
    if (const save::Data d{game.saved, text::english, game.handling}; settled && d != known) save::store(known = d);
}

#ifdef TOUR
// Feste Ansichten für Bildschirmfotos und Messungen, ohne Controller
#ifdef VIEW
constexpr const char *only = VIEW;                 // nur diese Ansichten, mit Komma getrennt
#else
constexpr const char *only = "";
#endif
bool wanted(const char *n) {
    if (!*only) return true;
    const char *p = strstr(only, n);
    return p && (p == only || p[-1] == ',') && (p[strlen(n)] == ',' || !p[strlen(n)]);
}
struct Stop { const char *name; Game::Screen screen; story::Goal goal; Vec at; float yaw, pitch; };
const Stop STOPS[] = {
    {"titel", Game::TITLE, story::WAKE, story::START, 0, 0},
    {"wrack", Game::PLAY, story::GET_RIFLE, {212, 141}, .75f, -.02f},
    {"strand", Game::PLAY, story::FIND_OPERATOR, {238, 134}, 3.5f, -.02f},
    {"dschungel", Game::PLAY, story::FIND_OPERATOR, {200, 194}, 2.5f, 0},
    {"rudel", Game::PLAY, story::DEFEND, {164, 226}, 1.0f, -.05f},
    {"see", Game::PLAY, story::CLIMB, {262, 246}, .75f, .10f},
    {"anhoehe", Game::PLAY, story::REACH_RIFT, {134, 330}, .45f, -.04f},
    {"jaeger", Game::PLAY, story::REACH_RIFT, {236, 371}, .45f, .10f},
    {"whitlock", Game::PLAY, story::WAKE, {217.9f, 153.9f}, 2.25f, -.10f},
    {"ruiz", Game::PLAY, story::GET_RIFLE, {168.5f, 232.1f}, 2.2f, -.52f},
    {"gewehr", Game::PLAY, story::GET_RIFLE, {219.5f, 146}, .65f, -.5f},
    {"zielen", Game::PLAY, story::DEFEND, {164, 226}, 1.0f, -.03f},
    {"feder", Game::PLAY, story::GET_RIFLE, {166, 228}, 1.0f, -.22f},
    {"zahn", Game::PLAY, story::REACH_RIFT, {238, 371.5f}, .45f, .24f},
    {"hals", Game::PLAY, story::CLIMB, {262, 246}, .75f, .22f},
    {"geschichte", Game::INTRO, story::WAKE, story::START, 0, 0},
    {"gefallen", Game::FALLEN, story::DEFEND, {164, 226}, 1.0f, -.05f},
    {"trupp", Game::PLAY, story::DEFEND, {164, 226}, 1.0f, -.04f},
    {"marsch", Game::PLAY, story::FIND_OPERATOR, {205, 190}, 2.4f, -.08f},
    {"spalt", Game::PLAY, story::REACH_RIFT, {303, 432}, 1.28f, .02f},
};

// Vorspiel: Abschnitt aufstellen, eine Weile laufen lassen, der Spieler steht
struct NightStop { const char *name; night::Stage stage; Vec at; float yaw, pitch, wait; };
const NightStop NIGHT_STOPS[] = {
    {"dorf", night::MUSTER, {241, 104}, -1.75f, 0, 1.5f},
    {"abwehr", night::DEFEND, {243, 78}, -1.55f, -.02f, 5},
    {"napalm", night::STRIKE, {240, 98}, -1.45f, .06f, 3.1f},
    {"flucht", night::TRAIL_RUN, {240, 118}, 1.75f, 0, 1.2f},
    {"rueckblick", night::TRAIL_RUN, {238, 131}, -1.5f, .05f, 9},
    {"falle", night::TRAIL_RUN, {225.5f, 153}, 2.0f, -.10f, 3},
    {"draht", night::TRAIL_RUN, {232, 181}, 1.2f, -.30f, 1},
    {"mine", night::TRAIL_RUN, {264.2f, 210.8f}, .75f, -.32f, 3.5f},
    {"brand", night::TRAIL_RUN, {267.6f, 245.6f}, 2.05f, -.45f, 3.5f},
    {"lichtung", night::LANDING, {246, 350}, 1.35f, .06f, 1},
    {"flug1", night::FLY, {}, .1f, -.42f, 13},
    {"flug2", night::FLY, {}, -.35f, -.40f, 34},
    {"flug3", night::FLY, {}, .35f, -.36f, 58},
    {"treffer", night::HIT, {}, -.9f, -.05f, 3.4f},
    {"feind", night::MUSTER, {240, 101}, -1.4f, -.12f, .1f},
    {"feind2", night::MUSTER, {240, 101}, -1.4f, -.12f, .1f},
    {"griff", night::MUSTER, {240, 101}, -1.4f, -.12f, .1f},
    {"griff2", night::MUSTER, {240, 101}, -1.4f, -.12f, .1f},
    {"dale", night::MUSTER, {240, 101}, -1.4f, -.45f, .1f},
    {"miller", night::MUSTER, {240, 101}, -1.4f, -.45f, .1f},
    {"gesichter", night::MUSTER, {240, 101}, -1.4f, -.02f, .1f},
    {"gesichter2", night::MUSTER, {240, 101}, -1.4f, -.02f, .1f},
    {"gesichter3", night::MUSTER, {240, 101}, -1.4f, -.02f, .1f},
    {"kowalski", night::MUSTER, {240, 101}, -1.4f, -.12f, .1f},
    {"absturz", night::FALL, {}, -.3f, -.35f, 3.7f},
};

Vec grounded(Vec p);
void visit(const NightStop &s, const Input &in) {
    game.reset();
    game.screen = Game::PLAY;
    game.beginNight(s.stage == night::HIT || s.stage == night::FALL ? night::FLY : s.stage);
    if (s.stage == night::HIT) game.heli.way = 19.3f;
    if (s.stage == night::FALL) game.skip(night::FALL);
    for (Trap &t : game.trap) if (s.stage == night::TRAIL_RUN) t.sprung |= t.kind != WIRE && flat(t.pos, s.at) > 9;
    for (Trap &t : game.trap) if (t.kind != WIRE && flat(t.pos, s.at) < 9 && s.stage == night::TRAIL_RUN) game.squad[t.victim].pos = t.pos;
    for (int k = 0; k < int(s.wait * 30); ++k) {
        if (!game.riding()) { game.me.pos = s.at; game.me.pos.z = world.height(s.at.x, s.at.y); }
        game.me.yaw = s.yaw;
        game.me.pitch = s.pitch;
        game.me.health = game.heli.hull = 100;
        game.step(in, 1 / 30.f);
        if (s.stage == night::HIT && game.stage == night::FLY) k = -1;       // Zeit zählt ab dem Treffer
    }
    if (s.stage == night::MUSTER && strcmp(s.name, "dorf")) {        // Figuren aus der Nähe, am Feuer
        const Vec ahead{cosf(s.yaw), sinf(s.yaw)}, at = s.at + ahead * (!strncmp(s.name, "griff", 5) ? 1.7f : 2.6f);
        for (Soldier &w : game.squad) w.active = false;
        Soldier w;
        w.who = !strncmp(s.name, "feind", 5) ? ENEMY : !strcmp(s.name, "dale") ? DALE : !strcmp(s.name, "miller") ? MILLER : !strcmp(s.name, "kowalski") ? KOWALSKI : WHITLOCK;
        w.active = true;
        w.pos = {at.x, at.y, world.height(at.x, at.y)};
        w.yaw = s.yaw + (strchr(s.name, '2') ? 2.0f : PI - .5f);
        w.ready = !strcmp(s.name, "feind2") || !strcmp(s.name, "griff2");
        if (w.who == DALE || w.who == MILLER) { w.fall = w.pain = 1; w.lost = w.who == DALE ? 1 : 4; w.burnt = w.who == MILLER; w.yaw = s.yaw - 1.3f; w.pos = w.pos + Vec{sinf(s.yaw), -cosf(s.yaw)} * .7f; }
        if (w.who == KOWALSKI) { w.pinned = true; Trap &t = game.trap[0]; t.pos = w.pos; t.sprung = true; t.t = 5; t.yaw = w.yaw; }
        if (!strncmp(s.name, "gesichter", 9)) {     // alle nebeneinander: Kameraden oder die beiden Gegner
            const bool foes = strchr(s.name, '2');
            const int from = strchr(s.name, '3') ? int(DALE) : 0, n = foes || from ? 2 : 3;
            for (int k = 0; k < n; ++k) {
                Soldier &q = foes ? game.foe[k] : game.squad[from + k];
                q = w;
                q.who = foes ? ENEMY : Trooper(from + k);
                q.pos = grounded(s.at + ahead * 1.9f + Vec{ahead.y, -ahead.x} * ((k - (n - 1) * .5f) * .47f));
                q.yaw = s.yaw + PI + (k - (n - 1) * .5f) * .22f;
            }
            game.me.zoom = 1;
        } else game.squad[w.who == ENEMY ? WHITLOCK : w.who] = w;
        game.ignite(s.at - ahead * 1.2f + Vec{ahead.y, -ahead.x} * 1.5f, 1.6f);
        game.me.armed = false;
        if (!strncmp(s.name, "griff", 5)) game.me.zoom = 1;
        game.lineTime = 0;
    }
    if (s.stage == night::LANDING) for (int k = 0; k < 3; ++k) {
        game.squad[k == 2 ? MILLER : k].pos = Vec{248.f + k * 1.6f, 355.f + k, 2};
        game.squad[k].yaw = 1.2f;
    }
}

template <class F> void measure(const char *name, F advance) {
    unsigned build = 0, worst = 0, vertices = 0, dropped = 0;
    uint64_t begin = timer_us_gettime64();
    constexpr int FRAMES = 30;
    for (int f = 0; f < FRAMES; ++f) {
        advance(f, f == FRAMES - 1);
        gfx::frame(game);
        build += gfx::stats.buildUs;
        if (gfx::stats.buildUs > worst) worst = gfx::stats.buildUs;
        if (gfx::stats.vertices > vertices) vertices = gfx::stats.vertices;
        dropped += gfx::stats.dropped;
    }
    printf("[tour] %s cpu_us=%u max_us=%u bild_us=%u eckpunkte=%u verworfen=%u verdeckt=%u listen=%u/%u/%u\n", name, build / FRAMES, worst,
           unsigned((timer_us_gettime64() - begin) / FRAMES), vertices, dropped, gfx::stats.hidden, gfx::stats.list[0], gfx::stats.list[1], gfx::stats.list[2]);
    printf("[tour] %s Pflanzen %u, Boden %u, Modelle %u, Himmel und Bauten %u, Figuren %u, Rest %u\n", name, gfx::stats.points[1], gfx::stats.points[2], gfx::stats.points[3], gfx::stats.points[4], gfx::stats.points[5], gfx::stats.points[6]);
    printf("[tour] bereit %s\n", name);
    for (int f = 0; f < 25; ++f) gfx::frame(game);
}

void visitNight() {
    for (const NightStop &s : NIGHT_STOPS) if (wanted(s.name)) {
        Input in;
        in.fire = s.stage == night::FLY;
        visit(s, in);
        const bool portrait = !game.me.armed && !game.riding();
        measure(s.name, [&](int, bool last) {
            Player keep = game.me;
            if (!game.riding()) keep.health = 100;
            // die Zeit geht nur ein wenig weiter, damit das Bild zum Abschnitt passt
            if (portrait) game.time += .02f; else game.step(in, last ? .02f : .004f);
            float flash = game.me.flash, kick = game.me.kick;
            game.me = keep;
            game.me.flash = in.fire && last ? .04f : flash;
            game.me.kick = kick;
            game.black = 0;
            if (portrait) game.screenTime = 0;
            game.me.hurt = 0;
        });
    }
}

void visit(const Stop &s) {
    if (s.screen == Game::TITLE) { game.title(); game.time = 20; return; }
    game.reset();
    game.screen = s.screen;
    game.goal = s.goal;
    game.goalTime = 1;
    game.time = 20;
    game.me.pos = s.at;
    game.me.pos.z = world.height(s.at.x, s.at.y);
    game.me.yaw = s.yaw;
    game.me.pitch = s.pitch;
    game.me.armed = s.goal > story::GET_RIFLE;
    game.me.clip = 20;
    game.me.spare = 100;
    auto put = [&](int k, Species kind, float ahead, float side, float turn, Mood m) {
        Dino &d = game.dino[k];
        d = Dino{};
        d.species = kind; d.active = true; d.mood = m; d.health = 60; d.phase = k * .23f; d.scale = 1;
        d.speed = kind == RAPTOR ? 5 : 2.5f;
        d.pos = s.at + Vec{cosf(s.yaw) * ahead + sinf(s.yaw) * side, sinf(s.yaw) * ahead - cosf(s.yaw) * side};
        d.pos.z = world.height(d.pos.x, d.pos.y);
        d.yaw = s.yaw + turn;
        d.aim = d.home = d.pos + Vec{cosf(d.yaw), sinf(d.yaw)} * 40;
        d.timer = 20;
    };
    if (!strcmp(s.name, "geschichte")) game.card = 1;
    if (!strcmp(s.name, "zielen")) game.me.zoom = 1;
    if (!strcmp(s.name, "rudel") || !strcmp(s.name, "zielen") || !strcmp(s.name, "gefallen")) {
        put(4, RAPTOR, 4.2f, -.9f, 2.5f, CHARGE); put(5, RAPTOR, 7.5f, 2.6f, 2.0f, STALK);
        put(6, RAPTOR, 11, -4.5f, -1.8f, STALK); put(7, RAPTOR, 14, 1, 1.7f, STALK);
    }
    Soldier &w = game.squad[WHITLOCK];
    auto mate = [&](float ahead, float side, float turn, float speed) {
        w.pos = s.at + Vec{cosf(s.yaw) * ahead + sinf(s.yaw) * side, sinf(s.yaw) * ahead - cosf(s.yaw) * side};
        w.pos.z = world.height(w.pos.x, w.pos.y);
        w.yaw = s.yaw + turn;
        w.speed = speed;
    };
    if (!strcmp(s.name, "trupp")) {
        mate(2.6f, -.9f, 0, 0);
        put(4, RAPTOR, 9, 1.5f, 2.6f, CHARGE); put(5, RAPTOR, 13, -2, -2.4f, STALK); put(6, RAPTOR, 16, 4, 2, STALK);
    }
    if (!strcmp(s.name, "marsch")) mate(4.2f, -.4f, -1.3f, 4.4f);
    if (!strcmp(s.name, "feder")) { put(4, RAPTOR, 2.5f, -.25f, 2.2f, CHARGE); game.dino[4].speed = 2; }
    if (!strcmp(s.name, "zahn")) put(12, TYRANT, 7.5f, .8f, 2.5f, CHARGE);
    if (!strcmp(s.name, "hals")) put(0, LONGNECK, 13, 2, 2.0f, ROAM);
    if (!strcmp(s.name, "see")) { put(0, LONGNECK, 24, 5, 1.9f, ROAM); put(1, LONGNECK, 44, -10, -1.2f, ROAM); }
    if (!strcmp(s.name, "jaeger")) { put(12, TYRANT, 11, 0, 2.3f, CHARGE); }
}

Vec grounded(Vec p) { p.z = world.height(p.x, p.y); return p; }

// Messlauf: der Testspieler rennt durch den Dschungel, jedes Bild zählt
void run(const char *name, bool night) {
    if (!wanted(name)) return;
    game.reset();
    game.screen = Game::PLAY;
    if (night) game.beginNight(night::TRAIL_RUN);
    else if (TOUR == 2) game.beginValley(!strcmp(name, "lauf20") ? valley::HUNTERS : !strcmp(name, "lauf21") ? valley::PRIEST : valley::SNEAK);
    else if (TOUR == 3) game.beginIce(ice::LANDING);
    else if (TOUR == 9) game.beginRing(!strcmp(name, "lauf90") ? ring::ARRIVE : !strcmp(name, "lauf91") ? ring::REVOLT : !strcmp(name, "lauf92") ? ring::LINE1 : !strcmp(name, "lauf93") ? ring::STEPS : ring::CHAINS);
    else if (TOUR == 8) game.beginNeon(!strcmp(name, "lauf80") ? neon::ARRIVE : !strcmp(name, "lauf81") ? neon::TURN : !strcmp(name, "lauf82") ? neon::BARRICADE : neon::RIDE);
    else if (TOUR == 7) game.beginLast(last::ARRIVE);
    else if (TOUR == 6) game.beginShore(!strcmp(name, "lauf60") ? shore::LANDING : !strcmp(name, "lauf61") ? shore::BEACH : !strcmp(name, "lauf62") ? shore::BUNKER : !strcmp(name, "lauf63") ? shore::BATTERY : shore::GAP);
    else if (TOUR == 5) game.beginWar(!strcmp(name, "lauf8") ? war::HOLD : !strcmp(name, "lauf9") ? war::WOODS : !strcmp(name, "lauf50") ? war::BATTERY : !strcmp(name, "lauf51") ? war::GUNS : war::ADVANCE);
    else if (TOUR == 4) game.beginCity(!strcmp(name, "lauf5") ? city::ARRIVE : !strcmp(name, "lauf6") ? city::ALARM : city::BREACH);
    else {
        game.goal = story::FIND_OPERATOR;
        game.me.armed = true;
        game.me.clip = 20;
        game.me.spare = 100;
        game.me.pos = grounded(TRAIL[0]);
        game.squad[WHITLOCK].pos = grounded(TRAIL[0] + Vec{2, -2});
    }
    const int steps = TOUR == 1 ? 2 : 1;                // ein Schritt je Bild wie im Spiel, damit die Regelung dieselbe Zeit hat
    unsigned lost = 0, full = 0;
    gfx::adapt = steps == 1;
    unsigned frames = 0, over = 0, worst = 0, slow[gfx::PARTS] = {};
    uint64_t sum = 0, part[gfx::PARTS] = {};
    float most = 0;
    for (; game.screen == Game::PLAY && frames < 1000 && (TOUR == 9 ? game.arc < ring::DONE : TOUR == 8 ? game.era < neon::DONE : TOUR == 7 ? game.fate < last::DONE : TOUR == 6 ? game.beach < shore::DONE : TOUR == 5 ? game.field < war::DONE : TOUR == 4 ? game.town < city::DONE : TOUR == 3 ? game.lake < ice::DONE : TOUR == 2 ? game.vale <= valley::PRIEST : night ? game.stage == night::TRAIL_RUN : game.goal == story::FIND_OPERATOR); ++frames) {
        for (int k = 0; k < steps; ++k) { game.step(play(game), 1 / 30.f); if (TOUR != 1) game.me.health = 100; }
        gfx::frame(game);
        const gfx::Stats &s = gfx::stats;
        sum += s.buildUs;
        over += s.buildUs > 30000;
        lost += s.dropped;
        if (s.dropped) printf("[lauf] Bild %u verwirft %d, Stufe %.2f: Pflanzen %u, Boden %u, Modelle %u, Himmel %u, Figuren %u, Rest %u\n", frames, int(s.dropped), double(gfx::ease), s.points[1], s.points[2], s.points[3], s.points[4], s.points[5], s.points[6]);
        if (unsigned(s.vertices) > full) full = s.vertices;
        for (int k = 0; k < gfx::PARTS; ++k) part[k] += s.part[k];
        if (s.buildUs > worst) { worst = s.buildUs; most = TOUR != 1 ? game.me.pos.y : night ? game.way : flat(game.me.pos, TRAIL[0]); memcpy(slow, s.part, sizeof slow); }
    }
    printf("[lauf] %s %u Bilder, Mittel %u, Spitze %u bei %d m, über 30 ms: %u, höchstens %u Eckpunkte, %u verworfen\n", name, frames, unsigned(sum / frames), worst, int(most), over, full, lost);
    static const char *const names[] = {"Vorarbeit", "Pflanzen", "Boden", "Modelle", "Himmel", "Figuren", "Effekte", "Senden"};
    for (int k = 0; k < gfx::PARTS; ++k) printf("[lauf]   %-10s Mittel %5u, im teuersten Bild %5u\n", names[k], unsigned(part[k] / frames), slow[k]);
    printf("[tour] bereit %s\n", name);
    for (int f = 0; f < 25; ++f) gfx::frame(game);
}

// Kapitel 2: wie beim Vorspiel. `pose` stellt Figuren vor den Spieler: 1 und 2
// Bogenschütze in Ruhe und gespannt, 3 bis 5 Speer in Ruhe, zum Stoß, zum Wurf,
// 6 und 7 Hohepriester, 8 Whitlock mit Bogen, 9 Gefallener
struct ValeStop { const char *name; valley::Stage stage; Vec at; float yaw, pitch, wait; int pose; };
const ValeStop VALE_STOPS[] = {
    {"tal", valley::ARRIVE, {240, 52}, 1.75f, 0, 1.5f, 0},
    {"hinterhalt", valley::HUNTERS, {207, 124}, 1.35f, 0, 2.2f, 0},
    {"lager", valley::TAKE_BOW, {209.5f, 146.5f}, 1.15f, -.16f, 1, 0},
    {"tor", valley::SNEAK, {257, 194}, 1.57f, .02f, 1, 0},
    {"dorf2", valley::SNEAK, {258, 217}, 1.62f, .02f, .5f, 0},
    {"kampf", valley::SNEAK, {258, 222}, 1.62f, 0, 3.5f, 0},
    {"pyramide", valley::CLIMB, {246, 279}, 1.63f, .16f, .7f, 0},
    {"treppe", valley::CLIMB, {240, 310}, 1.57f, .38f, 1, 0},
    {"rueckschau", valley::CLIMB, {240, 336}, -1.57f, -.22f, .5f, 0},
    {"hoherpriester", valley::PRIEST, {240, 342.5f}, 1.57f, .02f, 2.9f, 0},
    {"wache", valley::PRIEST, {240, 341}, 1.57f, .02f, 6.5f, 0},
    {"spalt2", valley::RIFT_OPEN, {242, 344}, 1.72f, .10f, 1, 0},
    {"bogen", valley::SNEAK, {258, 217}, 1.62f, 0, 0, 0},
    {"gespannt", valley::SNEAK, {258, 217}, 1.62f, 0, 0, 0},
    {"schuetze", valley::SNEAK, {258, 217}, 1.62f, -.10f, 0, 1},
    {"schuetze2", valley::SNEAK, {258, 217}, 1.62f, -.10f, 0, 2},
    {"speer", valley::SNEAK, {258, 217}, 1.62f, -.10f, 0, 3},
    {"speer2", valley::SNEAK, {258, 217}, 1.62f, -.10f, 0, 4},
    {"speer3", valley::SNEAK, {258, 217}, 1.62f, -.10f, 0, 5},
    {"stab", valley::SNEAK, {258, 217}, 1.62f, -.06f, 0, 6},
    {"stab2", valley::SNEAK, {258, 217}, 1.62f, -.06f, 0, 7},
    {"whitlock2", valley::SNEAK, {258, 217}, 1.62f, -.10f, 0, 8},
    {"gefallener", valley::SNEAK, {258, 217}, 1.62f, -.4f, 0, 9},
};

void visitVale() {
    for (const ValeStop &s : VALE_STOPS) if (wanted(s.name)) {
        game.reset();
        game.screen = Game::PLAY;
        game.beginValley(s.stage);
        const Vec ahead{cosf(s.yaw), sinf(s.yaw)}, right{ahead.y, -ahead.x};
        auto hold = [&] {
            game.me.pos = grounded(s.at);
            game.me.yaw = s.yaw;
            game.me.pitch = s.pitch;
            game.me.health = 100;
            game.me.hurt = 0;
        };
        hold();
        for (int k = 0; k < int(s.wait * 30); ++k) { game.step(Input{}, 1 / 30.f); hold(); if (s.stage == valley::SNEAK && s.wait > 2) game.noise = 80; if (s.wait > 6 && k == 90) game.foe[Game::HIGH].health = 390; }
        const bool still = s.wait == 0;
        if (still) {
            for (Soldier &w : game.squad) w.active = false;
            game.time = 7;
            game.black = game.lineTime = 0;
            if (!strcmp(s.name, "gespannt")) game.me.draw = 1;
            if (s.pose) {
                game.me.bow = false;
                game.me.armed = false;
                Soldier w;
                w.who = s.pose == 8 ? WHITLOCK : ENEMY;
                w.kind = s.pose == 6 || s.pose == 7 ? Soldier::PRIEST : s.pose > 2 && s.pose < 6 ? Soldier::SPEAR : Soldier::ARCHER;
                w.active = w.fight = true;
                w.pos = grounded(s.at + ahead * 2.7f + right * .1f);
                w.yaw = s.yaw + PI - .7f;
                w.ready = s.pose == 2 || s.pose == 4 || s.pose == 5 || s.pose >= 7;
                w.draw = s.pose == 2 || s.pose == 5 || s.pose == 7 || s.pose == 8;
                if (s.pose == 4) w.swing = .5f;
                if (s.pose == 9) { w.fall = 1; w.health = 0; w.ready = w.draw = 0; w.yaw += .9f; }
                if (s.pose == 8) game.squad[WHITLOCK] = w; else game.foe[s.pose & 1] = w;
            }
        }
        measure(s.name, [&](int, bool) {
            const float draw = game.me.draw;
            if (still) game.time += .02f; else { game.step(Input{}, .004f); hold(); game.me.draw = draw; }
            if (s.wait > 0 && s.wait < 3) game.lineTime = 0;
            game.black = 0;
        });
    }
}

// Kapitel 3: der Spieler steht, die Schlacht läuft `wait` Sekunden. `pose` hält die
// eigenen Hände fest: 1 Schild oben, 2 bis 4 mitten in den drei Hieben
struct IceStop { const char *name; ice::Stage stage; Vec at; float yaw, pitch, wait; int pose; };
const IceStop ICE_STOPS[] = {
    {"eis", ice::LANDING, {240, 292}, 1.57f, 0, 2.5f, 0},
    {"sturm", ice::LANDING, {240, 292}, 1.57f, 0, 5.2f, 0},
    {"schwert", ice::CHOOSE, {240, 292}, -2.35f, -.22f, 3, 0},
    {"artus", ice::CHOOSE, {240, 292}, .66f, -.04f, 3.5f, 5},
    {"reiter2", ice::RETREAT, {240, 240}, 1.57f, 0, 7.0f, 6},
    {"schlacht", ice::MELEE, {238, 289}, 1.5f, 0, 5, 0},
    {"schlacht2", ice::MELEE, {238, 289}, .5f, 0, 11, 1},
    {"hieb", ice::MELEE, {238, 289}, 1.5f, 0, 4, 2},
    {"hieb2", ice::MELEE, {238, 289}, 1.5f, 0, 4, 3},
    {"hieb3", ice::MELEE, {238, 289}, 1.5f, 0, 4, 4},
    {"reiter", ice::RETREAT, {240, 262}, 1.57f, 0, 4.5f, 0},
    {"bruch", ice::BREAKING, {240, 219}, 1.57f, -.06f, 2.6f, 0},
    {"bruch2", ice::BREAKING, {240, 219}, 1.57f, -.10f, 5, 0},
    {"ufer", ice::DUEL, {240, 232}, -1.57f, .02f, 1, 0},
    {"morcant", ice::DUEL, {240, 199}, 1.57f, 0, 3.4f, 0},
    {"wald", ice::ROAD, {231, 178}, -2.1f, 0, 1.5f, 0},
    {"weg", ice::ROAD, {197, 129}, -1.2f, 0, 1.5f, 0},
    {"camelot", ice::ROAD, {221, 91.5f}, -1.0f, .06f, 2, 0},
    {"licht", ice::ROAD, {221, 91.5f}, -1.0f, .16f, 2, 7},
    {"untergang", ice::RETREAT, {240, 223.8f}, 1.57f, -.05f, 2.6f, 8},
    {"untergang2", ice::RETREAT, {240, 223.8f}, 1.57f, -.05f, 3.6f, 8},
};

void visitIce() {
    for (const IceStop &s : ICE_STOPS) if (wanted(s.name)) {
        game.reset();
        game.screen = Game::PLAY;
        game.beginIce(s.stage);
        auto hold = [&] {
            game.me.pos = grounded(s.at);
            game.me.yaw = s.yaw;
            game.me.pitch = s.pitch;
            game.me.health = 100;
            game.me.hurt = game.me.stagger = game.me.kick = 0;
        };
        hold();
        Input in;
        in.aim = s.pose == 1;
        for (int k = 0; k < int(s.wait * 30); ++k) {
            game.step(in, 1 / 30.f);
            hold();
            if (s.pose == 8 && game.lake == ice::RETREAT) k = -1;       // die Zeit zählt ab dem Bruch
        }
        // 5 und 6: vor Artus und vor den vordersten Reiter treten
        const Vec who = s.pose == 6 ? game.rider[3].pos : game.foe[Game::ARTUS].pos;
        const Vec toward = s.pose == 6 ? Vec{0, 1} : unit(Vec{who.x - s.at.x, who.y - s.at.y});
        const float turn = atan2f(toward.y, toward.x);
        auto face = [&] {
            if (s.pose != 5 && s.pose != 6) return;
            game.me.pos = grounded(who - toward * (s.pose == 6 ? 7.f : 2.7f));
            game.me.yaw = turn;
        };
        const int lake = game.lake;
        measure(s.name, [&](int, bool) {
            game.step(in, .004f);
            hold();
            face();
            if (s.pose > 1 && s.pose < 5) { game.me.cut = s.pose - 2; game.me.swing = s.pose == 4 ? .40f : .30f; }
            if (s.wait != 3 && s.wait < 6) game.lineTime = 0;
            game.lake = ice::Stage(lake);
            if (s.pose == 7) game.points = 9;
            game.black = game.white = 0;
        });
    }
}

// Kapitel 4. `pose`: 1 Bürgerin, 2 Bürger, 3 Mabon, 4 Merlin, 5 Mabon zaubert, 6 Ertrunkener, 7 auf der Leiter
struct TownStop { const char *name; city::Stage stage; Vec at; float yaw, pitch, wait; int pose; };
const TownStop TOWN_STOPS[] = {
    {"ankunft", city::ARRIVE, {144, 66}, 1.57f, .06f, 1.5f, 0},
    {"torgasse", city::ARRIVE, {143, 106}, 1.75f, .10f, 3, 0},
    {"markt", city::ARRIVE, {142, 147}, 1.15f, .06f, 4, 0},
    {"markt2", city::ARRIVE, {153, 166}, -2.2f, .06f, 4, 0},
    {"gasse", city::ARRIVE, {162, 142}, -1.35f, .06f, 4, 0},
    {"schmiede", city::ARRIVE, {127, 121}, 2.5f, .02f, 4, 0},
    {"kirche", city::ARRIVE, {161, 132}, .15f, .16f, 4, 0},
    {"hauptstrasse", city::ARRIVE, {150, 171}, 1.25f, .10f, 4, 0},
    {"burghof", city::ARRIVE, {147, 212}, .6f, .12f, 4, 0},
    {"halle", city::ARRIVE, {131, 230}, 3.14f, .02f, 4, 0},
    {"sturm1", city::ALARM, {146, 206}, -1.6f, .06f, 9, 0},
    {"sturm2", city::ALARM, {143, 150}, -1.75f, .10f, 14, 0},
    {"mauer", city::RAMPART, {140, 97.5f}, -1.57f, -.10f, 4, 0},
    {"mauer2", city::RAMPART, {124, 98}, 3.0f, -.12f, 16, 0},
    {"mauer3", city::RAMPART, {131, 97.2f}, -1.2f, -.35f, 12, 0},
    {"bresche", city::BREACH, {144, 124}, -1.57f, .04f, 10, 0},
    {"barrikade", city::BREACH, {146, 154}, -1.7f, .03f, 22, 0},
    {"flammen", city::STREET, {148, 172}, 1.3f, .08f, 3, 0},
    {"flammen2", city::STREET, {152, 184}, -1.8f, .03f, 5, 0},
    {"mabon", city::COURT, {149, 216}, .7f, .06f, 4.2f, 0},
    {"merlin", city::MERLIN, {152, 220}, .5f, .03f, 7, 0},
    {"spalt4", city::MERLIN, {164, 224}, .45f, .05f, 24, 0},
    {"buergerin", city::ARRIVE, {146, 172}, -1.8f, -.10f, 0, 1},
    {"buerger", city::ARRIVE, {146, 172}, -1.8f, -.10f, 0, 2},
    {"mabon2", city::ARRIVE, {146, 172}, -1.8f, -.06f, 0, 3},
    {"merlin2", city::ARRIVE, {146, 172}, -1.8f, -.06f, 0, 4},
    {"mabon3", city::ARRIVE, {146, 172}, -1.8f, -.06f, 0, 5},
    {"ertrunken", city::ARRIVE, {146, 172}, -1.8f, -.10f, 0, 6},
    {"tribok", city::ALARM, {124, 38}, -1.57f, .16f, 2.8f, 0},
};

void visitTown() {
    for (const TownStop &s : TOWN_STOPS) if (wanted(s.name)) {
        game.reset();
        game.screen = Game::PLAY;
        game.beginCity(s.stage);
        auto hold = [&] {
            const bool above = s.stage == city::RAMPART;
            game.me.pos = s.at;
            game.me.pos.z = above ? 2 + city::WALK : world.land(s.at.x, s.at.y);
            game.me.yaw = s.yaw;
            game.me.pitch = s.pitch;
            game.me.health = 100;
            game.me.hurt = game.me.stagger = game.me.kick = 0;
        };
        hold();
        const int from = game.town;
        for (int k = 0; k < int(s.wait * 30); ++k) { game.step(Input{}, 1 / 30.f); hold(); if (game.town != from && from != city::STREET) break; }
        if (s.pose) {
            for (Soldier &w : game.foe) w.active = false;
            game.squad[WHITLOCK].active = false;
            game.time = 7;
            Soldier &w = game.foe[s.pose == 3 || s.pose == 5 ? int(Game::HIGH) : 2];
            w = Soldier{};
            w.who = ENEMY;
            w.kind = s.pose < 3 ? Soldier::FOLK : s.pose < 6 ? Soldier::MAGE : Soldier::SWORD;
            w.woman = s.pose == 1;
            w.ours = s.pose == 4;
            w.undead = s.pose == 6;
            w.active = true;
            w.pos = grounded(s.at + Vec{cosf(s.yaw), sinf(s.yaw)} * 2.7f);
            w.yaw = s.yaw + PI - .5f;
            w.ready = s.pose > 2;
            w.draw = s.pose == 5;
            game.ignite(s.at + Vec{cosf(s.yaw + .9f), sinf(s.yaw + .9f)} * 1.6f, 1.2f);
        }
        const int stage = game.town;
        measure(s.name, [&](int, bool) {
            if (s.pose) game.time += .02f; else { game.step(Input{}, .004f); hold(); }
            game.town = city::Stage(stage);
            if (s.wait < 20) game.lineTime = 0;
            game.black = game.white = 0;
        });
    }
}

// Kapitel 5. `pose`: 1 zielen, 2 und 3 laden, 4 stechen, 5 Rotrock, 6 Kontinentaler, 7 Bauer, 8 Offizier, 9 Ada, 10 Rotrock legt an,
// 11 der Testspieler spielt bis dahin
struct FieldStop { const char *name; war::Stage stage; Vec at; float yaw, pitch, wait; int pose; };
const FieldStop FIELD_STOPS[] = {
    {"nebel", war::WAKE, {150, 67}, 1.62f, .02f, 3, 0},
    {"kolonne", war::WAKE, {149, 97}, 1.35f, .02f, 7, 0},
    {"mais", war::WAKE, {158, 138}, 1.35f, .02f, 7, 0},
    {"farm", war::MUSTER, {160, 183}, .35f, .02f, 3, 0},
    {"kiste", war::MUSTER, {172, 178}, 1.0f, -.25f, 4, 0},
    {"mauer5", war::HOLD, {171, 196.6f}, 1.57f, .02f, 14, 0},
    {"mauer6", war::HOLD, {171, 196.6f}, 1.75f, .02f, 24, 0},
    {"mauer7", war::HOLD, {165, 193}, .5f, .02f, 30, 0},
    {"wald5", war::WOODS, {240, 190}, .6f, .04f, 3, 0},
    {"batterie", war::BATTERY, {280, 262}, 1.45f, .06f, 3, 0},
    {"geschuetz", war::GUNS, {284, 291}, -2.86f, -.06f, 4, 0},
    {"geschuetz2", war::GUNS, {284, 291}, -2.75f, -.08f, 11, 0},
    {"vormarsch", war::ADVANCE, {184, 238}, 1.57f, .02f, 5, 0},
    {"vormarsch2", war::ADVANCE, {184, 250}, 1.8f, .02f, 14, 0},
    {"seite", war::ADVANCE, {206, 252}, 2.7f, .02f, 9, 0},
    {"bruecke", war::VILLAGE, {180, 330}, 1.57f, .02f, 2, 0},
    {"dorf5", war::VILLAGE, {184, 372}, 1.45f, .04f, 6, 0},
    {"kirche5", war::POWDER, {188, 392}, 1.5f, .08f, 3, 0},
    {"kirche6", war::POWDER, {188, 385}, 1.5f, .08f, 13, 0},
    {"zielen5", war::HOLD, {171, 196.6f}, 1.57f, 0, 12, 1},
    {"laden", war::HOLD, {171, 196.6f}, 1.57f, 0, 12, 2},
    {"laden2", war::HOLD, {171, 196.6f}, 1.57f, 0, 12, 3},
    {"stich", war::HOLD, {171, 196.6f}, 1.57f, 0, 12, 4},
    {"rotrock", war::MUSTER, {160, 183}, .35f, -.08f, 0, 5},
    {"blau", war::MUSTER, {160, 183}, .35f, -.08f, 0, 6},
    {"bauer", war::MUSTER, {160, 183}, .35f, -.08f, 0, 7},
    {"offizier", war::MUSTER, {160, 183}, .35f, -.08f, 0, 8},
    {"ada", war::MUSTER, {160, 183}, .35f, -.08f, 0, 9},
    {"rotrock2", war::MUSTER, {160, 183}, .35f, -.08f, 0, 10},
    {"spiel1", war::HOLD, {}, 0, 0, 22, 11},
    {"spiel2", war::HOLD, {}, 0, 0, 34, 11},
    {"spiel3", war::HOLD, {}, 0, 0, 62, 11},
    {"spiel4", war::HOLD, {}, 0, 0, 90, 11},
    {"spiel5", war::BATTERY, {}, 0, 0, 8, 11},
    {"spiel6", war::GUNS, {}, 0, 0, 16, 11},
    {"spiel7", war::ADVANCE, {}, 0, 0, 18, 11},
    {"spiel8", war::ADVANCE, {}, 0, 0, 40, 11},
    {"spiel9", war::ADVANCE, {}, 0, 0, 60, 11},
    {"spiel10", war::VILLAGE, {}, 0, 0, 24, 11},
    {"spiel11", war::VILLAGE, {}, 0, 0, 45, 11},
    {"spiel12", war::POWDER, {}, 0, 0, 7, 11},
};

void visitField() {
    for (const FieldStop &s : FIELD_STOPS) if (wanted(s.name)) {
        game.reset();
        game.screen = Game::PLAY;
        game.beginWar(s.stage);
        const bool still = s.wait == 0, acted = s.pose == 11;
        gfx::adapt = true;
        auto hold = [&] {
            if (acted) { game.me.health = 100; return; }
            if (!game.me.gunner) { game.me.pos = grounded(s.at); game.me.yaw = s.yaw; }
            else game.me.yaw = game.gunYaw = s.yaw;
            game.me.pitch = s.pitch;
            game.me.health = 100;
            game.me.hurt = game.me.stagger = game.me.kick = 0;
        };
        hold();
        const int from = game.field;
        for (int k = 0; k < int(s.wait * 30); ++k) {
            Input in;
            in.fire = game.me.gunner && k % 150 == 60;
            game.step(acted ? play(game) : in, 1 / 30.f);
            hold();
            if (game.field != from) break;
        }
        if (still) {
            for (Soldier &w : game.foe) w.active = false;
            game.squad[WHITLOCK].active = false;
            game.time = 7;
            Soldier &w = game.foe[2];
            w = Soldier{};
            w.who = ENEMY;
            w.kind = s.pose == 9 ? Soldier::FOLK : s.pose == 8 ? Soldier::OFFICER : Soldier::MUSKET;
            w.woman = s.pose == 9;
            w.ours = s.pose == 6 || s.pose == 7 || s.pose == 9;
            w.look = s.pose == 7;
            w.active = w.fight = true;
            w.pos = grounded(s.at + Vec{cosf(s.yaw), sinf(s.yaw)} * 2.7f);
            w.yaw = s.yaw + PI - .5f;
            w.ready = s.pose == 10;
        }
        const int stage = game.field;
        measure(s.name, [&](int, bool) {
            if (still) game.time += .02f; else { game.step(acted ? play(game) : Input{}, acted ? .001f : .004f); hold(); }
            game.field = war::Stage(stage);
            if (s.pose == 1) game.me.zoom = 1;
            if (s.pose == 2 || s.pose == 3) { game.me.clip = 0; game.me.reload = war::RELOAD_TIME * (s.pose == 2 ? .78f : .45f); }
            if (s.pose == 4) game.me.stab = .42f;
            if (s.wait != 3) game.lineTime = 0;
            game.black = game.white = 0;
        });
    }
}

// Kapitel 6: der Testspieler läuft bis dorthin, danach steht das Bild fast still
struct ShoreStop { const char *name; shore::Stage stage; Vec at; float yaw, pitch, wait; int pose; };
const ShoreStop SHORE_STOPS[] = {
    {"boot", shore::BOAT, {}, 1.57f, .02f, 9, 2},
    {"boot2", shore::BOAT, {}, 2.3f, -.05f, 16, 2},
    {"boot3", shore::BOAT, {}, -1.3f, .06f, 12, 2},
    {"boot4", shore::BOAT, {}, 1.57f, .04f, 24, 2},
    {"rampe", shore::LANDING, {}, 1.57f, .02f, 1.3f, 2},
    {"rampe2", shore::LANDING, {}, 1.57f, .0f, 2.7f, 2},
    {"rampe3", shore::LANDING, {}, 1.57f, -.12f, 3.9f, 2},
    {"bord", shore::LANDING, {}, 0, 0, 4.75f, 11},
    {"tief1", shore::LANDING, {}, 0, 0, 6.9f, 11},
    {"tief2", shore::LANDING, {}, 0, 0, 8.6f, 11},
    {"tief3", shore::LANDING, {}, 0, 0, 10.1f, 11},
    {"brandung", shore::LANDING, {}, 0, 0, 11.2f, 11},
    {"granate", shore::BEACH, {1, 0}, 0, 0, 1.75f, 12},
    {"granate2", shore::BEACH, {2, 0}, 0, 0, .45f, 12},
    {"granate3", shore::BEACH, {2, 0}, 0, 0, 1.4f, 12},
    {"arm", shore::BEACH, {4, 0}, 0, 0, 1.5f, 12},
    {"hunde", shore::GAP, {1, 0}, 0, 0, 1.6f, 13},
    {"hunde2", shore::GAP, {1, 0}, 0, 0, 2.5f, 13},
    {"hunde3", shore::TRENCHES_, {}, 0, 0, 2.1f, 13},
    {"strand1", shore::BEACH, {238, 120}, 1.57f, .03f, 6, 0},
    {"strand2", shore::BEACH, {246, 146}, 1.3f, .03f, 9, 0},
    {"strand3", shore::BEACH, {238, 165}, 1.9f, .03f, 9, 0},
    {"zurueck", shore::WALL, {236, 206}, -1.5f, .02f, 6, 0},
    {"mauer", shore::WALL, {233, 209}, 2.4f, .04f, 5, 0},
    {"mauer2", shore::WALL, {238, 208}, .7f, .06f, 5, 0},
    {"minen", shore::GAP, {240, 222}, 1.4f, .06f, 5, 0},
    {"schlucht", shore::GAP, {256, 262}, 1.35f, .08f, 5, 0},
    {"graben", shore::TRENCHES_, {261.25f, 306}, 1.57f, 0, 2, 0},
    {"graben2", shore::BATTERY, {258, 326.25f}, 3.14f, 0, 2, 0},
    {"oben", shore::BATTERY, {262, 296}, -1.5f, -.10f, 4, 0},
    {"bunker", shore::BATTERY, {209, 333}, -2.5f, .04f, 3, 0},
    {"kasematte", shore::BATTERY, {199.5f, 324}, -1.9f, 0, 4, 0},
    {"halten", shore::HOLD, {213, 334.6f}, 1.57f, 0, 9, 0},
    {"halten2", shore::HOLD, {214, 336}, 1.57f, -.02f, 26, 0},
    {"spalt6", shore::OPEN, {203, 331}, -2.1f, .02f, 5, 0},
    {"garand", shore::BEACH, {238, 120}, 1.57f, 0, 4, 1},
    {"garand2", shore::BEACH, {238, 120}, 1.57f, 0, 4, 3},
    {"thompson", shore::GAP, {244, 230}, 1.4f, .02f, 4, 4},
    {"thompson2", shore::GAP, {244, 230}, 1.4f, .02f, 4, 5},
    {"gi6", shore::GAP, {240, 222}, 1.4f, -.08f, 0, 6},
    {"landser6", shore::GAP, {240, 222}, 1.4f, -.08f, 0, 7},
    {"falk6", shore::GAP, {240, 222}, 1.4f, -.08f, 0, 8},
    {"lauf11", shore::BEACH, {}, 0, 0, 14, 11},
    {"lauf12", shore::WALL, {}, 0, 0, 24, 11},
    {"lauf13", shore::GAP, {}, 0, 0, 12, 11},
    {"lauf14", shore::TRENCHES_, {}, 0, 0, 5, 11},
    {"lauf15", shore::BATTERY, {}, 0, 0, 9, 11},
    {"lauf16", shore::HOLD, {}, 0, 0, 30, 11},
    {"lauf17", shore::HOLD, {}, 0, 0, 78, 11},
    {"lauf18", shore::OPEN, {}, 0, 0, 3, 11},
};

void visitShore() {
    if (*only) for (const char *n : {"lauf60", "lauf61", "lauf62", "lauf63", "lauf64"}) run(n, false);
    for (const ShoreStop &s : SHORE_STOPS) if (wanted(s.name)) {
        game.reset();
        game.screen = Game::PLAY;
        game.beginShore(s.stage);
        const bool still = s.wait == 0, acted = s.pose >= 11, aboard = s.pose == 2;
        gfx::adapt = true;
        auto hold = [&] {
            game.me.health = 100;
            if (acted) return;
            if (!aboard && !game.me.gunner) game.me.pos = grounded(s.at);
            game.me.yaw = s.yaw;
            game.me.pitch = s.pitch;
            game.me.hurt = game.me.stagger = game.me.kick = 0;
            if (s.pose >= 4 && s.pose <= 5) { game.me.arm = shore::THOMPSON; game.me.clip = 24; }
        };
        hold();
        const int from = game.beach;
        if (s.pose >= 12) for (int k = 0; k < 2400 && game.phase < int(s.at.x); ++k) { game.step(play(game), 1 / 30.f); hold(); }
        for (int k = 0; k < int(s.wait * 30); ++k) {
            Input in;
            in.fire = game.me.gunner && k % 40 < 12;
            if (acted) in = play(game);
            if (s.pose == 13) in.fire = false;
            game.step(in, 1 / 30.f);
            hold();
            if (game.beach != from) break;
        }
        if (still) {
            for (Soldier &w : game.foe) w.active = false;
            for (Extra &e : game.extra) e.active = false;
            game.squad[WHITLOCK].active = false;
            for (int k = 0; k < 2; ++k) {
                Soldier &w = game.foe[2 + k * 3];
                w = Soldier{};
                w.who = ENEMY;
                w.kind = s.pose == 8 ? Soldier::OFFICER : Soldier::RIFLEMAN;
                w.ours = s.pose == 6;
                w.look = uint8_t(k * 2);
                w.active = w.fight = true;
                w.pos = grounded(s.at + Vec{cosf(s.yaw + (k ? .22f : -.2f)), sinf(s.yaw + (k ? .22f : -.2f))} * (2.3f + k * .5f));
                w.yaw = s.yaw + PI - .5f + k;
                w.ready = k;
            }
        }
        const int stage = game.beach;
        measure(s.name, [&](int, bool) {
            if (still) game.time += .02f; else { Input in = acted ? play(game) : Input{}; if (s.pose == 13) in.fire = false; game.step(in, acted ? .001f : .004f); hold(); }
            game.beach = shore::Stage(stage);
            if (s.pose == 1 || s.pose == 4) game.me.zoom = 1;
            if (s.pose == 3 || s.pose == 5) game.me.reload = shore::ARMS[game.me.arm].reload * .62f;
            if (s.wait != 3) game.lineTime = 0;
            game.black = game.white = 0;
        });
    }
}

// Kapitel 7. pose 1 bis 3: Außerirdische vor dem Spieler, 4 und 5 die Waffe, 6 mit dem
// Testspieler laufen, 7 der Einschlag nach `wait` Sekunden
struct LastStop { const char *name; last::Stage stage; Vec at; float yaw, pitch, wait; int pose; };
const LastStop LAST_STOPS[] = {
    {"morgen", last::ARRIVE, {113, 46}, 1.35f, .06f, 3, 0},
    {"morgen2", last::ARRIVE, {122, 100}, 1.7f, .10f, 5, 0},
    {"ebene7", last::HERDS, {186, 163}, .5f, .04f, 3, 0},
    {"flucht7", last::HERDS, {}, 0, 0, 9, 6},
    {"lager7", last::STRANGERS, {262, 196}, .65f, 0, 2, 0},
    {"lager8", last::STRANGERS, {}, 0, 0, 6, 6},
    {"waffe7", last::WEAPON, {285, 215}, .7f, -.10f, 3, 0},
    {"wald7", last::TRACKS, {}, 0, 0, 14, 6},
    {"platz7", last::LANDING_FIELD, {300, 309}, .25f, .05f, 2, 0},
    {"kaefig7", last::LANDING_FIELD, {334, 312}, .65f, .05f, 3, 0},
    {"schiff7", last::LANDING_FIELD, {316, 318}, 2.5f, .30f, 3, 0},
    {"los7", last::LOOSE, {334, 313}, .6f, .05f, 3, 0},
    {"lauf71", last::RUN, {}, 0, 0, 8, 6},
    {"lauf72", last::RUN, {}, 0, 0, 20, 6},
    {"strahl7", last::RUN, {232, 388}, 2.6f, .25f, 6, 0},
    {"lift7", last::LIFT, {}, 0, 0, 4, 6},
    {"fracht7", last::CARGO, {410, 48}, 1.57f, .03f, 2.5f, 0},
    {"fracht8", last::CARGO, {}, 0, 0, 6, 6},
    {"brut7", last::BROOD, {410, 98.5f}, 1.57f, 0, 2, 0},
    {"antrieb7", last::ENGINES, {404, 141}, 1.2f, .10f, 2, 0},
    {"bruecke7", last::BRIDGE, {410, 184}, 1.57f, 0, 3, 0},
    {"klein7", last::TRACKS, {232, 176}, .5f, -.10f, 0, 1},
    {"gross7", last::TRACKS, {232, 176}, .5f, -.04f, 0, 2},
    {"angst7", last::TRACKS, {232, 176}, .5f, -.10f, 0, 3},
    {"plasma7", last::TRACKS, {232, 176}, .5f, 0, 1.5f, 4},
    {"plasma8", last::TRACKS, {232, 176}, .5f, 0, 1.5f, 5},
    {"ein02", last::IMPACT, {}, 0, 0, 2, 7}, {"ein06", last::IMPACT, {}, 0, 0, 6, 7}, {"ein08", last::IMPACT, {}, 0, 0, 8.3f, 7}, {"ein11", last::IMPACT, {}, 0, 0, 11.5f, 7}, {"ein15", last::IMPACT, {}, 0, 0, 15.5f, 7},
    {"ein20", last::IMPACT, {}, 0, 0, 20.6f, 7}, {"ein21", last::IMPACT, {}, 0, 0, 21.8f, 7}, {"ein26", last::IMPACT, {}, 0, 0, 27.3f, 7}, {"ein29", last::IMPACT, {}, 0, 0, 29, 7}, {"ein31", last::IMPACT, {}, 0, 0, 31.4f, 7},
    {"ein32", last::IMPACT, {}, 0, 0, 32.5f, 7}, {"ein35", last::IMPACT, {}, 0, 0, 35, 7}, {"ein39", last::IMPACT, {}, 0, 0, 39.5f, 7}, {"ein46", last::IMPACT, {}, 0, 0, 46, 7}, {"ein52", last::IMPACT, {}, 0, 0, 52.5f, 7},
    {"ein57", last::IMPACT, {}, 0, 0, 57.5f, 7}, {"ein63", last::IMPACT, {}, 0, 0, 63.5f, 7}, {"ein65", last::IMPACT, {}, 0, 0, 65.4f, 7},
};

void visitLast() {
    for (const LastStop &s : LAST_STOPS) if (wanted(s.name)) {
        game.reset();
        game.screen = Game::PLAY;
        game.beginLast(s.stage);
        const bool acted = s.pose >= 6;
        gfx::adapt = true;
        auto hold = [&] {
            game.me.health = 100;
            if (acted) return;
            game.me.pos = grounded(s.at);
            game.me.yaw = s.yaw;
            game.me.pitch = s.pitch;
            game.me.hurt = game.me.stagger = game.me.kick = 0;
        };
        hold();
        for (int k = 0; k < int(s.wait * 30) && game.fate == s.stage; ++k) { game.step(s.pose == 6 ? play(game) : Input{}, 1 / 30.f); hold(); }
        if (s.pose >= 1 && s.pose <= 3) {
            for (last::Imp &q : game.imp) q.active = false;
            game.squad[WHITLOCK].active = false;
            for (int k = 0; k < 3; ++k) {
                last::Imp &q = game.imp[k];
                q = last::Imp{};
                const float a = s.yaw + (k - 1) * .33f;
                q.active = q.awake = true;
                q.big = s.pose == 2;
                q.pos = grounded(s.at + Vec{cosf(a), sinf(a)} * (q.big ? 3.4f : 2.1f));
                q.yaw = s.yaw + PI - .6f + k * .6f;
                q.health = k == 2 && s.pose != 3 ? 0 : 44;
                q.fall = q.health > 0 ? 0 : 3;
                q.ready = k == 0 && s.pose != 3;
                q.look = uint8_t(k);
                q.mode = s.pose == 3 ? last::Imp::PANIC : last::Imp::SHOOT;
                q.speed = s.pose == 3 ? 4 : k == 1 ? 1.2f : 0;
                q.phase = k * .3f;
            }
        }
        const int stage = game.fate;
        const float when = game.stageTime;
        measure(s.name, [&](int, bool) {
            if (s.pose >= 1 && s.pose <= 3) game.time += .02f; else { game.step(s.pose == 6 ? play(game) : Input{}, acted ? .001f : .004f); hold(); }
            game.fate = last::Stage(stage);
            if (s.pose == 7) game.stageTime = when; else game.white = 0;
            if (s.pose == 4) game.me.zoom = 1;
            if (s.pose == 5) game.me.reload = shore::ARMS[game.me.arm].reload * .62f;
            if (acted && s.pose != 7) game.lineTime = 0;
            game.black = 0;
        });
    }
}

// Kapitel 8: pose 6 heißt, der Testspieler spielt selbst; 1 Leute, 2 Kämpfer aus der Nähe
struct NeonStop { const char *name; neon::Stage stage; Vec at; float yaw, pitch, wait; int pose; };
const NeonStop NEON_STOPS[] = {
    {"hof8", neon::ARRIVE, {57, 33}, 1.45f, .10f, 3, 0},
    {"gasse8", neon::ARRIVE, {60, 70}, 0, .06f, 4, 0},
    {"markt8", neon::ARRIVE, {98, 71}, .35f, .04f, 4, 0},
    {"allee8", neon::ARRIVE, {162, 84}, 1.57f, .16f, 5, 0},
    {"allee9", neon::ARRIVE, {166, 150}, -1.7f, .10f, 5, 0},
    {"bar8", neon::SUPPER, {}, 0, 0, 12, 7},
    {"umsturz8", neon::SUPPER, {}, 0, 0, 29, 7},
    {"markt9", neon::TURN, {}, 0, 0, 6, 6},
    {"flucht8", neon::ALLEYS, {}, 0, 0, 7, 6},
    {"sperre8", neon::BARRICADE, {162.5f, 137.5f}, 1.57f, .04f, 14, 0},
    {"sperre9", neon::BARRICADE, {162.5f, 137.5f}, 1.5f, .02f, 26, 0},
    {"laeufer8", neon::WALKERS, {162.5f, 137.5f}, 1.57f, .12f, 11, 0},
    {"strahl8", neon::WALKERS, {}, 0, 0, 15, 6},
    {"flug8", neon::RIDE, {}, 0, 0, 12, 6},
    {"flug9", neon::RIDE, {}, 0, 0, 34, 6},
    {"dach8", neon::SUMMIT, {160.5f, 245}, 1.57f, .06f, 3, 0},
    {"dach9", neon::SUMMIT, {}, 0, 0, 9, 6},
    {"asche8", neon::FALLOUT, {160.5f, 247}, -1.2f, .22f, 20, 0},
    {"asche9", neon::FALLOUT, {160.5f, 247}, 1.5f, .10f, 31, 0},
    {"asche7", neon::FALLOUT, {160.5f, 247}, .5f, .16f, 32.5f, 0},
    {"leute8", neon::ARRIVE, {160.5f, 72}, 1.57f, 0, 0, 1},
    {"kampf8", neon::BARRICADE, {160.5f, 72}, 1.57f, 0, 0, 2},
};

void visitNeon() {
    for (const NeonStop &s : NEON_STOPS) if (wanted(s.name)) {
        game.reset();
        game.screen = Game::PLAY;
        game.beginNeon(s.stage);
        const bool acted = s.pose >= 6, posed = s.pose == 1 || s.pose == 2;
        gfx::adapt = true;
        auto hold = [&] {
            game.me.health = 100;
            if (acted) return;
            Vec p = s.at;
            p.z = world.height(p.x, p.y);
            game.me.pos = p;
            game.me.yaw = s.yaw;
            game.me.pitch = s.pitch;
            game.me.hurt = game.me.stagger = game.me.kick = 0;
        };
        hold();
        for (int k = 0; k < int(s.wait * 30) && (game.era == s.stage || s.stage == neon::SUPPER); ++k) { game.step(s.pose == 6 ? play(game) : Input{}, 1 / 30.f); hold(); }
        if (posed) {
            for (Soldier &w : game.squad) w.active = false;
            for (Extra &e : game.extra) e.active = false;
            for (Soldier &f : game.foe) f.active = false;
            game.me.armed = false;
            for (int k = 0; k < 5; ++k) {
                Soldier &m = game.foe[k] = Soldier{};
                m.who = ENEMY; m.active = true; m.look = uint8_t(k);
                m.ours = k != 4; m.woman = k == 2; m.fight = s.pose == 2;
                m.kind = k == 3 ? Soldier::OFFICER : s.pose == 2 ? Soldier::RIFLEMAN : Soldier::FOLK;
                m.ready = s.pose == 2;
                m.health = 100;
                m.pos = {s.at.x + (k - 2) * 1.05f, s.at.y + 3.1f, 2};
                m.yaw = s.yaw + PI + (k - 2) * .3f;
            }
        }
        if (s.pose >= 6) printf("[ort] %s %.1f %.1f %.1f, Blick %.2f, Mira %.1f %.1f, Whitlock %.1f %.1f\n", s.name, game.me.pos.x, game.me.pos.y, game.me.pos.z, game.me.yaw, game.foe[0].pos.x, game.foe[0].pos.y, game.squad[WHITLOCK].pos.x, game.squad[WHITLOCK].pos.y);
        const int stage = game.era;
        const float when = game.stageTime;
        measure(s.name, [&](int, bool) {
            if (posed) game.time += .02f; else { game.step(s.pose == 6 ? play(game) : Input{}, acted ? .001f : .004f); hold(); }
            game.era = neon::Stage(stage);
            if (s.stage != neon::FALLOUT) game.white = 0; else game.stageTime = when;
            if (acted || s.wait < 6) game.lineTime = 0;
            game.black = 0;
        });
    }
}

// Kapitel 9: pose 6 heißt, der Testspieler spielt selbst; 1 Leute, 2 Kämpfer, 3 Fremde aus der Nähe
struct RingStop { const char *name; ring::Stage stage; Vec at; float yaw, pitch, wait; int pose; };
const RingStop RING_STOPS[] = {
    {"garten9", ring::ARRIVE, {144, 31}, 1.57f, .16f, 4, 0},
    {"bogen9", ring::ARRIVE, {146, 62}, 1.75f, .55f, 4, 0},
    {"sonne9", ring::ARRIVE, {150, 100}, 2.45f, .42f, 4, 0},
    {"bruecke9", ring::ARRIVE, {150, 100}, .9f, .02f, 5, 0},
    {"gasse9", ring::ARRIVE, {126, 88.5f}, 3.0f, .06f, 5, 0},
    {"platz9", ring::ARRIVE, {150, 158}, 1.75f, .10f, 5, 0},
    {"rat9", ring::COUNCIL, {}, 0, 0, 21, 6},
    {"schuss9", ring::REVOLT, {}, 0, 0, 9, 6},
    {"front9", ring::FRONT, {}, 0, 0, 14, 6},
    {"riss9", ring::TORN, {144, 104}, -1.57f, .42f, 9, 0},
    {"schiff9", ring::TORN, {144, 104}, 2.40f, .50f, 26, 0},
    {"linie9", ring::LINE1, {}, 0, 0, 34, 6},
    {"linie8", ring::LINE1, {142, 121.5f}, -1.57f, .02f, 55, 0},
    {"zweite9", ring::LINE2, {}, 0, 0, 24, 6},
    {"treppe9", ring::STEPS, {144, 221}, -1.57f, -.04f, 26, 0},
    {"treppe8", ring::STEPS, {}, 0, 0, 40, 6},
    {"kette9", ring::CHAINS, {}, 0, 0, 15, 6},
    {"kette8", ring::CHAINS, {}, 0, 0, 40, 6},
    {"grube9", ring::ARENA, {}, 0, 0, 14, 6},
    {"grube8", ring::ARENA, {}, 0, 0, 31, 6},
    {"leute9", ring::ARRIVE, {144, 140}, -1.57f, 0, 0, 1},
    {"kampf9", ring::ARRIVE, {144, 140}, -1.57f, 0, 0, 2},
    {"fremde9", ring::ARRIVE, {144, 140}, -1.57f, 0, 0, 3},
};

void visitRing() {
    static constexpr const char *ends[] = {"ende1", "ende2", "ende3", "ende4", "ende5", "ende6"};       // die Tafeln am Schluss
    for (int k = 0; k < 6; ++k) if (wanted(ends[k])) {
        game.reset();
        game.beginRing(ring::ARENA);
        game.chapter = 9;
        game.screen = Game::OUTRO;
        game.card = k;
        game.held = 107;
        measure(ends[k], [&](int, bool) { game.screenTime = 2.5f; });
    }
    for (const RingStop &s : RING_STOPS) if (wanted(s.name)) {
        game.reset();
        game.screen = Game::PLAY;
        game.beginRing(s.stage);
        const bool acted = s.pose >= 6, posed = s.pose > 0 && s.pose < 4;
        gfx::adapt = true;
        auto hold = [&] {
            game.me.health = 100;
            if (acted) return;
            Vec p = s.at;
            p.z = world.height(p.x, p.y);
            game.me.pos = p;
            game.me.yaw = s.yaw;
            game.me.pitch = s.pitch;
            game.me.hurt = game.me.stagger = game.me.kick = 0;
        };
        hold();
        for (int k = 0; k < int(s.wait * 30) && game.arc == s.stage; ++k) { game.step(s.pose == 6 ? play(game) : Input{}, 1 / 30.f); hold(); }
        if (posed) {
            for (Soldier &w : game.squad) w.active = false;
            for (Extra &e : game.extra) e.active = false;
            for (Soldier &f : game.foe) f.active = false;
            game.me.armed = false;
            for (int k = 0; k < 4; ++k) {
                Extra &e = game.extra[k] = Extra{};
                ring::Unit &u = game.soul[k] = ring::Unit{};
                u.kind = ring::Unit::Kind(s.pose == 3 ? 4 + k : k);
                e.active = true;
                e.pos = {s.at.x + (k - 1.5f) * (s.pose == 3 ? 1.6f : 1.05f), s.at.y - (s.pose == 3 ? 4.2f : 3.1f), 2};
                u.yaw = s.yaw + PI + (k - 1.5f) * -.3f;
                e.mode = s.pose >= 2 ? 3 : 1;
            }
            if (s.pose >= 2) game.arc = ring::LINE1;
            if (s.pose == 1) { Soldier &m = game.foe[0]; m = Soldier{}; m.who = ENEMY; m.active = m.ours = true; m.kind = Soldier::FOLK; m.look = 4; m.health = 100; m.pos = {s.at.x + 2.6f, s.at.y - 3.3f, 2}; m.yaw = PI / 2; }
        }
        if (acted) printf("[ort] %s %.1f %.1f %.1f, Blick %.2f\n", s.name, game.me.pos.x, game.me.pos.y, game.me.pos.z, game.me.yaw);
        const int stage = game.arc;
        const float when = game.stageTime;
        measure(s.name, [&](int, bool) {
            if (posed) game.time += .02f; else { game.step(s.pose == 6 ? play(game) : Input{}, acted ? .001f : .004f); hold(); }
            game.arc = ring::Stage(stage);
            game.stageTime = when;
            if (acted || s.wait < 6) game.lineTime = 0;
            game.black = 0;
        });
    }
}

void tour() {
#ifdef OFFEN
    gfx::culling = false;
#endif
    for (;;) {
        if (TOUR == 2) {
            if (*only) for (const char *n : {"lauf3", "lauf20", "lauf21"}) run(n, false);
            visitVale();
            continue;
        }
        if (TOUR == 9) {
            if (*only) for (const char *n : {"lauf90", "lauf91", "lauf92", "lauf93", "lauf94"}) run(n, false);
            visitRing();
            continue;
        }
        if (TOUR == 8) {
            if (*only) for (const char *n : {"lauf80", "lauf81", "lauf82", "lauf83"}) run(n, false);
            visitNeon();
            continue;
        }
        if (TOUR == 7) {
            if (*only) run("lauf70", false);
            visitLast();
            continue;
        }
        if (TOUR == 6) {
            if (*only) run("lauf19", false);
            visitShore();
            continue;
        }
        if (TOUR == 5) {
            if (*only) for (const char *n : {"lauf8", "lauf9", "lauf10", "lauf50", "lauf51"}) run(n, false);
            visitField();
            continue;
        }
        if (TOUR == 4) {
            if (*only) for (const char *n : {"lauf5", "lauf6", "lauf7"}) run(n, false);
            visitTown();
            continue;
        }
        if (TOUR == 3) {
            if (*only) run("lauf4", false);
            visitIce();
            continue;
        }
        if (*only) run("lauf1", true);
        if (*only) run("lauf2", false);
        visitNight();
        for (const Stop &s : STOPS) if (wanted(s.name)) {
            visit(s);
            measure(s.name, [&](int f, bool last) {
                // Rauch und Gang laufen weiter, der Spieler steht
                for (int k = 0; k < (f ? 1 : 60); ++k) {
                    Player keep = game.me;
                    Dino dinos[Game::DINOS];
                    memcpy(static_cast<void *>(dinos), game.dino, sizeof dinos);
                    Soldier mate = game.squad[WHITLOCK];
                    game.step(Input{}, 1 / 30.f);
                    if (mate.speed > 0 || !strcmp(s.name, "trupp")) {
                        mate.ready = game.squad[WHITLOCK].ready;
                        mate.flash = last && !mate.speed ? .06f : 0;
                        mate.pitch = game.squad[WHITLOCK].pitch;
                        if (!mate.speed) mate.yaw = game.squad[WHITLOCK].yaw;
                        mate.phase += mate.speed / 30 / 2.4f;
                        mate.phase -= floorf(mate.phase);
                        game.squad[WHITLOCK] = mate;
                    }
                    game.me = keep;
                    for (int q = 0; q < Game::DINOS; ++q) {
                        float ph = dinos[q].phase + dinos[q].speed / 30 / (dinos[q].species == RAPTOR ? 1.7f : 5.4f);
                        dinos[q].phase = ph - floorf(ph);
                        dinos[q].jaw = dinos[q].mood == CHARGE ? .6f : 0;
                    }
                    memcpy(static_cast<void *>(game.dino), dinos, sizeof dinos);
                    game.screen = s.screen;
                    if (s.screen == Game::INTRO) { game.card = 1; game.screenTime = 2; }
                }
            });
        }
    }
}
#endif
}  // namespace

int main() {
    for (int k = 0; k < TONES; ++k) slot(k) = SFXHND_INVALID;
    snd_stream_init();
    if (!gfx::init() || !openPack(SHARED, "gemein", take, nullptr)) { printf("[spaltzeit] Grafik oder Disc nicht bereit\n"); return 1; }
    for (int k = 0; k < TONES; ++k) kept[k] = slot(k) != SFXHND_INVALID;
    gfx::common();
    fetch = load;
    music::init();
#ifdef WECHSEL                          // jeder Wechsel zwischen zwei Kapiteln, mit Musik daraus
    for (int k : {1, 2, 3, 4, 5, 1, 3, 1, 4, 2, 4, 3, 5, 2, 1, 5, 4, 5}) {
        load(k);
        static const char *const piece[] = {"", "flug.snm", "tal.snm", "schlacht.snm", "sturm.snm", "linie.snm"};
        size_t length;
        music::play(asset(piece[k], length), .6f);
        thd_sleep(400);
    }
    printf("[wechsel] fertig\n");
    return 0;
#endif
#ifdef TOUR
    load(TOUR);
#else
    vblank_handler_add(collectMouse, nullptr);
    start();
    game.title();
#endif
    printf("[spaltzeit] bereit\n");
#ifdef TOUR
    tour();
#endif
    gfx::adapt = true;
    uint64_t last = timer_us_gettime64();
    unsigned frames = 0, cpu = 0, worst = 0, logic = 0, most = 0, lost = 0;
    uint64_t since = last;
#ifdef PILOT
    unsigned late = 0, dear = 0, part[gfx::PARTS]{};
    struct { int beat; unsigned draw, think; } latest{};
    Vec where;
#endif
    for (;;) {
        uint64_t now = timer_us_gettime64();
        // Die Zeit läuft im Takt der Bilder, die man sieht: 2/60 s je Bild. Die Uhr
        // schwankt mit der Rechenzeit, damit zitterte jede gleichmäßige Bewegung.
        const float dt = clamp(gfx::stats.beat * (1 / 59.94f), 1 / 60.f, .1f);
        Input in = readInput();
        pause(in);
#ifdef PILOT
#ifndef TASTEN                          // sonst spielt jemand mit Tastatur und Maus
        if (game.screen == Game::TITLE) { game.pick = PILOT; game.row = Game::CHAPTER; }
#ifdef WEITER                           // vom Spielstand aus
        if (game.screen == Game::TITLE && game.resumable()) game.row = Game::CONTINUE;
#endif
        in = play(game);
#endif
        static int goal = -1;
        static int stage = -1;
        if (game.prologue() && game.screen == Game::PLAY && game.stage != stage) printf("[pilot] Abschnitt %d, Leben %d, Rumpf %d\n", stage = game.stage, int(game.me.health), int(game.heli.hull));
        if (game.goal != goal) printf("[pilot] Ziel %d, Leben %d\n", goal = game.goal, int(game.me.health));
        static int vale = -1, done = 0, lake = 0, town = 0, field = 0, beach = 0, fate = 0, era = 0, arc = 0;
#ifdef ETAPPE                           // gleich an einen Abschnitt von Kapitel 2 oder 3
        if (vale < 0 && game.act == Game::VALLEY && game.screen == Game::PLAY) game.beginValley(valley::Stage(ETAPPE));
        if (lake == 0 && game.act == Game::ICE && game.screen == Game::PLAY) game.beginIce(ice::Stage(ETAPPE));
        if (town == 0 && game.act == Game::CITY && game.screen == Game::PLAY) game.beginCity(city::Stage(ETAPPE));
        if (field == 0 && game.act == Game::WAR && game.screen == Game::PLAY) game.beginWar(war::Stage(ETAPPE));
        if (beach == 0 && game.act == Game::DDAY && game.screen == Game::PLAY) game.beginShore(shore::Stage(ETAPPE));
        if (fate == 0 && game.act == Game::DOOMSDAY && game.screen == Game::PLAY) game.beginLast(last::Stage(ETAPPE));
        if (era == 0 && game.act == Game::NEON && game.screen == Game::PLAY) game.beginNeon(neon::Stage(ETAPPE));
        if (arc == 0 && game.act == Game::RING && game.screen == Game::PLAY) game.beginRing(ring::Stage(ETAPPE));
#endif
        if (game.act == Game::VALLEY && game.screen == Game::PLAY && game.vale != vale) printf("[pilot] Tal %d, Leben %d, Pfeile %d\n", vale = game.vale, int(game.me.health), game.me.arrows);
        if (game.screen == Game::OUTRO && done != game.chapter) printf("[pilot] Kapitel %d geschafft, %d Neustarts\n", done = game.chapter, game.deaths);
        if (game.act == Game::ICE && game.screen == Game::PLAY && game.lake != lake) printf("[pilot] Eis %d, Leben %d, Neustarts %d\n", lake = game.lake, int(game.me.health), game.deaths);
        if (game.act == Game::CITY && game.screen == Game::PLAY && game.town != town) printf("[pilot] Stadt %d, Leben %d, Neustarts %d\n", town = game.town, int(game.me.health), game.deaths);
        if (game.act == Game::WAR && game.screen == Game::PLAY && game.field != field) printf("[pilot] Feld %d, Leben %d, Neustarts %d\n", field = game.field, int(game.me.health), game.deaths);
        if (game.act == Game::DDAY && game.screen == Game::PLAY && game.beach != beach) printf("[pilot] Strand %d, Leben %d, Neustarts %d\n", beach = game.beach, int(game.me.health), game.deaths);
        if (game.act == Game::DOOMSDAY && game.screen == Game::PLAY && game.fate != fate) printf("[pilot] Tag %d, Leben %d, Neustarts %d\n", fate = game.fate, int(game.me.health), game.deaths);
        if (game.act == Game::NEON && game.screen == Game::PLAY && game.era != era) printf("[pilot] Neon %d, Leben %d, Neustarts %d\n", era = game.era, int(game.me.health), game.deaths);
        if (game.act == Game::RING && game.screen == Game::PLAY && game.arc != arc) printf("[pilot] Ring %d, Leben %d, Neustarts %d\n", arc = game.arc, int(game.me.health), game.deaths);
#ifndef DURCH                           // sonst spielt er bis zum letzten Kapitel weiter
        if (PILOT == 8 && arc > 0) { printf("[pilot] Kapitel 9 läuft\n"); return 0; }
        if (PILOT == 7 && era > 0) { printf("[pilot] Kapitel 8 läuft\n"); return 0; }
        if (PILOT == 6 && fate > 0) { printf("[pilot] Kapitel 7 läuft\n"); return 0; }
        if (PILOT == 5 && beach > 0) { printf("[pilot] Kapitel 6 läuft\n"); return 0; }
        if (PILOT == 4 && field > 0) { printf("[pilot] Kapitel 5 läuft\n"); return 0; }
        if (PILOT == 3 && town > 0) { printf("[pilot] Kapitel 4 läuft\n"); return 0; }
        if (PILOT == 2 && lake > 0) { printf("[pilot] Kapitel 3 läuft\n"); return 0; }
        if (PILOT == 1 && vale > 0) { printf("[pilot] Kapitel 2 läuft\n"); return 0; }
#endif
        if (done == 9 && game.card == int(sizeof ring::OUTRO / sizeof *ring::OUTRO) - 1) return 0;
#endif
        if (!game.paused) {
            // Kurze Schritte, damit niemand durch Wände läuft. Ein gewöhnliches Bild
            // dauert 33,37 ms, also etwas über 1/30 s, und kommt mit einem Schritt aus.
            int steps = dt > .036f ? 1 + int(dt * 30) : 1;
            for (int k = 0; k < steps; ++k) {
                game.step(in, dt / steps);
                playSounds();
                in.use = in.jump = in.reload = in.ok = false;
                in.turnBy = in.lookBy = 0;
                in.dx = in.dy = 0;
            }
        }
        keep(dt);
        const unsigned thought = unsigned(timer_us_gettime64() - now);
        logic += thought;
        gfx::frame(game);
        cpu += gfx::stats.buildUs;
        if (gfx::stats.buildUs > worst) worst = gfx::stats.buildUs;
        if (unsigned(gfx::stats.vertices) > most) most = gfx::stats.vertices;
        lost += gfx::stats.dropped;
#ifdef PILOT
        // Nur sammeln: Eine Zeile auf die serielle Konsole dauert selbst 10 ms und
        // mehr und ließe das nächste Bild ausfallen.
        static unsigned draw = 0, think = 0;            // vom Bild davor, denn dt misst dieses
        static int told = 0;
        if (gfx::stats.beat > 2 && frames) {            // der Bildschirm zeigte das alte Bild noch einmal
            late += gfx::stats.beat - 2;
            if (draw + think > latest.draw + latest.think) latest = {gfx::stats.beat, draw, think};
        }
        draw = gfx::stats.buildUs;
        think = thought;
        if (draw > 30500) ++dear;
        if (draw >= worst) { memcpy(part, gfx::stats.part, sizeof part); where = game.me.pos; }
        if (gfx::stats.vertices > 29500 && ++told % 5 == 1) {
            const unsigned *q = gfx::stats.points;
            printf("[voll] Pflanzen %u, Boden %u, Modelle %u, Himmel %u, Figuren %u, Rest %u, Stufe %.2f\n", q[1], q[2], q[3], q[4], q[5], q[6], double(gfx::ease));
        }
#endif
        if (++frames == 300) {
            printf("[spaltzeit] %u us je Bild, Zeichnen %u (max %u), Logik %u, höchstens %u Eckpunkte, %u verworfen\n", unsigned((now - since) / 300), cpu / 300, worst, logic / 300, most, lost);
#ifdef PILOT
            printf("[takt] %u Takte zu spät, längstes %d Takte nach Zeichnen %u und Logik %u us; %u teuer, teuerstes bei %.0f,%.0f: Vorlauf %u, Pflanzen %u, Boden %u, Modelle %u, Himmel %u, Figuren %u, Rest %u, Stufe %.2f\n", late, latest.beat, latest.draw, latest.think, dear,
                double(where.x), double(where.y), part[0], part[1], part[2], part[3], part[4], part[5], part[6], double(gfx::ease));
            late = dear = 0;
            latest = {};
#endif
            const music::Report r = music::report();
            printf("[musik] %s, %u Blöcke, %u spät, %u us je Sekunde, Spitze %d\n", score::track(game) ? score::track(game) : "still", r.blocks, r.late, r.micros / 10, r.peak);
            most = lost = frames = cpu = worst = logic = 0;
            since = now;
        }
    }
}
