#pragma once
// Welches Stück gerade gehört wird. Ohne Dreamcast-Teile, damit der PC-Test es prüfen kann
#include "game.h"
#include "night.h"
#include "valley.h"
#include "ice.h"
#include "city.h"
#include "war.h"
#include "impact.h"
#include "neon.h"
#include "ring.h"

namespace score {
// null heißt Stille
inline const char *track(const Game &g) {
    if (g.screen == Game::TITLE || g.screen == Game::INTRO || g.screen == Game::OUTRO) return "titel.snm";
    if (g.screen == Game::FALLEN) return nullptr;
    switch (g.act) {
        case Game::NIGHT: return g.stage >= night::HIT ? nullptr : g.stage == night::FLY ? "flug.snm" : "nacht.snm";      // der Absturz gehört dem Lärm
        case Game::BAY: return "bucht.snm";
        case Game::VALLEY: return g.vale == valley::HUNTERS || g.vale == valley::PRIEST ? "priester.snm" : "tal.snm";
        case Game::ICE: return g.lake == ice::DUEL ? "zweikampf.snm" : g.lake >= ice::MELEE && g.lake <= ice::BREAKING ? "schlacht.snm" : "schnee.snm";
        case Game::CITY: return g.town <= city::FEAST ? "stadt.snm" : g.town <= city::STREET ? "sturm.snm" : g.town == city::COURT || g.merlin < .5f ? "mabon.snm" : "merlin.snm";
        case Game::WAR: return g.ruin > 0 && g.ruin < 5 ? nullptr : g.field <= war::MUSTER || g.field == war::WOODS || g.field == war::POWDER ? "nebel.snm" : g.field >= war::ADVANCE ? "marsch.snm" : "linie.snm";
        case Game::DDAY: return g.ruin > 0 && g.ruin < 5 ? nullptr : g.beach >= shore::LANDING && g.beach <= shore::BLOW && g.beach != shore::WALL ? "strand.snm" : g.beach == shore::TRENCHES_ || g.beach == shore::FUSE || g.beach == shore::HOLD ? "strand.snm" : "ebbe.snm";
        case Game::DOOMSDAY:                                // nach dem Blitz ist es still, bis die Bodenwelle da ist
            if (g.fate == last::IMPACT) return g.stageTime < last::STRIKE - .3f ? "omen.snm" : g.stageTime < last::QUAKE ? nullptr : "einschlag.snm";
            return g.fate <= last::HERDS || g.fate == last::WEAPON ? "omen.snm" : g.fate >= last::CARGO && g.fate <= last::ENGINES ? "schiff.snm" : g.fate == last::DONE ? nullptr : "fremde.snm";
        case Game::NEON:                                    // beim Umsturz bricht die Musik ab, auf dem Dach ist es erst still
            if (g.era <= neon::SUPPER) return g.stageTime > neon::WAR_AT - 3 && g.era == neon::SUPPER ? nullptr : "regen.snm";
            return g.era == neon::RIDE || g.era == neon::SUMMIT ? "jagd.snm" : g.era == neon::FALLOUT ? g.stageTime < 4 ? nullptr : "asche.snm" : g.era == neon::DONE ? nullptr : "aufstand.snm";
        case Game::RING:                                    // der Schuss, der Riss im Himmel und die Grube gehören der Stille
            if (g.arc == ring::COUNCIL && g.stageTime > ring::SHOT_AT - 4) return nullptr;
            if (g.arc <= ring::COUNCIL || (g.arc == ring::TORN && g.stageTime > 20)) return g.arc == ring::TORN ? "untergang.snm" : "ring.snm";
            return g.arc <= ring::FRONT ? "brueder.snm" : g.arc == ring::TORN || g.arc == ring::DONE ? nullptr : g.arc <= ring::STEPS ? "untergang.snm" : g.arc == ring::CHAINS ? "ketten.snm" : nullptr;
        default: return nullptr;
    }
}
// Musik tritt hinter Gesprochenes und hinter die Pause zurück
inline float level(const Game &g) {
    const float base = g.screen != Game::PLAY ? .85f : g.act == Game::NIGHT || g.act == Game::BAY ? .55f : .62f;
    return base * (g.paused ? .35f : g.screen == Game::PLAY && g.lineTime > 0 ? .62f : 1);
}
}
