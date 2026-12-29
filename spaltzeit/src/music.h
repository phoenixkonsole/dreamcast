#pragma once
#include <cstddef>
#include <cstdint>

// Musik aus dem Hauptspeicher: ein eigener Faden füllt den Tonstrom, auch während die Disc liest
namespace music {
bool init();
// Dateien aus tools/make_music.py. Wechselt mit Überblendung, dasselbe Stück läuft weiter; null blendet aus
void play(const uint8_t *data, float level);
// Lässt sofort alles los außer keep; danach darf der übrige Speicher weg
void drop(const uint8_t *keep);
struct Report { unsigned blocks, late, micros; int peak; };
Report report();                        // seit dem letzten Aufruf
}
