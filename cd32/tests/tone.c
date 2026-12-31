/* A program for the Amiga that plays two tones with Paula: 440 Hz left, 660 Hz right, quieter in the second half of every 4 s. See cdtest.py */
__asm(".text\n.globl _start\n_start: bra.w go");
#define W(r) (*(volatile unsigned short *)(0xDFF000 + (r)))
#define L(r) (*(volatile unsigned long *)(0xDFF000 + (r)))
static const signed char sine[32] = { 0, 25, 49, 71, 90, 106, 117, 125, 127, 125, 117, 106, 90, 71, 49, 25, 0, -25, -49, -71, -90, -106, -117, -125, -127, -125, -117, -106, -90, -71, -49, -25 };
int go(void)
{
    signed char *chip; int i, n = 0;
    { register void *d0 __asm("d0") = (void *)32; register unsigned long d1 __asm("d1") = 2; register void *a6 __asm("a6") = *(void **)4; __asm volatile("jsr -198(%%a6)" : "+r"(d0), "+r"(d1) : "r"(a6) : "a0", "a1", "cc", "memory"); chip = d0; }
    for (i = 0; i < 32; i++) chip[i] = sine[i];
    L(0xA0) = L(0xB0) = (unsigned long)chip; W(0xA4) = W(0xB4) = 16; W(0xA6) = 252; W(0xB6) = 168; W(0xA8) = W(0xB8) = 64; W(0x96) = 0x8203;
    for (;; n++) { while ((L(4) >> 8 & 0x1FF) != 200) ; while ((L(4) >> 8 & 0x1FF) == 200) ; W(0xA8) = W(0xB8) = n % 200 < 100 ? 64 : 16; }
}
