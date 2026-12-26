// Datenpakete aus tools/make_packs.py. Auf der Disc liegen sie als Dateien; die
// Testprogramme tragen sie in der Romdisk und benutzen sie dort ohne Kopie.
#pragma once
#include <cstddef>
#include <cstdint>

// Was im Speicher bleibt: Karten, Netze, Figuren
const uint8_t *asset(const char *name, size_t &size);

enum Shelf { SHARED, CHAPTER, SHELVES };
// Lädt ein Paket und wirft das vorige aus demselben Fach weg. `pass` bekommt jede
// flüchtige Datei (Textur, Ton) einmal, danach ist sie fort. `done` läuft 0..1.
bool openPack(Shelf shelf, const char *name, void (*pass)(const char *name, const uint8_t *data, size_t size), void (*progress)(float done));
