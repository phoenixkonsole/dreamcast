// Controller, keyboard and mouse on the Maple bus. Keyboard and mouse become
// the SDL events that the engine reads; the controller is joystick 1 in the
// flight and works as mouse and keyboard where the engine shows a cursor.
#include <cstdlib>
#include <initializer_list>
#include <cstring>

#include <kos.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/maple/keyboard.h>
#include <dc/maple/mouse.h>
#include <dc/vblank.h>

#include <SDL3/SDL.h>

#include "attract.h"
#include "joystick.h"
#include "padui.h"
#include "port.h"

extern bool ui_IsCursorVisible();
extern bool test_Input; // dc_test.cpp
extern void test_ShowEvent(const SDL_Event &e);
extern const cont_state_t *test_Pad();

namespace {
SDL_Event Queue[64];
unsigned Head, Tail;
void Push(const SDL_Event &e) {
  if (test_Input)
    test_ShowEvent(e);
  if (attract_Touched())
    return;
  if (Head - Tail < 64)
    Queue[Head++ % 64] = e;
}
void Key(uint32_t k, bool down) {
  SDL_Event e{};
  e.key = {down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP, k, 0, down, false};
  Push(e);
}
void Button(int n, bool down) {
  SDL_Event e{};
  e.button = {down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP, (uint8_t)n, down};
  Push(e);
}
void Move(float x, float y) {
  SDL_Event e{};
  e.motion = {SDL_EVENT_MOUSE_MOTION, x, y};
  Push(e);
}

// The mouse reports what it moved since the last request. KOS asks at every
// vertical blank, a picture of the game takes longer: add it up.
volatile int Moved[3];
volatile unsigned Clicked;
void SumMouse(uint32_t, void *) {
  maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_MOUSE);
  mouse_state_t *s = dev ? (mouse_state_t *)maple_dev_status(dev) : nullptr;
  if (!s)
    return;
  Moved[0] += s->dx, Moved[1] += s->dy, Moved[2] += s->dz;
  Clicked |= s->buttons;
  s->dx = s->dy = s->dz = 0;
}

const cont_state_t *Pad() {
  if (const cont_state_t *t = test_Pad())
    return t;
  maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
  return dev ? (const cont_state_t *)maple_dev_status(dev) : nullptr;
}

int Stick(int v) { // -128..127, with a dead zone
  const int d = abs(v) - 12;
  if (d <= 0)
    return 0;
  const int r = d * 32767 / 110;
  return v < 0 ? -(r > 32767 ? 32767 : r) : r > 32767 ? 32767 : r;
}

uint32_t KeyCode(int usage) {
  static const uint8_t ascii[] = {SDLK_RETURN, SDLK_ESCAPE, SDLK_BACKSPACE, SDLK_TAB, SDLK_SPACE, '-', '=', '[', ']',
                                  '\\', '\\', ';', '\'', '`', ',', '.', '/'};
  if (usage >= 4 && usage < 30)
    return 'a' + usage - 4;
  if (usage >= 30 && usage < 40)
    return usage == 39 ? '0' : '1' + usage - 30;
  if (usage >= 40 && usage < 57)
    return ascii[usage - 40];
  if (usage == 0x4c)
    return SDLK_DELETE;
  return SDLK_HID(usage);
}

void Keyboard() {
  static uint8_t down[32];
  maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_KEYBOARD);
  kbd_state_t *kbd = dev ? kbd_get_state(dev) : nullptr;
  for (int k = 4; k < 0x65; k++) {
    const bool now = kbd && kbd->key_states[k].is_down, was = down[k / 8] >> (k & 7) & 1;
    if (now != was) {
      down[k / 8] ^= 1 << (k & 7);
      if (now)
        padui_NoStart(), padui_SetOn(false);
      Key(KeyCode(k), now);
    }
  }
  static unsigned mods;
  const unsigned m = kbd ? kbd->cond.modifiers.raw : 0;
  for (int i = 0; i < 8; i++)
    if ((m ^ mods) >> i & 1)
      Key(SDLK_HID(0xe0 + i), m >> i & 1);
  mods = m;
}

