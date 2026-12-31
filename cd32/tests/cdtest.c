/* A program for the Amiga that uses the CD: plays track 2, prints where it is, and says when the CD has been changed. See cdtest.py */
__asm(".text\n.globl _start\n_start: bra.w go");
typedef unsigned long u32; typedef unsigned short u16; typedef unsigned char u8;
#define SYS (*(void **)4)
#define A6(base) register void *a6 __asm("a6") = (base)
#define CLOB "d1", "a0", "a1", "cc", "memory"
struct IoStd { u8 node[14]; void *port; u16 len; void *dev, *unit; u16 cmd; u8 flags; signed char err; u32 actual, length; void *data; u32 offset; };
static void *dos;
static void *open_lib(const char *n) { register void *d0 __asm("d0") = 0; register const char *a1 __asm("a1") = n; A6(SYS); __asm volatile("jsr -552(%%a6)" : "+r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory"); return d0; }
static void *new_port(void) { register void *d0 __asm("d0"); A6(SYS); __asm volatile("jsr -666(%%a6)" : "=r"(d0) : "r"(a6) : CLOB); return d0; }
static void *new_io(void *p, u32 n) { register u32 d0 __asm("d0") = n; register void *a0 __asm("a0") = p; A6(SYS); __asm volatile("jsr -654(%%a6)" : "+r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory"); return (void *)d0; }
static int open_dev(const char *n, void *io) { register int d0 __asm("d0") = 0; register u32 d1 __asm("d1") = 0; register const char *a0 __asm("a0") = n; register void *a1 __asm("a1") = io; A6(SYS); __asm volatile("jsr -444(%%a6)" : "+r"(d0), "+r"(d1), "+r"(a0), "+r"(a1) : "r"(a6) : "cc", "memory"); return (signed char)d0; }
static int do_io(void *io) { register int d0 __asm("d0"); register void *a1 __asm("a1") = io; A6(SYS); __asm volatile("jsr -456(%%a6)" : "=r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory"); return (signed char)d0; }
static void send_io(void *io) { register void *a1 __asm("a1") = io; A6(SYS); __asm volatile("jsr -462(%%a6)" : "+r"(a1) : "r"(a6) : "d0", "d1", "a0", "cc", "memory"); }
static void print(const char *f, const u32 *v) { register const char *d1 __asm("d1") = f; register const u32 *d2 __asm("d2") = v; A6(dos); __asm volatile("jsr -954(%%a6)" : "+r"(d1) : "r"(d2), "r"(a6) : "d0", "a0", "a1", "cc", "memory"); }
static void delay(int n) { register int d1 __asm("d1") = n; A6(dos); __asm volatile("jsr -198(%%a6)" : "+r"(d1) : "r"(a6) : "d0", "a0", "a1", "cc", "memory"); }
static u32 open_file(const char *n) { register u32 d0 __asm("d0"); register const char *d1 __asm("d1") = n; register int d2 __asm("d2") = 1005; A6(dos); __asm volatile("jsr -30(%%a6)" : "=r"(d0), "+r"(d1) : "r"(d2), "r"(a6) : "a0", "a1", "cc", "memory"); return d0; }
static int read_file(u32 f, void *p, int n) { register int d0 __asm("d0"); register u32 d1 __asm("d1") = f; register void *d2 __asm("d2") = p; register int d3 __asm("d3") = n; A6(dos); __asm volatile("jsr -42(%%a6)" : "=r"(d0), "+r"(d1) : "r"(d2), "r"(d3), "r"(a6) : "a0", "a1", "cc", "memory"); return d0; }
static void close_file(u32 f) { register u32 d1 __asm("d1") = f; A6(dos); __asm volatile("jsr -36(%%a6)" : "+r"(d1) : "r"(a6) : "d0", "a0", "a1", "cc", "memory"); }
#define SAY(f, ...) do { u32 v[] = { __VA_ARGS__ }; print(f, v); } while (0)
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
