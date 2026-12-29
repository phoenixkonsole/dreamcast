// The controller in the menus. The engine's windows were made for a mouse: here
// the D-pad jumps from one control to the next and takes the cursor along, so
// that A is a click on what has the frame around it.
#pragma once
#include <cstdint>

class UIWindow;

enum PadKind { // what A does on a control, see UIGadget::PadSpot()
  PAD_NONE,
  PAD_CLICK, // clicks
  PAD_ENTER, // selects with Enter (the mouse needs a double click)
  PAD_EDIT   // clicks; then the D-pad writes
};
struct PadRect {
  int x, y, w, h; // in the window
};

enum PadDo { PADDO_NOTHING, PADDO_KEYS, PADDO_CLICK, PADDO_ENTER, PADDO_SPACE };
bool padui_On();                    // the controller was used last, not the mouse
void padui_SetOn(bool on);
void padui_Frame();                 // once for every look at the controller while there is a cursor
PadDo padui_Move(int dx, int dy);   // the D-pad; PADDO_KEYS: send the arrow key instead
PadDo padui_Press(bool start);      // A or Start: what to send
bool padui_InComputer();            // briefing, goals, automap
bool padui_Flies();                 // the automap: the controller flies although there is a cursor
void padui_WindowChanged();         // a window opened or closed
void padui_Draw(UIWindow *w);       // the frame, after the window was drawn

void padui_Start();                 // Start was pressed in the flight: the Esc that follows comes from it
void padui_NoStart();               // this one does not
bool padui_TakeStart();             // did the last Esc come from Start?
int padui_GameMenu();               // the menu in the flight: returns a GAME_..._INTERFACE
void padui_ControllerPage();        // layout, sensitivity, invert
