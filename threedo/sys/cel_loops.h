/* The innermost loops of cel.h, for the SH-4 by hand and otherwise in C. All work in groups and return how many groups they did
 * before one that is not simple; the caller does that one pixel by pixel. */
#ifdef __sh__
#define ASM_NAME2(x) #x
#define ASM_NAME1(x) ASM_NAME2(x)
#define ASM_FN(n) ".align 5\n.globl " ASM_NAME1(__USER_LABEL_PREFIX__) #n "\n" ASM_NAME1(__USER_LABEL_PREFIX__) #n ":\n"
int cel_plain4(const uint32_t *e, uint8_t *d, int groups, int step);
void cel_lut4(uint32_t *e, const uint32_t *w, int words, const uint32_t *lut);
void cel_lut8(uint32_t *e, const uint32_t *w, int words, const uint32_t *lut);
struct copy { uint32_t keep, set, high; };                     /* both halves of a word */
int cel_copy4(const uint32_t *s, uint32_t *d, int groups, const struct copy *c);
int cel_copy16(uint32_t *e, const uint32_t *w, int groups, const struct copy *c);
asm(".text\n"
/* four finished pixels to every other half of the frame buffer */
ASM_FN(cel_plain4)
"  mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l 9f,r11\n mov r6,r10\n"
"1: mov.l @r4,r0\n mov.l @(4,r4),r1\n mov.l @(8,r4),r2\n mov.l @(12,r4),r3\n"
"  mov r0,r8\n or r1,r8\n mov r2,r9\n or r3,r9\n or r9,r8\n tst r11,r8\n bf 2f\n"
"  mov.w r0,@r5\n add r7,r5\n mov.w r1,@r5\n add r7,r5\n mov.w r2,@r5\n add r7,r5\n mov.w r3,@r5\n add #16,r4\n dt r6\n bf.s 1b\n add r7,r5\n"
"2: mov r10,r0\n sub r6,r0\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
".align 2\n9: .long 0xC0000000\n"
/* eight pixels of 4 bits */
ASM_FN(cel_lut4)
"1: mov.l @r5+,r1\n mov r1,r0\n shll2 r0\n and #60,r0\n mov.l @(r0,r7),r2\n shlr2 r1\n mov r1,r0\n and #60,r0\n mov.l r2,@(28,r4)\n mov.l @(r0,r7),r3\n"
"  shlr2 r1\n shlr2 r1\n mov r1,r0\n and #60,r0\n mov.l r3,@(24,r4)\n mov.l @(r0,r7),r2\n shlr2 r1\n shlr2 r1\n mov r1,r0\n and #60,r0\n mov.l r2,@(20,r4)\n mov.l @(r0,r7),r3\n"
"  shlr2 r1\n shlr2 r1\n mov r1,r0\n and #60,r0\n mov.l r3,@(16,r4)\n mov.l @(r0,r7),r2\n shlr2 r1\n shlr2 r1\n mov r1,r0\n and #60,r0\n mov.l r2,@(12,r4)\n mov.l @(r0,r7),r3\n"
"  shlr2 r1\n shlr2 r1\n mov r1,r0\n and #60,r0\n mov.l r3,@(8,r4)\n mov.l @(r0,r7),r2\n shlr2 r1\n shlr2 r1\n mov r1,r0\n and #60,r0\n mov.l r2,@(4,r4)\n mov.l @(r0,r7),r3\n"
"  dt r6\n mov.l r3,@r4\n bf.s 1b\n add #32,r4\n rts\n nop\n"
/* four pixels of 8 bits */
ASM_FN(cel_lut8)
"1: mov.l @r5+,r1\n extu.b r1,r0\n shll2 r0\n shlr8 r1\n mov.l @(r0,r7),r2\n extu.b r1,r0\n shll2 r0\n shlr8 r1\n mov.l @(r0,r7),r3\n mov.l r2,@(12,r4)\n"
"  extu.b r1,r0\n shll2 r0\n shlr8 r1\n mov.l @(r0,r7),r2\n extu.b r1,r0\n mov.l r3,@(8,r4)\n shll2 r0\n mov.l @(r0,r7),r3\n mov.l r2,@(4,r4)\n"
"  dt r6\n mov.l r3,@r4\n bf.s 1b\n add #16,r4\n rts\n nop\n"
/* Four words with two pixels each, straight on. Simple: no half is black (bits 1-14), none has a bit of "high". */
ASM_FN(cel_copy4)
"  mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n mov.l r6,@-r15\n"
"  mov.l @r7,r12\n mov.l @(4,r7),r13\n mov.l @(8,r7),r14\n mov.l 8f,r11\n mov r6,r7\n"
"1: mov.l @r4,r0\n mov.l @(4,r4),r1\n mov.l @(8,r4),r2\n mov.l @(12,r4),r3\n"
"  mov r0,r8\n mov r1,r9\n and r11,r8\n and r11,r9\n add r11,r8\n add r11,r9\n mov r0,r10\n and r14,r10\n xor r10,r8\n mov r1,r10\n and r14,r10\n xor r10,r9\n and r9,r8\n"
"  mov r2,r9\n and r11,r9\n add r11,r9\n mov r2,r10\n and r14,r10\n xor r10,r9\n and r9,r8\n mov r3,r9\n and r11,r9\n add r11,r9\n mov r3,r10\n and r14,r10\n xor r10,r9\n mov.l 9f,r10\n and r9,r8\n"
"  and r12,r0\n and r10,r8\n and r12,r1\n cmp/eq r10,r8\n and r12,r2\n bf.s 2f\n and r12,r3\n"
"  or r13,r0\n or r13,r1\n mov.l r0,@r5\n or r13,r2\n mov.l r1,@(4,r5)\n or r13,r3\n mov.l r2,@(8,r5)\n mov r4,r0\n mov.l r3,@(12,r5)\n add #64,r0\n add #16,r4\n pref @r0\n dt r7\n bf.s 1b\n add #16,r5\n"
"2: mov.l @r15+,r0\n sub r7,r0\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
".align 2\n8: .long 0x7FFE7FFE\n9: .long 0x80008000\n"
/* the same for two words, into four ents */
ASM_FN(cel_copy16)
"  mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n mov.l r6,@-r15\n"
"  mov.l @r7,r12\n mov.l @(4,r7),r13\n mov.l @(8,r7),r14\n mov.l 8f,r11\n mov.l 9f,r7\n"
"1: mov.l @r5,r0\n mov.l @(4,r5),r1\n mov r0,r8\n mov r1,r9\n and r11,r8\n and r11,r9\n add r11,r8\n add r11,r9\n mov r0,r10\n and r14,r10\n xor r10,r8\n mov r1,r10\n and r14,r10\n xor r10,r9\n and r9,r8\n"
"  and r7,r8\n and r12,r0\n cmp/eq r7,r8\n and r12,r1\n bf.s 2f\n or r13,r0\n or r13,r1\n extu.w r0,r2\n extu.w r1,r3\n shlr16 r0\n shlr16 r1\n"
"  mov.l r0,@r4\n mov.l r2,@(4,r4)\n add #8,r5\n mov.l r1,@(8,r4)\n dt r6\n mov.l r3,@(12,r4)\n bf.s 1b\n add #16,r4\n"
"2: mov.l @r15+,r0\n sub r6,r0\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
".align 2\n8: .long 0x7FFE7FFE\n9: .long 0x80008000\n");
#else
struct copy { uint32_t keep, set, high; };
static int cel_plain4(const uint32_t *e, uint8_t *d, int groups, int step) {
    int g; for(g = 0; g < groups && !((e[0] | e[1] | e[2] | e[3]) >> 30); g++, e += 4) for(int k = 0; k < 4; k++, d += step) *(uint16_t *)d = e[k];
    return g;
}
static void cel_lut4(uint32_t *e, const uint32_t *w, int words, const uint32_t *lut) { for(; words--; w++) for(int k = 28; k >= 0; k -= 4) *e++ = lut[*w >> k & 15]; }
static void cel_lut8(uint32_t *e, const uint32_t *w, int words, const uint32_t *lut) { for(; words--; w++) for(int k = 24; k >= 0; k -= 8) *e++ = lut[*w >> k & 255]; }
static int cel_simple(uint32_t v, uint32_t high) { return (v & 0x7FFE) && (v & 0x7FFE0000) && !(v & high); }
static int cel_copy4(const uint32_t *s, uint32_t *d, int groups, const struct copy *c) {
    int g, k; for(g = 0; g < groups; g++, s += 4, d += 4) { for(k = 0; k < 4; k++) if(!cel_simple(s[k], c->high)) return g; for(k = 0; k < 4; k++) d[k] = (s[k] & c->keep) | c->set; }
    return g;
}
static int cel_copy16(uint32_t *e, const uint32_t *w, int groups, const struct copy *c) {
    int g, k; for(g = 0; g < groups; g++, w += 2) { if(!cel_simple(w[0], c->high) || !cel_simple(w[1], c->high)) return g; for(k = 0; k < 2; k++) { uint32_t v = (w[k] & c->keep) | c->set; *e++ = v >> 16; *e++ = v & 0xFFFF; } }
    return g;
}
#endif
