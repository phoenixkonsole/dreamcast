/* Test of the memory card, a small program for the PlayStation: says what is in its file, counts it up and writes it.
 * Built and started twice by card.sh. */
typedef unsigned char u8; typedef unsigned int u32;
#define POST (*(volatile u8 *)0x1F802041)
#define CALL(table, n) __asm__ volatile("addiu $sp, $sp, -32; jal 1f; nop; b 2f; nop; 1: li $9, " #n "; li $10, " #table "; jr $10; nop; 2: addiu $sp, $sp, 32" : "=r"(v) , "+r"(a), "+r"(b), "+r"(c) :: "$3", "$7", "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15", "$24", "$25", "$31", "memory")
#define F(name, table, n) static __attribute__((noinline)) int name(int x, int y, int z) { register int v __asm__("$2"); register int a __asm__("$4") = x; register int b __asm__("$5") = y; register int c __asm__("$6") = z; CALL(table, n); return v; }
F(b_open, 0xB0, 0x32) F(b_lseek, 0xB0, 0x33) F(b_read, 0xB0, 0x34) F(b_write, 0xB0, 0x35) F(b_close, 0xB0, 0x36)
F(b_initcard, 0xB0, 0x4A) F(b_startcard, 0xB0, 0x4B) F(b_bu, 0xA0, 0x70)
static void say(const char *s) { while (*s) POST = *s++; }
static void number(int n) { if (n < 0) { POST = '-'; n = -n; } char t[12]; int k = 0; do t[k++] = '0' + n % 10; while (n /= 10); while (k) POST = t[--k]; }
static u8 data[8192];
void __attribute__((section(".start"))) start(void) {
	register int a __asm__("$4") = 1; __asm__ volatile("syscall; nop" : "+r"(a) :: "$2", "memory");          /* no interrupts */
	b_initcard(1, 0, 0); b_startcard(0, 0, 0); b_bu(0, 0, 0);
	*(volatile u32 *)0x1F801074 |= 1; a = 2; __asm__ volatile("syscall; nop" : "+r"(a) :: "$2", "memory");
	for (volatile int i = 0; i < 3000000; i++);
	int f = b_open((int)"bu00:BEDC-00000TEST", 1, 0), n = 0;
	if (f >= 0) { int r = b_read(f, (int)data, 8192); b_close(f, 0, 0); n = data[512]; int bad = 0; for (int i = 513; i < 8192; i++) bad += data[i] != (u8)(i * 7 + n); say("card: read "); number(r); say(", time "); number(n); say(", wrong bytes "); number(bad); say("\n"); }
	else { say("card: no file yet\n"); f = b_open((int)"bu00:BEDC-00000TEST", 0x10200, 0); say("card: new file "); number(f); say("\n"); if (f >= 0) b_close(f, 0, 0); }
	n++; for (int i = 0; i < 8192; i++) data[i] = i * 7 + n; data[512] = n; data[0] = 'S'; data[1] = 'C'; data[2] = 0x11; data[3] = 1; data[4] = 'T'; data[5] = 0;
	f = b_open((int)"bu00:BEDC-00000TEST", 2, 0); int w = f < 0 ? f : b_write(f, (int)data, 8192); if (f >= 0) b_close(f, 0, 0);
	say("card: wrote "); number(w); say("\n"); for (;;);
}
