/* The few calls of the Amiga's system that the test programs need; no Amiga compiler has to be there. */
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
#define SAY(f, ...) do { u32 v[] = { __VA_ARGS__ }; print(f, v); } while (0)