void Mouse() {
  static unsigned was;
  maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_MOUSE);
  const mouse_state_t *s = dev ? (const mouse_state_t *)maple_dev_status(dev) : nullptr;
  const int irq = irq_disable();
  const int x = Moved[0], y = Moved[1], z = Moved[2];
  const unsigned b = Clicked | (s ? s->buttons : 0);
  Moved[0] = Moved[1] = Moved[2] = 0;
  Clicked = 0;
  irq_restore(irq);
  if (x || y) {
    padui_SetOn(false);
    Move(x, y);
  }
  // the engine calls the right button 2 and the one in the middle 3
  static const struct { unsigned bit; int n; } map[] = {{MOUSE_LEFTBUTTON, 1}, {MOUSE_RIGHTBUTTON, 2}, {MOUSE_SIDEBUTTON, 3}};
  for (auto &m : map)
    if ((b ^ was) & m.bit)
      Button(m.n, b & m.bit);
  was = b;
  for (int n = abs(z); n > 0; n--) {
    Button(z < 0 ? 4 : 5, true);
    Button(z < 0 ? 4 : 5, false);
  }
}

void Tap(uint32_t k) {
  Key(k, true);
  Key(k, false);
}
void Do(PadDo d, bool down, uint32_t arrow) {
  static bool clicked; // the button is down
  if (d == PADDO_CLICK && down)
    Button(1, clicked = true);
  else if (!down && clicked)
    Button(1, clicked = false);
  else if (down && d != PADDO_NOTHING)
    Tap(d == PADDO_KEYS ? arrow : d == PADDO_ENTER ? SDLK_RETURN : SDLK_SPACE);
}

// Where there is a cursor, the D-pad takes it from one control to the next
// (padui.h) and the stick moves it freely.
bool Menu;
void PadInMenu() {
  static const struct { unsigned bit; uint32_t key; } keys[] = {
      {CONT_B, SDLK_ESCAPE}, {CONT_Y, SDLK_TAB}, {CONT_X, SDLK_SPACE}};
  static const struct { unsigned bit; int dx, dy; uint32_t key; } dirs[] = {
      {CONT_DPAD_UP, 0, -1, SDLK_UP}, {CONT_DPAD_DOWN, 0, 1, SDLK_DOWN},
      {CONT_DPAD_LEFT, -1, 0, SDLK_LEFT}, {CONT_DPAD_RIGHT, 1, 0, SDLK_RIGHT}};
  static unsigned was;
  static bool escape;
  static uint32_t start;
  static int64_t last;
  const int64_t now = port_TimeUS();
  const float t = last && now - last < 200000 ? (now - last) / 1000000.0f : 0;
  last = now;
  const cont_state_t *s = Pad();
  const unsigned b = s ? s->buttons : 0;
  const bool map = padui_Flies();
  Menu = (ui_IsCursorVisible() || padui_InComputer()) && !map; // the briefing before a mission hides the cursor from the engine
  static bool first = true;
  if (s && first)
    padui_SetOn(true), first = false;
  // a button that was pressed in the flight counts only when it is pressed again
  static unsigned held;
  static bool wasMenu, stickHeld; // so does the stick
  if (Menu != wasMenu) {
    held = b;
    stickHeld = true;
    wasMenu = Menu;
  }
  held &= b;
  const unsigned use = Menu ? b & ~held : 0;
  for (auto &k : keys)
    if ((use ^ was) & k.bit && (k.bit == CONT_B || padui_InComputer())) // Tab would move the choice away from the frame
      Key(k.key, use & k.bit);
  if (Menu && !attract_On)
    padui_Frame();
  static int64_t again;
  for (auto &d : dirs)
    if (use & d.bit && (!(was & d.bit) || now > again)) {
      again = now + (was & d.bit ? 110000 : 400000);
      Do(padui_Move(d.dx, d.dy), true, d.key), Do(PADDO_NOTHING, false, 0);
      break;
    }
  for (unsigned bit : {CONT_A, CONT_START})
    if ((use ^ was) & bit)
      Do(use & bit ? padui_Press(bit == CONT_START) : PADDO_NOTHING, use & bit, 0);
  // the automap: A shows the terrain, Y goes back to the ship, X levels the view, B leaves
  static const struct { unsigned bit; uint32_t key; } maps[] = {
      {CONT_A, SDLK_F1}, {CONT_Y, SDLK_HID(0x3b)}, {CONT_X, SDLK_HID(0x3c)}, {CONT_B, SDLK_ESCAPE}};
  static unsigned mapWas;
  const unsigned mapUse = map ? b & ~held : 0;
  for (auto &k : maps)
    if ((mapUse ^ mapWas) & k.bit)
      Key(k.key, mapUse & k.bit);
  mapWas = mapUse;
  was = use;
  if (Menu && s) {
    static float rx, ry;
    float x = Stick(s->joyx) / 32767.0f, y = Stick(s->joyy) / 32767.0f;
    stickHeld &= fabsf(x) + fabsf(y) > 0.1f;
    if (stickHeld)
      x = y = 0;
    rx += (x + 2 * x * fabsf(x)) * 180 * t;
    ry += (y + 2 * y * fabsf(y)) * 180 * t;
    const int ix = (int)rx, iy = (int)ry;
    if (ix || iy) {
      padui_SetOn(false);
      Move(ix, iy);
    }
    rx -= ix, ry -= iy;
  }
  // Start opens the menu during the flight, with X held down it saves (F9)
  const bool e = !Menu && (b & ~held & CONT_START);
  if (e != escape) {
    if (e) {
      start = b & CONT_X ? SDLK_HID(0x42) : SDLK_ESCAPE;
      if (!(b & CONT_X))
        padui_Start();
    }
    Key(start, escape = e);
  }
}
} // namespace

