/* A program for the Amiga that uses the CD: plays track 2, prints where it is, and says when the CD has been changed. See cdtest.py */
#include "amiga.h"
static u32 open_file(const char *n) { register u32 d0 __asm("d0"); register const char *d1 __asm("d1") = n; register int d2 __asm("d2") = 1005; A6(dos); __asm volatile("jsr -30(%%a6)" : "=r"(d0), "+r"(d1) : "r"(d2), "r"(a6) : "a0", "a1", "cc", "memory"); return d0; }
static int read_file(u32 f, void *p, int n) { register int d0 __asm("d0"); register u32 d1 __asm("d1") = f; register void *d2 __asm("d2") = p; register int d3 __asm("d3") = n; A6(dos); __asm volatile("jsr -42(%%a6)" : "=r"(d0), "+r"(d1) : "r"(d2), "r"(d3), "r"(a6) : "a0", "a1", "cc", "memory"); return d0; }
static void close_file(u32 f) { register u32 d1 __asm("d1") = f; A6(dos); __asm volatile("jsr -36(%%a6)" : "+r"(d1) : "r"(a6) : "d0", "a0", "a1", "cc", "memory"); }
static int ask(struct IoStd *io, int cmd, void *data, u32 off, u32 len) { io->cmd = cmd; io->data = data; io->offset = off; io->length = len; io->flags = 0; return do_io(io); }
int go(void)
{
    static u8 q[12]; static u32 toc[400]; static char text[64]; void *port; struct IoStd *io, *play; u32 number = 0; int r;
    dos = open_lib("dos.library"); port = new_port(); io = new_io(port, sizeof *io); play = new_io(new_port(), sizeof *play);
    r = open_dev("cd.device", io); SAY("cd.device: %ld\n", r); if (r) return 20;
    open_dev("cd.device", play);
    for (int n = 0; n < 100; n++) {
        ask(io, 13, 0, 0, 0);                                           /* CD_CHANGENUM */
        if (!n || io->actual != number) {
            number = io->actual; r = ask(io, 14, 0, 0, 0); SAY("change %ld, no disc %ld\n", number, io->actual);
            if (!io->actual) {
                r = ask(io, 35, toc, 0, 100); SAY("contents: %ld, tracks %ld to %ld, end %ld\n", r, ((u8 *)toc)[0], ((u8 *)toc)[1], *(u32 *)((u8 *)toc + 2));
                delay(100); u32 f = open_file("CD0:name"); if (f) { int k = read_file(f, text, 60); text[k > 0 ? k : 0] = 0; close_file(f); } SAY(f ? "CD0:name is %s" : "CD0:name is missing\n", (u32)text);
                play->cmd = 37; play->offset = 2; play->length = 1; play->data = 0; play->flags = 0; send_io(play);
            }
        }
        r = ask(io, 43, q, 0, sizeof q); SAY("position: %ld, flags %02lx track %ld, in it %ld, on the disc %ld\n", r, io->flags, q[1], *(u32 *)(q + 4), *(u32 *)(q + 8));
        delay(50);
    }
    return 0;
}
