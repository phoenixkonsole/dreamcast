// Reading from the disc in pieces of 64 KB through one buffer for all files:
// single small readings take 16 ms each, seeking on a real disc even longer.
#pragma once
#include <cstddef>
struct Disc { int file; long at, size; };
bool discOpen(Disc &disc, const char *path);
size_t discRead(Disc &disc, void *to, size_t bytes);
