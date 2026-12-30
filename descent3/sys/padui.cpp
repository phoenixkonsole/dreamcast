// See padui.h.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "TelCom.h"
#include "TelComEffects.h"
#include "controls.h"
#include "ddio.h"
#include "descent.h"
#include "game.h"
#include "gamefont.h"
#include "gamesequence.h"
#include "grtext.h"
#include "multi.h"
#include "newui.h"
#include "padui.h"
#include "pilot.h"
#include "port.h"
#include "stringtable.h"
#include "ui.h"

extern bool ddio_MouseGetSpace(); // is there a mouse yet?
extern void ddio_MouseSetPos(int x, int y);
extern UIWindow *ui_FocusedWindow();
extern bool TelCom_Shown;
extern int TC_current_screen;

namespace {
bool On, Changed, FromStart;
constexpr int kMouse = 20; // kDefaultMouseScale in UISystem.cpp

struct Spot {
  UIGadget *g;
  PadKind kind;
  PadRect r;
};

int Between(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// How far r is away in a direction; -1: it is not there. A control beside the
// way counts as much farther than one straight ahead.
int Distance(const PadRect &from, const PadRect &r, int dx, int dy) {
  int along, side, mid;
  auto gap = [](int a, int al, int b, int bl) { return std::max({0, b - (a + al), a - (b + bl)}); };
  if (dx) {
    along = dx > 0 ? r.x - (from.x + from.w) : from.x - (r.x + r.w);
    side = gap(from.y, from.h, r.y, r.h), mid = abs(2 * from.y + from.h - 2 * r.y - r.h) / 2;
  } else {
    along = dy > 0 ? r.y - (from.y + from.h) : from.y - (r.y + r.h);
    side = gap(from.x, from.w, r.x, r.w), mid = abs(2 * from.x + from.w - 2 * r.x - r.w) / 2;
  }
  if (along < -4)
    return -1;
  return std::max(along, 0) * 4 + side * 12 + mid;
}
// The next one; from the last one up or down it goes on at the other end.
template <class T> int Next(const T *s, int n, const PadRect &from, int dx, int dy) {
  int best = -1, bestd = 1 << 30;
  for (int i = 0; i < n; i++)
    if (const int d = Distance(from, s[i].r, dx, dy); d >= 0 && d < bestd)
      best = i, bestd = d;
  if (best < 0 && dy) {
    PadRect far = from;
    far.y = dy > 0 ? -2000 : 4000;
    for (int i = 0; i < n; i++)
      if (const int d = Distance(far, s[i].r, 0, dy); d >= 0 && d < bestd)
        best = i, bestd = d;
  }
  return best;
}
bool In(const PadRect &r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
// The tip of the cursor goes to the lower right part, where it hides little.
void CursorTo(const PadRect &r, int x, int y, int scale) {
  ddio_MouseSetPos((x + r.x + r.w - Between(r.w / 5, 2, 12)) * scale, (y + r.y + r.h * 9 / 20) * scale);
}
} // namespace

// Knows the insides of the windows (a friend in ui.h).
struct PadUI {
  static constexpr int kMax = 160;
  static Spot spots[kMax];

  static int List(UIWindow *w) {
    int n = 0;
    for (UIGadget *g = w->m_GadgetHead; g; g = g->m_Next) {
      if (g->IsDisabled() || (g->m_MasterGadget && g->m_MasterGadget->PadOwnArrows()))
        continue;
      for (int i = 0; n < kMax; i++) {
        PadRect r{0, 0, g->W(), g->H()};
        const PadKind k = g->PadSpot(i, &r);
        if (k == PAD_NONE)
          break;
        r.x += g->X(), r.y += g->Y();
        if (r.w > 3 && r.h > 3) // the list of network games has one that is only for a key
          spots[n++] = {g, k, r};
      }
    }
    return n;
  }
  static int UnderCursor(UIWindow *w, int n, int *x, int *y) {
    ddio_MouseGetState(x, y, nullptr, nullptr);
    *x = *x / kMouse - w->X(), *y = *y / kMouse - w->Y();
    for (int i = n - 1; i >= 0; i--)
      if (In(spots[i].r, *x, *y))
        return i;
    return -1;
  }
  static Spot last;
  static void Go(UIWindow *w, const Spot &s) {
    last = s;
    UIGadget *g = s.g->m_MasterGadget ? s.g->m_MasterGadget : s.g;
    CursorTo(s.r, w->X(), w->Y(), kMouse);
    if (g != w->m_GadgetCur)
      w->SetFocusOnGadget(g);
    // lists and text need the arrow keys for themselves
    bool in = false;
    for (UIGadget *p = w->m_GadgetHead; p; p = p->m_Next) {
      in |= (p->GetFlags() & UIF_GROUP_START) != 0;
      if (p == g)
        break;
      if (p->GetFlags() & UIF_GROUP_END)
        in = false;
    }
    w->m_CurGadgetInGroup = in && s.kind == PAD_CLICK;
  }
  static void Frame(UIWindow *w) {
    if (w->m_LockedGadget || w->m_ResetCurGadget)
      return; // later
    const int n = List(w);
    int x, y;
    if (!n || (UnderCursor(w, n, &x, &y) >= 0 && !Changed))
      return;
    int to = 0;
    for (int i = n - 1; i >= 0; i--)
      if (spots[i].g == w->m_GadgetCur)
        to = i;
    for (int i = 0; i < n; i++) // back from another window
      if (spots[i].g == last.g && spots[i].g == w->m_GadgetCur && spots[i].r.x == last.r.x && spots[i].r.y == last.r.y)
        to = i;
    Changed = false;
    Go(w, spots[to]);
  }
  static PadDo Move(UIWindow *w, int dx, int dy) {
    if (w->m_LockedGadget)
      return PADDO_NOTHING;
    const int n = List(w);
    int x, y;
    const int at = UnderCursor(w, n, &x, &y);
    if (!n)
      return PADDO_KEYS;
    if (at >= 0) {
      const Spot &s = spots[at];
      if (s.g->PadKey(dx, dy, false)) {
        if (s.g != w->m_GadgetCur)
          Go(w, s);
        if (s.g->PadKey(dx, dy, true))
          return PADDO_NOTHING;
        w->m_CurGadgetInGroup = false;
        return PADDO_KEYS;
      }
    }
    const int to = Next(spots, n, at >= 0 ? spots[at].r : PadRect{x, y, 1, 1}, dx, dy);
    if (to >= 0)
      Go(w, spots[to]);
    return PADDO_NOTHING;
  }
  static PadDo Press(UIWindow *w, bool start) {
    const int n = List(w);
    int x, y;
    const int at = UnderCursor(w, n, &x, &y);
    if (at < 0)
      return start ? PADDO_ENTER : PADDO_CLICK;
    const Spot &s = spots[at];
    if (s.kind == PAD_ENTER ? On || !s.g->PadOwnArrows() : s.kind == PAD_EDIT && s.g->PadKey(0, 0, false)) {
      if (s.g != w->m_GadgetCur)
        Go(w, s);
      return PADDO_ENTER;
    }
    return PADDO_CLICK;
  }
  static void Draw(UIWindow *w) {
    const int n = List(w);
    int x, y;
    const int at = UnderCursor(w, n, &x, &y);
    if (at < 0)
      return;
    const Spot &s = spots[at];
    const int l = std::max(w->X() + s.r.x - 4, 0), t = std::max(w->Y() + s.r.y - 3, 0);
    const int r = std::min(w->X() + s.r.x + s.r.w + 4, 640), b = std::min(w->Y() + s.r.y + s.r.h + 3, 480);
    const int phase = port_TimeUS() / 2500 % 256, v = phase < 128 ? phase : 255 - phase;
    ui_StartDraw(l, t, r, b);
    ui_DrawBox(GR_RGB(0, 0, 0), 0, 0, r - l, b - t);
    ui_DrawBox(GR_RGB(255, 128 + v, 0), 1, 1, r - l - 1, b - t - 1);
    ui_DrawBox(GR_RGB(255, 128 + v, 0), 2, 2, r - l - 2, b - t - 2);
    ui_EndDraw();
    if (s.kind == PAD_EDIT) {
      const bool writes = s.g->PadKey(0, 0, false);
      UITextItem help(MONITOR9_NEWUI_FONT, writes ? "Up/down: letter   Right: next   Left: delete   A: done" : "A: write",
                      GR_RGB(255, 220, 0));
      const int hx = Between((640 - help.width()) / 2, 0, 639);
      ui_StartDraw(hx - 6, 440, hx + help.width() + 6, 462);
      ui_DrawRect(GR_RGB(0, 0, 0), 0, 0, help.width() + 12, 22);
      help.draw(6, 5);
      ui_EndDraw();
    }
  }
};
Spot PadUI::spots[PadUI::kMax], PadUI::last;

namespace {
// The computer in the ship has its own buttons.
struct TelSpot {
  PadRect r;
};
int TelList(TelSpot *s, int max) {
  int n = 0;
  if (TC_current_screen < 0 || TC_current_screen >= MAX_TELCOM_SCREENS)
    return 0;
  for (int i = Screen_roots[TC_current_screen]; i != -1 && n < max; i = TCEffects[i].next)
    if (TCEffects[i].type == EFX_BUTTON)
      s[n++].r = {TCEffects[i].pos_x + glitch_dx, TCEffects[i].pos_y + glitch_dy, TCEffects[i].w, TCEffects[i].h};
  return n;
}
int TelAt(const TelSpot *s, int n, int *x, int *y) {
  ddio_MouseGetState(x, y, nullptr, nullptr);
  for (int i = 0; i < n; i++)
    if (In(s[i].r, *x, *y))
      return i;
  return -1;
}
// Pages of text: left and right turn them, A goes on.
bool Reading() { return Telcom_system.current_status == TS_MISSION; }
} // namespace

bool padui_On() { return On; }
void padui_SetOn(bool on) { On = on; }
void padui_WindowChanged() { Changed = true; }
bool padui_InComputer() { return TelCom_Shown; }
bool padui_Flies() { return TelCom_Shown && Telcom_system.current_status == TS_MAP; }

void padui_Frame() {
  if (!On || !ddio_MouseGetSpace())
    return;
  if (TelCom_Shown) {
    TelSpot s[32];
    int x, y;
    const int n = Reading() || padui_Flies() ? 0 : TelList(s, 32);
    if (n && TelAt(s, n, &x, &y) < 0)
      CursorTo(s[0].r, 0, 0, 1);
  } else if (UIWindow *w = ui_FocusedWindow()) {
    PadUI::Frame(w);
  }
}

PadDo padui_Move(int dx, int dy) {
  On = true;
  if (TelCom_Shown) {
    if (Reading())
      return PADDO_KEYS;
    TelSpot s[32];
    int x, y;
    const int n = TelList(s, 32), at = TelAt(s, n, &x, &y);
    if (const int to = Next(s, n, at >= 0 ? s[at].r : PadRect{x, y, 1, 1}, dx, dy); to >= 0)
      CursorTo(s[to].r, 0, 0, 1);
    return n ? PADDO_NOTHING : PADDO_KEYS;
  }
  UIWindow *w = ui_FocusedWindow();
  return w ? PadUI::Move(w, dx, dy) : PADDO_KEYS;
}

PadDo padui_Press(bool start) {
  if (TelCom_Shown) {
    if (!Reading())
      return PADDO_CLICK;
    return On || start ? PADDO_SPACE : PADDO_CLICK;
  }
  UIWindow *w = ui_FocusedWindow();
  if (!w)
    return start ? PADDO_ENTER : PADDO_CLICK;
  return start && !On ? PADDO_ENTER : PadUI::Press(w, start);
}

void padui_Draw(UIWindow *w) {
  if (On && ui_IsCursorVisible() && !TelCom_Shown && w == ui_FocusedWindow())
    PadUI::Draw(w);
}

void padui_Start() { FromStart = true; }
void padui_NoStart() { FromStart = false; }
bool padui_TakeStart() {
  const bool r = FromStart;
  FromStart = false;
  return r;
}

void padui_ControllerPage() {
  static const char *const layout[][2] = {
      {"Stick", "Turn"},
      {"D-pad", "Slide left, right, up, down"},
      {"R / L", "Forward / back"},
      {"A / B", "Primary / secondary weapon"},
      {"X", "Flare"},
      {"Y", "Afterburner"},
      {"X + A / X + B", "Next primary / secondary weapon"},
      {"X + Y", "Automap"},
      {"X + left / right", "Roll"},
      {"X + up / down", "Headlight / rear view"},
      {"X + Start", "Quick save"},
      {"Start", "Menu"},
  };
  LoadControlConfig();
  newuiTiledWindow wnd;
  wnd.Create("Controller", 0, 0, 512, 416);
  newuiSheet *sheet = wnd.GetSheet();
  sheet->NewGroup("Default layout", 0, 0);
  for (auto &l : layout)
    sheet->AddText("%s", l[0]);
  sheet->NewGroup(" ", 120, 0);
  for (auto &l : layout)
    sheet->AddText("%s", l[1]);

  tSliderSettings set;
  set.min_val.f = 0, set.max_val.f = JOY_AXIS_SENS_RANGE, set.type = SLIDER_UNITS_FLOAT;
  constexpr int kSteps = 20;
  const int axis[2] = {CT_X_AXIS, CT_Y_AXIS};
  int16_t *sens[2];
  sheet->NewGroup("Sensitivity", 0, 216);
  for (int i = 0; i < 2; i++)
    sens[i] = sheet->AddSlider(i ? "Up / down" : "Left / right", kSteps,
                               CALC_SLIDER_POS_FLOAT(Controller->get_axis_sensitivity(ctAxis, axis[i]), &set, kSteps), &set);

  ct_type type[CTLBINDS_PER_FUNC];
  uint8_t flags[CTLBINDS_PER_FUNC];
  ct_config_data data;
  Controller->get_controller_function(ctfPITCH_DOWNAXIS, type, &data, flags);
  const int stick = type[0] == ctAxis ? 0 : 1;
  sheet->NewGroup("Stick", 230, 216);
  bool *invert = sheet->AddLongCheckBox("Invert up / down", (flags[stick] & CTFNF_INVERT) != 0);
  sheet->NewGroup(nullptr, 300, 316, NEWUI_ALIGN_HORIZ);
  sheet->AddButton(TXT_OK, UID_OK);
  sheet->AddButton(TXT_CANCEL, UID_CANCEL);
  wnd.Open();
  int res;
  do
    res = wnd.DoUI();
  while (res != UID_OK && res != UID_CANCEL && res != NEWUIRES_FORCEQUIT);
  if (res == UID_OK) {
    for (int i = 0; i < 2; i++)
      Controller->set_axis_sensitivity(ctAxis, axis[i], CALC_SLIDER_FLOAT_VALUE(*sens[i], 0.0f, JOY_AXIS_SENS_RANGE, kSteps));
    flags[stick] = *invert ? flags[stick] | CTFNF_INVERT : flags[stick] & ~CTFNF_INVERT;
    Controller->set_controller_function(ctfPITCH_DOWNAXIS, type, data, flags);
    SaveControlConfig();
    PltWriteFile(&Current_pilot);
  }
  wnd.Close();
  wnd.Destroy();
}

int padui_GameMenu() {
  enum { CONTROLLER = 100 };
  const bool multi = (Game_mode & GM_MULTI) != 0;
  const struct { const char *name; int id; bool on; } items[] = {
      {"Continue", UID_CANCEL, true},
      {"Options", GAME_OPTIONS_INTERFACE, true},
      {"Controller", CONTROLLER, true},
      {"Save game", GAME_SAVE_INTERFACE, !multi},
      {"Load game", GAME_LOAD_INTERFACE, !multi},
      {"Briefing and goals", GAME_TELCOM_BRIEFINGS, true},
      {"Automap", GAME_TELCOM_AUTOMAP, true},
      {"Guide-Bot", GAME_BUDDY_INTERFACE, !multi || (Netgame.flags & NF_ALLOWGUIDEBOT)},
      {multi ? "Leave game" : "End mission", GAME_EXIT_CONFIRM, true},
  };
  for (;;) {
    newuiTiledWindow wnd;
    wnd.Create(multi ? "Menu" : "Pause", 0, 0, 256, 224);
    newuiSheet *sheet = wnd.GetSheet();
    sheet->NewGroup(nullptr, 10, 0);
    for (auto &i : items)
      if (i.on)
        sheet->AddLongButton(i.name, i.id == UID_CANCEL ? UID_CANCEL : 0x100 + i.id);
    ddio_MouseQueueFlush();
    wnd.Open();
    const int res = wnd.DoUI();
    wnd.Close();
    wnd.Destroy();
    if (res == UID_CANCEL || res == NEWUIRES_FORCEQUIT)
      return GAME_INTERFACE;
    if (res == 0x100 + CONTROLLER)
      padui_ControllerPage();
    else if (res > 0x100)
      return res - 0x100;
  }
}
