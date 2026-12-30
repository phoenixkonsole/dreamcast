// The saved game: which level, what the player had when it began, and the state of
// the level if it was saved later (sam_state.cpp).
#ifndef SAM_SAVE_H
#define SAM_SAVE_H

struct SamSave {
  char magic[4];                 // "SAM2"
  int difficulty;
  char level[80];
  float health, armor;
  int keys, mana, weapons, weapon;
  int ammo[6];
  int stats[8];                  // score, kills, ... of the game so far
  float seconds;
  char group[32];                // where the level begins for who comes from another one
  int state;                     // size of what follows on the card, 0: only the beginning
  int count;                     // the highest is the newest, if several cards have one
};

extern SamSave samSave;          // empty magic: none
extern bool samSaveApply;        // the level that begins gets the values of samSave

// What the next level begins with. The console starts the program anew for it:
// only then is the memory in one piece, see sam_restart.cpp.
struct SamNext {
  enum { NO_NEXT, LEVEL, SAVED, STATE, CHANGE, DEMO };  // SAVED: from its beginning, STATE: from where it was saved
  int kind;                      // CHANGE: with what is in samSave, from the marker of the group on
  char level[80];
  int link;                      // CHANGE: WorldLinkType, DEMO and NO_NEXT: the number of the next demo
  float place[4][6];             // and the players as seen from the link
  int difficulty;
  int players;                   // more than one: on a split screen, nothing is saved
  int mode, limit, minutes;      // see SamGame
  SamSave things[4];             // CHANGE with several players: what they have, empty magic: they were dead, only the score counts
};
extern SamNext samNext;
int Sam_KeptPlayers(void);       // of the start that comes, before Sam_Restarted
extern bool samLeave;            // the player is at an exit, samNext says where it leads

bool Sam_Restart(void);          // with samNext and samSave; returns if it cannot
bool Sam_Restarted(void);        // are they from before a start?

void Sam_LoadCard(void);         // looks for a saved game
const char *Sam_StoreCard(void); // NULL or what is wrong
const char *Sam_StoreControls(void);  // the page "Controls", a file of its own
const char *Sam_SaveGame(void);  // with the state of the level

extern bool samStateFailed;      // loading ended in the middle
struct XzWork;
void Sam_BeginState(bool bLoad);
void Sam_NoState(void);            // the level that begins cannot be saved
void Sam_AfterTick(void);
bool Sam_StateBegins(void);        // the level is there, but not the state that saved games go by
void Sam_StateLoaded(void);
unsigned char *Sam_ReadState(int &size);  // from the card, for free()
int Sam_SaveState(XzWork *work, unsigned char *out, int room);

#endif
