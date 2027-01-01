// Saved games: what the game writes down (archive.cpp of the engine), packed.
#pragma once
extern void (*playerAtLeast)(float part);      // moh_route.cpp: the player has at least this part of the full health
bool saveGame();            // the state of now, in memory. False: not now, or no memory
bool saveLoad();            // back to it, on the same map
bool saveThere();
extern void (*saveMore)(bool loading);       // for what is not in the game: MOH_SaveWrite, MOH_SaveRead
int saveBytes(const uint8_t *&data);        // to keep it somewhere else ...
bool savePut(const uint8_t *data, int size);    // ... and back
