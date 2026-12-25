// Dateien der eingebauten Romdisk, ohne Kopie direkt aus dem Speicher.
#pragma once
#include <cstddef>
#include <cstdint>
const uint8_t *asset(const char *name, size_t &size);
