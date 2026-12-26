// Sprache der Anzeige. Im Quelltext stehen die deutschen Texte, text.cpp hat die englischen dazu.
#pragma once
namespace text {
extern bool english;
const char *tr(const char *german);     // unverändert, wenn Deutsch gewählt ist oder nichts dazu steht
}
