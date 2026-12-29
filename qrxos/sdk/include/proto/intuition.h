/* The calls of intuition that QRX OS One for Dreamcast has. */
#ifndef PROTO_INTUITION_H
#define PROTO_INTUITION_H
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef __NOLIBBASE__
extern struct IntuitionBase *IntuitionBase;
#endif
struct Window *OpenWindow(struct NewWindow *nw);
struct Window *OpenWindowTagList(struct NewWindow *nw, struct TagItem *tags);
struct Window *OpenWindowTags(struct NewWindow *nw, Tag t, ...);
void CloseWindow(struct Window *w);
void MoveWindow(struct Window *w, LONG dx, LONG dy);
void SizeWindow(struct Window *w, LONG dx, LONG dy);
void ChangeWindowBox(struct Window *w, LONG x, LONG y, LONG width, LONG height);
BOOL WindowLimits(struct Window *w, WORD minw, WORD minh, UWORD maxw, UWORD maxh);
void SetWindowTitles(struct Window *w, CONST_STRPTR title, CONST_STRPTR screen);
void WindowToFront(struct Window *w);
void WindowToBack(struct Window *w);
void ActivateWindow(struct Window *w);
BOOL ModifyIDCMP(struct Window *w, ULONG flags);
void RefreshWindowFrame(struct Window *w);
void BeginRefresh(struct Window *w);
void EndRefresh(struct Window *w, BOOL complete);
void DrawBorder(struct RastPort *rp, struct Border *b, LONG x, LONG y);
void DrawImage(struct RastPort *rp, struct Image *i, LONG x, LONG y);
void PrintIText(struct RastPort *rp, struct IntuiText *t, LONG x, LONG y);
LONG IntuiTextLength(struct IntuiText *t);
UWORD AddGadget(struct Window *w, struct Gadget *g, ULONG pos);
UWORD AddGList(struct Window *w, struct Gadget *g, ULONG pos, LONG n, struct Requester *r);
UWORD RemoveGadget(struct Window *w, struct Gadget *g);
UWORD RemoveGList(struct Window *w, struct Gadget *g, LONG n);
void RefreshGadgets(struct Gadget *g, struct Window *w, struct Requester *r);
void RefreshGList(struct Gadget *g, struct Window *w, struct Requester *r, LONG n);
void OnGadget(struct Gadget *g, struct Window *w, struct Requester *r);
void OffGadget(struct Gadget *g, struct Window *w, struct Requester *r);
BOOL ActivateGadget(struct Gadget *g, struct Window *w, struct Requester *r);
BOOL SetMenuStrip(struct Window *w, struct Menu *m);
void ClearMenuStrip(struct Window *w);
struct MenuItem *ItemAddress(struct Menu *m, UWORD number);
struct Screen *OpenScreen(struct NewScreen *ns);
struct Screen *OpenScreenTagList(struct NewScreen *ns, struct TagItem *tags);
struct Screen *OpenScreenTags(struct NewScreen *ns, Tag t, ...);
BOOL CloseScreen(struct Screen *s);
struct Screen *LockPubScreen(CONST_STRPTR name);
void UnlockPubScreen(CONST_STRPTR name, struct Screen *s);
struct DrawInfo *GetScreenDrawInfo(struct Screen *s);
void FreeScreenDrawInfo(struct Screen *s, struct DrawInfo *d);
void ScreenToFront(struct Screen *s);
void ScreenToBack(struct Screen *s);
void DisplayBeep(struct Screen *s);
LONG EasyRequestArgs(struct Window *w, const struct EasyStruct *es, ULONG *idcmp, APTR args);
LONG EasyRequest(struct Window *w, const struct EasyStruct *es, ULONG *idcmp, ...);
BOOL AutoRequest(struct Window *w, struct IntuiText *body, struct IntuiText *pos, struct IntuiText *neg, ULONG pf, ULONG nf, UWORD width, UWORD height);
void SetWindowPointerA(struct Window *w, struct TagItem *tags);
void SetPointer(struct Window *w, UWORD *p, LONG h, LONG wd, LONG x, LONG y);
void ClearPointer(struct Window *w);
void CurrentTime(ULONG *s, ULONG *us);
BOOL DoubleClick(ULONG s0, ULONG u0, ULONG s1, ULONG u1);
void ReportMouse(BOOL on, struct Window *w);
IPTR LockIBase(IPTR n);
void UnlockIBase(IPTR n);
BOOL ResetMenuStrip(struct Window *w, struct Menu *m);
void OnMenu(struct Window *w, UWORD number);
void OffMenu(struct Window *w, UWORD number);
struct Window *BuildEasyRequestArgs(struct Window *w, const struct EasyStruct *es, ULONG idcmp, APTR args);
LONG SysReqHandler(struct Window *w, ULONG *idcmp, BOOL wait);
void FreeSysRequest(struct Window *w);
struct ScreenBuffer *AllocScreenBuffer(struct Screen *s, struct BitMap *bm, ULONG flags);
void FreeScreenBuffer(struct Screen *s, struct ScreenBuffer *b);
ULONG ChangeScreenBuffer(struct Screen *s, struct ScreenBuffer *b);
struct List *LockPubScreenList(void);
void UnlockPubScreenList(void);
void GetDefaultPubScreen(UBYTE *name);
void SetDefaultPubScreen(CONST_STRPTR name);
UWORD PubScreenStatus(struct Screen *s, UWORD flags);
UWORD SetPubScreenModes(UWORD modes);
void ShowTitle(struct Screen *s, BOOL on);
IPTR GetDrawInfoAttr(struct DrawInfo *d, ULONG attr, IPTR *err);
IPTR WindowAction(struct Window *w, ULONG action, struct TagItem *tags);
void ZipWindow(struct Window *w);
#ifdef __cplusplus
}
#endif
#endif
