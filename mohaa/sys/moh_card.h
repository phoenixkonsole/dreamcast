// A saved game on the memory card. A thread reads and writes it: a card is slow.
#pragma once
#include <stdint.h>
void cardLook();                        // starts to look for a saved game ...
const char *cardLabel();                // ... and this one was found; "": none
bool cardBusy();
void cardWrite(const uint8_t *data, int size, const char *label);      // the data must stay until it is not busy any more
uint8_t *cardRead(int &size);           // waits for it; free() afterwards. Null: nothing there
bool cardSaid(char *text, int size);    // news for the player, once
