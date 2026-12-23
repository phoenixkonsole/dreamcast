#ifndef DC_VMU_H
#define DC_VMU_H

// The saved game and the settings on a memory card, see dc_vmu.cpp.

void DC_VmuInit();
// Starts to save the running game. The result comes a few frames later.
void DC_SaveGame();
// 0: not done yet, else the text for the player
const char *DC_SaveResult();
// What is saved on one of the cards, NULL: nothing. Reads the card.
const char *DC_SavedGame();
void DC_LoadGame();
void DC_StoreSettings();

#endif
