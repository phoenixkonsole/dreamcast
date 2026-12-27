// The controller, as seen by the engine and by the menu.
#ifndef SAM_INPUT_H
#define SAM_INPUT_H

enum {
  SAM_A = 1, SAM_B = 2, SAM_X = 4, SAM_Y = 8, SAM_START = 16,
  SAM_UP = 32, SAM_DOWN = 64, SAM_LEFT = 128, SAM_RIGHT = 256,
  SAM_L = 512, SAM_R = 1024,          // triggers pulled more than a third
  SAM_BUTTONS = 11
};

struct SamPad {
  float x, y;                         // stick, -1..1 without the dead zone, y down
  float l, r;                         // triggers, 0..1
  unsigned buttons;
};

// Current state; false without a controller. The first one belongs to the first player.
bool Sam_ReadPad( SamPad &pad, int iPad=0);
int Sam_PadCount(void);

#endif
