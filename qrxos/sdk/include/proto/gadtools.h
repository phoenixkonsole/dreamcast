/* The calls of gadtools that QRX OS One for Dreamcast has. */
#ifndef PROTO_GADTOOLS_H
#define PROTO_GADTOOLS_H
#include <exec/types.h>
#include <intuition/intuition.h>
#include <libraries/gadtools.h>
#ifdef __cplusplus
extern "C" {
#endif
extern struct Library *GadToolsBase;
struct Gadget *CreateGadgetA(ULONG kind, struct Gadget *previous, struct NewGadget *ng, struct TagItem *tags);
struct Gadget *CreateGadget(ULONG kind, struct Gadget *previous, struct NewGadget *ng, Tag t, ...);
struct Gadget *CreateContext(struct Gadget **list);
void FreeGadgets(struct Gadget *g);
void GT_SetGadgetAttrsA(struct Gadget *g, struct Window *w, struct Requester *r, struct TagItem *tags);
void GT_SetGadgetAttrs(struct Gadget *g, struct Window *w, struct Requester *r, Tag t, ...);
LONG GT_GetGadgetAttrsA(struct Gadget *g, struct Window *w, struct Requester *r, struct TagItem *tags);
LONG GT_GetGadgetAttrs(struct Gadget *g, struct Window *w, struct Requester *r, Tag t, ...);
struct Menu *CreateMenusA(struct NewMenu *nm, struct TagItem *tags);
struct Menu *CreateMenus(struct NewMenu *nm, Tag t, ...);
void FreeMenus(struct Menu *m);
BOOL LayoutMenusA(struct Menu *m, APTR vi, struct TagItem *tags);
BOOL LayoutMenus(struct Menu *m, APTR vi, Tag t, ...);
BOOL LayoutMenuItemsA(struct MenuItem *i, APTR vi, struct TagItem *tags);
struct IntuiMessage *GT_GetIMsg(struct MsgPort *port);
void GT_ReplyIMsg(struct IntuiMessage *m);
struct IntuiMessage *GT_FilterIMsg(struct IntuiMessage *m);
struct IntuiMessage *GT_PostFilterIMsg(struct IntuiMessage *m);
void GT_RefreshWindow(struct Window *w, struct Requester *r);
void GT_BeginRefresh(struct Window *w);
void GT_EndRefresh(struct Window *w, BOOL complete);
void DrawBevelBoxA(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h, struct TagItem *tags);
void DrawBevelBox(struct RastPort *rp, WORD x, WORD y, WORD w, WORD h, Tag t, ...);
APTR GetVisualInfoA(struct Screen *s, struct TagItem *tags);
APTR GetVisualInfo(struct Screen *s, Tag t, ...);
void FreeVisualInfo(APTR vi);
#ifdef __cplusplus
}
#endif
#endif
