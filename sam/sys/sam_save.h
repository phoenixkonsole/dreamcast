// The saved game: which level, and what the player had when it began.
#ifndef SAM_SAVE_H
#define SAM_SAVE_H

struct SamSave {
  char magic[4];                 // "SAM1"
  int difficulty;
  char level[80];
  float health, armor;
  int keys, mana, weapons, weapon;
  int ammo[6];
  int stats[8];                  // score, kills, ... of the game so far
  float seconds;
};

extern SamSave samSave;          // empty magic: none
extern bool samSaveApply;        // the level that begins gets the values of samSave

void Sam_LoadCard(void);         // looks for a saved game
const char *Sam_StoreCard(void); // NULL or what is wrong

#endif
