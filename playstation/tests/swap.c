/* Test of the disc change, a small program for the PlayStation: it reads the name of the disc, plays its second track if it has one, waits until the lid
 * was open and reads it again. What it finds is said through the port that shows the start of a BIOS (0x1F802041);
 * the screen is green for the first disc and blue for the next one. Built and started by swap.sh. */
typedef unsigned char u8; typedef unsigned int u32;
#define B(a) (*(volatile u8 *)(0x1F800000 + (a)))
#define GP0 (*(volatile u32 *)0x1F801810)
#define GP1 (*(volatile u32 *)0x1F801814)
static u8 answer[16], sector[2048];
static void say(const char *s) { while (*s) B(0x2041) = *s++; }
static void hex(u32 n) { for (int i = 4; i >= 0; i -= 4) B(0x2041) = "0123456789ABCDEF"[n >> i & 15]; }
static int event(void) {
	for (u32 n = 0; n < 4000000; n++) {
		B(0x1800) = 1; int i = B(0x1803) & 7; if (!i) continue;
		int k = 0; while (B(0x1800) & 0x20) { u8 v = B(0x1801); if (k < 16) answer[k++] = v; }
		if (i != 1) { B(0x1800) = 1; B(0x1803) = 7; }
		return i;
	}
	return 0;
}
static void done(void) { B(0x1800) = 1; B(0x1803) = 7; }
static int order(u8 cmd, int n, u8 a, u8 b, u8 c) {
	/* the opened lid is said without a question; that must not be taken for the answer */
	while (B(0x1800) & 0x80); for (;;) { B(0x1800) = 1; if (!(B(0x1803) & 7)) break; event(); done(); for (volatile int i = 0; i < 500; i++); }
	B(0x1800) = 0; if (n > 0) B(0x1802) = a; if (n > 1) B(0x1802) = b; if (n > 2) B(0x1802) = c;
	B(0x1801) = cmd; int i = event(); done(); return i;
}
static int name(void) {                       /* sector 16: 00:02:16 */
	if (order(0x0E, 1, 0x80, 0, 0) != 3 || order(2, 3, 0, 2, 0x16) != 3 || order(6, 0, 0, 0, 0) != 3) return 0;
	if (event() != 1) return 0;
	B(0x1800) = 0; B(0x1803) = 0x80; while (!(B(0x1800) & 0x40)); for (int i = 0; i < 2048; i++) sector[i] = B(0x1802); B(0x1803) = 0; done();
	if (order(9, 0, 0, 0, 0) != 3) return 0;
	event(); sector[72] = 0; for (int i = 71; i > 40 && sector[i] == ' '; i--) sector[i] = 0; return 1;
}
static void colour(u32 c) { while (!(GP1 & 1 << 28)); GP0 = 0x02000000 | c; GP0 = 0; GP0 = 240 << 16 | 320; }
void __attribute__((section(".start"))) start(void) {
	__asm__ volatile("mtc0 $0, $12; nop; nop");
	GP1 = 0; GP1 = 0x08000001; GP1 = 0x06C60260; GP1 = 0x07040010; GP1 = 0x05000000; GP1 = 0x03000000; colour(0x404040);
	*(volatile u32 *)0x1F801D80 = 0x3FFF3FFF; *(volatile u32 *)0x1F801DB0 = 0x7FFF7FFF; *(volatile unsigned short *)0x1F801DAA = 0xC001;    /* the SPU lets the music through */
	order(1, 0, 0, 0, 0); say("begins, state "); hex(answer[0]); say("\n"); order(0x0A, 0, 0, 0, 0); event();
	for (int n = 0;; n++) {
		int tries = 0; while (!name() && ++tries < 50) for (volatile int i = 0; i < 200000; i++);
		say(tries < 50 ? "reads \"" : "FAILS \""); say((char *)sector + 40); say("\"\n"); colour(n & 1 ? 0xC04000 : 0x00A000);
		/* a disc with music: its second track */
		if (order(0x13, 0, 0, 0, 0) == 3 && answer[2] > 1) { order(0x0E, 1, 1, 0, 0); order(0x0C, 0, 0, 0, 0); int r = order(3, 1, 2, 0, 0); say("plays track 2, answer "); hex(r); say("\n"); }
		do { for (volatile int i = 0; i < 20000; i++); order(1, 0, 0, 0, 0); } while (!(answer[0] & 0x10));
		say("lid open, state "); hex(answer[0]); say("\n");
		int k = 0; do { for (volatile int i = 0; i < 20000; i++); order(1, 0, 0, 0, 0); k++; } while (answer[0] & 0x10);
		say("lid closed, state "); hex(answer[0]); say("\n"); order(0x0A, 0, 0, 0, 0); event();
	}
}
