/* A program for the Amiga that says what it sees of pad, mouse and keyboard, by lowlevel.library as games do, and keeps a number with
   nonvolatile.library: one more at every start. See cdtest.py */
#include "amiga.h"
static void *nv, *low;
static u32 joy(int port) { register u32 d0 __asm("d0") = port; A6(low); __asm volatile("jsr -30(%%a6)" : "+r"(d0) : "r"(a6) : CLOB); return d0; }
static u32 key(void) { register u32 d0 __asm("d0"); A6(low); __asm volatile("jsr -48(%%a6)" : "=r"(d0) : "r"(a6) : CLOB); return d0; }
static u32 *kept(void) { register u32 *d0 __asm("d0"); register const char *a0 __asm("a0") = "Test", *a1 __asm("a1") = "Number"; register int d1 __asm("d1") = 1; A6(nv); __asm volatile("jsr -30(%%a6)" : "=r"(d0), "+r"(a0), "+r"(a1), "+r"(d1) : "r"(a6) : "cc", "memory"); return d0; }
static u32 keep(u32 *p) { register int d0 __asm("d0") = 1; register const char *a0 __asm("a0") = "Test", *a1 __asm("a1") = "Number"; register u32 *a2 __asm("a2") = p; register int d1 __asm("d1") = 1; A6(nv); __asm volatile("jsr -42(%%a6)" : "+r"(d0), "+r"(a0), "+r"(a1), "+r"(d1) : "r"(a2), "r"(a6) : "cc", "memory"); return d0; }
int go(void)
{
    u32 n[3] = { 0, 0, 0 }, *p, j = 1, k = 1, b = 1, x = 0, y = 0; int first = 1; u16 was = 0;
    dos = open_lib("dos.library"); low = open_lib("lowlevel.library"); nv = open_lib("nonvolatile.library"); SAY("lowlevel %lx, nonvolatile %lx\n", (u32)low, (u32)nv);
    if (!low || !nv) return 20;
    p = kept(); if (p) n[0] = *p; n[0]++; SAY("start number %ld, kept: %ld\n", n[0], keep(n));
    for (;;) {
        u32 a = joy(1), c = key(), m = (*(volatile u8 *)0xBFE001 >> 6 & 1 ? 0 : 1) | (*(volatile u16 *)0xDFF016 & 0x400 ? 0 : 2); u16 d = *(volatile u16 *)0xDFF00A;
        if (!first) { x += (signed char)(d - was); y += (signed char)((d >> 8) - (was >> 8)); } was = d; first = 0;
        if (a != j || c != k || m != b) { SAY("pad %08lx key %08lx mouse %ld at %ld %ld\n", a, c, m, x, y); j = a; k = c; b = m; }
        delay(2);
    }
}
