// Spielstand auf der Memory Card: eine Datei zu zwei Blöcken, geschrieben im Hintergrund.
#pragma once
#include "game.h"

namespace save {
struct Data {
    Mark mark;
    bool english = false;
    Handling handling;
    bool operator==(const Data &) const = default;
};
bool load(Data &out);                   // beim Start, wartet auf die Karte. Falsch: kein Stand
bool card();                            // steckt eine Memory Card?
void store(const Data &d);              // kehrt sofort zurück; der letzte Auftrag gilt
Game::Notice state();                   // WRITING, dann einmal WRITTEN, CARD_FULL, NO_CARD oder WRITE_FAILED, sonst NO_NOTICE
}