void input_Push(const SDL_Event &e) { Push(e); }

bool SDL_PollEvent(SDL_Event *e) {
  static bool started;
  if (!started)
    started = vblank_handler_add(SumMouse, nullptr) != nullptr;
  static bool asked;
  if (Head == Tail && !asked) {
    Keyboard();
    Mouse();
    PadInMenu();
    asked = true;
  }
  if (Head == Tail) {
    asked = false;
    return false;
  }
  *e = Queue[Tail++ % 64];
  return true;
}

extern bool test_ReadJoy(PortJoy *j);
static void ReadJoy(PortJoy *j) {
  if (test_ReadJoy(j))
    return;
  const cont_state_t *s = Pad();
  *j = PortJoy{};
  j->pov = JOYPOV_CENTER;
  j->present = s != nullptr;
  if (Menu || (s && s->buttons & CONT_START))
    j->buttons = 128; // X belongs to something else, it is no flare
  if (!s || Menu)
    return;
  j->x = Stick(s->joyx);
  j->y = Stick(s->joyy);
  j->left = s->ltrig > 20 ? (s->ltrig - 20) * 32767 / 235 : 0;
  j->right = s->rtrig > 20 ? (s->rtrig - 20) * 32767 / 235 : 0;
  static const unsigned order[] = {CONT_A, CONT_B, CONT_X, CONT_Y, CONT_C, CONT_Z, CONT_D};
  for (int i = 0; i < 7; i++)
    if (s->buttons & order[i])
      j->buttons |= 1u << i;
  const bool u = s->buttons & CONT_DPAD_UP, d = s->buttons & CONT_DPAD_DOWN, l = s->buttons & CONT_DPAD_LEFT,
             r = s->buttons & CONT_DPAD_RIGHT;
  if (u) j->pov = JOYPOV_UP;
  if (d) j->pov = JOYPOV_DOWN;
  if (l) j->pov = JOYPOV_LEFT;
  if (r) j->pov = JOYPOV_RIGHT;
}
void port_ReadJoy(PortJoy *j) {
  ReadJoy(j);
  if (attract_On && (j->buttons || j->pov != JOYPOV_CENTER || j->left > 16000 || j->right > 16000 ||
                     abs(j->x) > 16000 || abs(j->y) > 16000)) {
    attract_Touched();
    *j = PortJoy{};
    j->pov = JOYPOV_CENTER;
    j->present = true;
  }
}
