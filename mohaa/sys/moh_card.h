// A saved game and the settings on the memory card. A thread reads and writes it: a card is slow.
#pragma once
#include <stdint.h>
void cardLook();                        // starts to look for a saved game ...
const char *cardLabel();                // ... and this one was found; "": none
bool cardBusy();
void cardWrite(const uint8_t *data, int size, const char *label);      // the data must stay until it is not busy any more
uint8_t *cardRead(int &size);           // waits for it; free() afterwards. Null: nothing there
// The settings of the player, a small file of its own. Written like a saved game, but the data is copied.
bool settingsRead(void *data, int size);        // waits for it; false: none of this size
void settingsWrite(const void *data, int size);
bool cardSaid(char *text, int size);    // news for the player, once
