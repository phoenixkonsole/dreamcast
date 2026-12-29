// Plays for itself from a text (walk.txt on test discs, MOH_WALK of the PC
// test). Lines "seconds forward side up yaw pitch
// buttons" (turns in degrees per second) play instead of a controller; after
// every line the picture stands still for tools/tour.sh. A line ": command" is
// a command of the player before the next step ("tele", "testthread", ...),
// ": view yaw pitch" turns the player, ": menu 1" presses START (moh_hud.h),
// ": server text" is a command of the server,
// ": go x y" walks to a point until it is there or the time is over, ": look x y z"
// looks at a point, ": fight on off" shoots at every enemy in sight in bursts
// ("fight 0" ends it), ": run" runs about like the other player, ": film" leaves out the pauses for a recording,
// ": effect name distance" shows an effect of models/fx, "grenade" or "rocket".
// ": to x y z" or ": to name" goes there on the ways of the figures (moh_route.cpp), opens doors and jumps where it is stuck,
// ": press x y z" uses what is there, ": shoot name" shoots at an entity until it is destroyed; all until the time is over.
// ": crash illegal|error|abort|hang" stops the game, to look at the blue screen (moh_crash.cpp).
// ": checkpoint", ": back", ": save", ": load": saved games in memory and on the memory card.
#pragma once
void walkAnew();                         // a saved game brings its own direction, and the walk goes on from its step
void walkKept();                         // the game is saved now
#include <cstdio>
#include "moh_play.h"

extern bool walkFilm;
// own: commands of the platform, true if it was one. ready: after every step.
void walkLoad(FILE *f, bool (*own)(const char *command), void (*ready)(bool last));
PlayInput walkInput(float seconds);
PlayInput walkOther(int player, float seconds);         // the other players: run about and shoot each other
unsigned walkButtons(int player);                       // for their menus, buttons of moh_hud.h
