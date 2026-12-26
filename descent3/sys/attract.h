// The game shows itself: after a while in the main menu the ship flies the
// level alone, until somebody touches the controls. dc_attract.cpp
#pragma once
struct object;
constexpr int IDV_ATTRACT = -2; // what the menu then answers
struct game_controls;
#ifdef __DREAMCAST__
extern bool attract_On;
bool attract_Idle();                              // asked by the main menu in every picture: is it time?
void attract_Start();
void attract_Fly(object *ship, game_controls *c); // instead of what the player does
bool attract_Over();                              // asked while the level runs: back to the menu?
void attract_End();                               // back on the way to the menu
bool attract_Touched();                           // somebody used the controls; true: and it is not for the game
#else
constexpr bool attract_On = false;
inline bool attract_Idle() { return false; }
inline void attract_Start() {}
inline void attract_Fly(object *, game_controls *) {}
inline bool attract_Over() { return false; }
inline void attract_End() {}
#endif
