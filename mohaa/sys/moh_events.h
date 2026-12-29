// What a client would do with sounds, commands in animations and messages.
#pragma once
#include "moh_map.h"
void eventExplosion(bool rocket, Vec at);
void eventsInit();                      // the subtitles
void eventsReset();                     // after loading
void eventsTick();                      // after every step of the server
