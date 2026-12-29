/* A Linux i386 program without a C library: how fast the x86 interpreter is */
static int sys(int n, int a, int b, int c) { int r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory"); return r; }
static void put(const char *s) { int n = 0; while (s[n]) n++; sys(4, 1, (int)s, n); }
static void num(unsigned v) { char b[12]; int i = 11; b[i] = 0; do b[--i] = '0' + v % 10; while (v /= 10); put(b + i); }
static unsigned ms(void) { int tv[2]; sys(78, (int)tv, 0, 0); return (unsigned)tv[0] * 1000u + (unsigned)tv[1] / 1000u; }
void _start(void)
{
    static unsigned char sieve[8192];
    unsigned t = ms(), i, k, n = 0, x = 1, d;
    for (k = 0; k < 10; k++) {
        for (n = 0, i = 0; i < 8192; i++) sieve[i] = 1;
        for (i = 2; i < 8192; i++) if (sieve[i]) { unsigned j; n++; for (j = i * 2; j < 8192; j += i) sieve[j] = 0; }
    }
    for (i = 0; i < 200000; i++) x = x * 1103515245u + 12345u;      /* 200000 x 4 instructions */
    d = ms() - t;
    put("Linux i386: "); num(n); put(" primes below 8192, check "); num(x); put(", "); num(d); put(" ms\n");
    sys(1, 0, 0, 0);
}
