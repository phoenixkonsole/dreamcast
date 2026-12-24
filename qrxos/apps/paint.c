/* A small paint program on the AROS API: a sample of windows, menus, gadgets and IDCMP messages */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

struct Library *CyberGfxBase;
static const ULONG cols[8] = { 0x0F172A, 0xFFFFFF, 0xEF4444, 0xF59E0B, 0x10B981, 0x3B82F6, 0xD946EF, 0x64748B };
static struct IntuiText t_size[3] = { { 1, 0, JAM1, 2, 1, NULL, (UBYTE *)"Fine", NULL }, { 1, 0, JAM1, 2, 1, NULL, (UBYTE *)"Medium", NULL }, { 1, 0, JAM1, 2, 1, NULL, (UBYTE *)"Broad", NULL } };
static struct IntuiText t_clear = { 1, 0, JAM1, 2, 1, NULL, (UBYTE *)"Clear", NULL }, t_about = { 1, 0, JAM1, 2, 1, NULL, (UBYTE *)"About...", NULL }, t_quit = { 1, 0, JAM1, 2, 1, NULL, (UBYTE *)"Quit", NULL };
#define IT(next, y, text, fl, key) { next, 0, y, 100, 12, ITEMTEXT | ITEMENABLED | HIGHCOMP | (fl), 0, &text, NULL, key, NULL, 0 }
static struct MenuItem quit = IT(NULL, 24, t_quit, COMMSEQ, 'Q'), about = IT(&quit, 12, t_about, 0, 0), clear = IT(&about, 0, t_clear, COMMSEQ, 'N');
static struct MenuItem s3 = IT(NULL, 24, t_size[2], 0, 0), s2 = IT(&s3, 12, t_size[1], 0, 0), s1 = IT(&s2, 0, t_size[0], 0, 0);
static struct Menu size = { NULL, 100, 0, 80, 10, MENUENABLED, (STRPTR)"Brush", &s1, 0, 0, 0, 0 }, project = { &size, 0, 0, 90, 10, MENUENABLED, (STRPTR)"Project", &clear, 0, 0, 0, 0 };

int main(void)
{
    struct Window *w;
    struct IntuiMessage *m;
    static struct EasyStruct es = { sizeof es, 0, (STRPTR)"Paint", (STRPTR)"Paint for QRX OS One\nwritten against the AROS API.\n%ld strokes so far.", (STRPTR)"OK" };
    int i, pen[8], cur = 5, r = 2, down = 0, run = 1, x0 = 0, y0 = 0, bx, by;
    LONG strokes = 0;
    for (i = 0; i < 8; i++) pen[i] = ObtainBestPen(NULL, cols[i] >> 16 << 24, (cols[i] >> 8 & 255) << 24, (cols[i] & 255) << 24, TAG_DONE);
    w = OpenWindowTags(NULL, WA_Title, "Paint", WA_InnerWidth, 380, WA_InnerHeight, 270, WA_Left, 130, WA_Top, 60, WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
                       WA_Activate, TRUE, WA_ReportMouse, TRUE, WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_MENUPICK | IDCMP_VANILLAKEY, TAG_DONE);
    if (!w) { PutStr("Paint: no window\n"); return RETURN_FAIL; }
    SetMenuStrip(w, &project);
    bx = w->BorderLeft; by = w->BorderTop;
again:
    SetAPen(w->RPort, pen[1]); RectFill(w->RPort, bx, by, w->Width - w->BorderRight - 1, w->Height - w->BorderBottom - 1);
    for (i = 0; i < 8; i++) { SetAPen(w->RPort, pen[i]); RectFill(w->RPort, bx + 4, by + 4 + i * 24, bx + 24, by + 24 + i * 24); }
    while (run) {
        WaitPort(w->UserPort);
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            ULONG c = m->Class;
            UWORD code = m->Code;
            int x = m->MouseX, y = m->MouseY;
            ReplyMsg((struct Message *)m);
            if (c == IDCMP_CLOSEWINDOW || (c == IDCMP_VANILLAKEY && code == 27)) run = 0;
            if (c == IDCMP_MENUPICK && code != MENUNULL) {
                if (MENUNUM(code) == 1) r = ITEMNUM(code) * 3 + 1;
                else if (ITEMNUM(code) == 0) goto again;
                else if (ITEMNUM(code) == 1) EasyRequest(w, &es, NULL, strokes);
                else run = 0;
            }
            if (c == IDCMP_MOUSEBUTTONS && code == SELECTUP) down = 0;
            if (c == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                if (x < bx + 28) { if ((y - by - 4) / 24 < 8 && y >= by + 4) cur = (y - by - 4) / 24; }
                else { down = 1; x0 = x; y0 = y; strokes++; }
            }
            if (down && (c == IDCMP_MOUSEMOVE || c == IDCMP_MOUSEBUTTONS)) {
                int n = abs(x - x0) > abs(y - y0) ? abs(x - x0) : abs(y - y0), k;
                SetAPen(w->RPort, pen[cur]);
                for (k = 0; k <= n; k++) {
                    int px = n ? x0 + (x - x0) * k / n : x, py = n ? y0 + (y - y0) * k / n : y;
                    if (px - r > bx + 27 && py - r >= by && px + r < w->Width - w->BorderRight && py + r < w->Height - w->BorderBottom) RectFill(w->RPort, px - r, py - r, px + r, py + r);
                }
                x0 = x; y0 = y;
            }
        }
    }
    ClearMenuStrip(w);
    CloseWindow(w);
    return RETURN_OK;
}
