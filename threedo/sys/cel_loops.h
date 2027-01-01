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
const uint32_t *cel_column(const uint32_t *e, uint8_t *d, int pairs, int s1, int s2, uint32_t *skipped);
asm(".text\n"
/* four finished pixels to every other half of the frame buffer */
ASM_FN(cel_plain4)
"  mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l 9f,r11\n mov r6,r10\n"
"1: mov.l @r4,r0\n mov.l @(4,r4),r1\n mov.l @(8,r4),r2\n mov.l @(12,r4),r3\n"
"  mov r0,r8\n or r1,r8\n mov r2,r9\n or r3,r9\n or r9,r8\n tst r11,r8\n bf 2f\n"
"  mov.w r0,@r5\n add r7,r5\n mov.w r1,@r5\n add r7,r5\n mov.w r2,@r5\n add r7,r5\n mov.w r3,@r5\n add #16,r4\n dt r6\n bf.s 1b\n add r7,r5\n"
"2: mov r10,r0\n sub r6,r0\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
".align 2\n9: .long 0xC0000000\n"
/* A column, two pixels at a time: s1 from the first to the second, s2 to the next pair. Empty ones are counted; stops before a mixed one
 * and returns where. */
ASM_FN(cel_column)
"  mov.l @r15,r0\n mov.l @(4,r15),r1\n mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r1,@-r15\n mov #0,r9\n mov r0,r8\n mov.l 9f,r2\n"
"1: mov.l @r4+,r0\n mov.l @r4+,r1\n mov r0,r3\n or r1,r3\n tst r2,r3\n bf 2f\n mov.w r0,@r5\n add r7,r5\n mov.w r1,@r5\n dt r6\n bf.s 1b\n add r8,r5\n bra 7f\n nop\n"
"2: shll r0\n bf 3f\n bra 4f\n add #1,r9\n3: cmp/pz r0\n bf.s 6f\n shlr r0\n mov.w r0,@r5\n"
"4: shll r1\n bf.s 5f\n add r7,r5\n add #1,r9\n dt r6\n bf.s 1b\n add r8,r5\n bra 7f\n nop\n"
"5: cmp/pz r1\n bf.s 8f\n shlr r1\n mov.w r1,@r5\n dt r6\n bf.s 1b\n add r8,r5\n bra 7f\n nop\n"
"6: add #-4,r4\n8: add #-4,r4\n7: mov.l @r15+,r1\n mov.l @r1,r0\n add r9,r0\n mov.l r0,@r1\n mov.l @r15+,r9\n mov r4,r0\n rts\n mov.l @r15+,r8\n"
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
"  mov.l @r7,r12\n mov.l @(4,r7),r13\n mov.l @(8,r7),r14\n not r14,r14\n mov.l 8f,r11\n mov r6,r7\n"
"1: mov.l @r4,r0\n mov.l @(4,r4),r1\n mov.l @(8,r4),r2\n mov.l @(12,r4),r3\n"
"  mov r0,r8\n mov r1,r9\n and r11,r8\n and r11,r9\n add r11,r8\n add r11,r9\n not r0,r10\n or r14,r10\n and r10,r8\n not r1,r10\n or r14,r10\n and r10,r9\n and r9,r8\n"
"  mov r2,r9\n and r11,r9\n add r11,r9\n not r2,r10\n or r14,r10\n and r10,r9\n and r9,r8\n mov r3,r9\n and r11,r9\n add r11,r9\n not r3,r10\n or r14,r10\n and r10,r9\n mov.l 9f,r10\n and r9,r8\n"
"  and r12,r0\n and r10,r8\n and r12,r1\n cmp/eq r10,r8\n and r12,r2\n bf.s 2f\n and r12,r3\n"
"  or r13,r0\n or r13,r1\n mov.l r0,@r5\n or r13,r2\n mov.l r1,@(4,r5)\n or r13,r3\n mov.l r2,@(8,r5)\n mov r4,r0\n mov.l r3,@(12,r5)\n add #64,r0\n add #16,r4\n pref @r0\n dt r7\n bf.s 1b\n add #16,r5\n"
"2: mov.l @r15+,r0\n sub r7,r0\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
".align 2\n8: .long 0x7FFE7FFE\n9: .long 0x80008000\n"
/* the same for two words, into four ents */
ASM_FN(cel_copy16)
"  mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n mov.l r6,@-r15\n"
"  mov.l @r7,r12\n mov.l @(4,r7),r13\n mov.l @(8,r7),r14\n not r14,r14\n mov.l 8f,r11\n mov.l 9f,r7\n"
"1: mov.l @r5,r0\n mov.l @(4,r5),r1\n mov r0,r8\n mov r1,r9\n and r11,r8\n and r11,r9\n add r11,r8\n add r11,r9\n not r0,r10\n or r14,r10\n and r10,r8\n not r1,r10\n or r14,r10\n and r10,r9\n and r9,r8\n"
"  and r7,r8\n and r12,r0\n cmp/eq r7,r8\n and r12,r1\n bf.s 2f\n or r13,r0\n or r13,r1\n extu.w r0,r2\n extu.w r1,r3\n shlr16 r0\n shlr16 r1\n"
"  mov.l r0,@r4\n mov.l r2,@(4,r4)\n add #8,r5\n mov.l r1,@(8,r4)\n dt r6\n mov.l r3,@(12,r4)\n bf.s 1b\n add #16,r4\n"
"2: mov.l @r15+,r0\n sub r6,r0\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n"
".align 2\n8: .long 0x7FFE7FFE\n9: .long 0x80008000\n");
/* Texels that are quadrangles, all of it on the screen; see any_shape() in cel.h. Goes on until a pixel is not simply drawn (mixed, or of
 * a shape not known yet). */
struct walk { int32_t x, y, x2, y2, hx, hy, hx2, hy2; const uint32_t *e, *end; uint32_t A, D; void *q; uint8_t *to; int32_t wmod; int face; void *shapes; uint32_t drawn; };
void cel_walk(struct walk *w);
asm(".text\n.set SHAPE_SIZE, 68\n"
/* r4 w, r5 A, r6 q, r7 D, r8 x, r9 y, r10 x2, r11 y2, r12 B, r13 C, r14 e */
ASM_FN(cel_walk)
"  mov.l r8,@-r15\n mov.l r9,@-r15\n mov.l r10,@-r15\n mov.l r11,@-r15\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r14,@-r15\n sts.l macl,@-r15\n sts.l mach,@-r15\n"
"  mov.l @r4,r8\n mov.l @(4,r4),r9\n mov.l @(8,r4),r10\n mov.l @(12,r4),r11\n mov.l @(32,r4),r14\n mov.l @(40,r4),r5\n mov.l @(44,r4),r7\n bra 2f\n mov.l @(48,r4),r6\n"
/* the next texel */
".align 5\n1: mov.l @(16,r4),r0\n add #4,r14\n mov.l @(20,r4),r1\n mov r12,r5\n mov.l @(24,r4),r2\n add r0,r8\n mov.l @(28,r4),r3\n add r1,r9\n add r2,r10\n add r3,r11\n mov r13,r7\n"
"2: mov.l @(36,r4),r0\n cmp/hs r0,r14\n bt 9f\n"
/* the corners B and C, x above y */
"  mov.l @(16,r4),r0\n mov.l @(20,r4),r12\n add r8,r0\n mov.l @(24,r4),r1\n add r9,r12\n mov.l @(28,r4),r13\n add r10,r1\n swap.w r0,r0\n add r11,r13\n swap.w r1,r1\n xtrct r0,r12\n mov.l @r14,r0\n xtrct r1,r13\n"
"  shll r0\n bt 1b\n"
/* which shape? */
"  mov r12,r1\n mov.l @r6,r0\n sub r5,r1\n mov r13,r2\n mov r7,r3\n sub r5,r2\n cmp/eq r0,r1\n sub r5,r3\n bf 3f\n mov.l @(4,r6),r0\n cmp/eq r0,r2\n mov.l @(8,r6),r0\n bf 3f\n cmp/eq r0,r3\n bt 4f\n"
"3: mov.l 21f,r0\n mul.l r0,r1\n mov.l 22f,r0\n sts macl,r6\n mul.l r0,r2\n mov.l 23f,r0\n sts macl,r12\n mul.l r0,r3\n xor r12,r6\n sts macl,r12\n mov #-23,r0\n xor r12,r6\n shld r0,r6\n mov #SHAPE_SIZE,r0\n mulu.w r0,r6\n mov #64,r0\n mov.l @(r0,r4),r6\n sts macl,r0\n add r0,r6\n"
"  mov.l @r6,r0\n mov r1,r12\n add r5,r12\n cmp/eq r0,r1\n mov.l @(4,r6),r0\n bf 9f\n cmp/eq r0,r2\n mov.l @(8,r6),r0\n bf 9f\n cmp/eq r0,r3\n bf 9f\n"
"4: mov.b @(12,r6),r0\n tst r0,r0\n bt 1b\n cmp/pz r0\n bf 9f\n mov r0,r3\n mov.l @r14,r0\n shll r0\n cmp/pz r0\n bf 9f\n"
/* does it show the side that is drawn? */
"  mov.l @(60,r4),r0\n tst r0,r0\n bt 5f\n mov.l r12,@-r15\n mov.l r13,@-r15\n mov.l r3,@-r15\n"
"  mov.l @(24,r4),r0\n mov.l @(28,r4),r1\n add r10,r0\n add r11,r1\n sub r8,r0\n sub r9,r1\n shar r0\n shar r1\n"                       /* C - A */
"  mov r10,r2\n mov r11,r3\n mov.l @(16,r4),r12\n sub r8,r2\n mov.l @(20,r4),r13\n sub r9,r3\n sub r12,r2\n sub r13,r3\n shar r2\n shar r3\n"   /* D - B */
"  dmuls.l r1,r2\n sts macl,r12\n sts mach,r13\n dmuls.l r0,r3\n sts macl,r2\n sts mach,r3\n clrt\n subc r2,r12\n mov.l @(60,r4),r0\n subc r3,r13\n shll r13\n movt r1\n mov.l @r15+,r3\n add #1,r1\n mov.l @r15+,r13\n tst r0,r1\n mov.l @r15+,r12\n bf 5f\n bra 1b\n nop\n"
/* its pixels, span by span */
"5: mov.l @r14,r1\n mov.l r6,@-r15\n add #17,r6\n mov.l r7,@-r15\n mov.l r12,@-r15\n mov.l @(56,r4),r12\n extu.w r5,r7\n mov.w 24f,r0\n sub r0,r7\n"
"6: mov.b @r6+,r2\n mov.b @r6+,r0\n add r7,r0\n shlr r0\n bt.s 7f\n mul.l r12,r0\n bra 8f\n mov #2,r0\n7: mov #0,r0\n"
"8: mov.l r3,@-r15\n swap.w r5,r3\n exts.w r3,r3\n add r3,r2\n shll2 r2\n add r2,r0\n sts macl,r2\n add r2,r0\n mov.l @(52,r4),r2\n add r0,r2\n mov.b @r6+,r0\n mov.l r7,@-r15\n extu.b r0,r0\n mov #68,r7\n add r4,r7\n mov.l @r7,r3\n add r0,r3\n mov.l r3,@r7\n mov.l @r15+,r7\n mov.l @r15+,r3\n"
"10: mov.w r1,@r2\n dt r0\n bf.s 10b\n add #4,r2\n dt r3\n bf.s 6b\n add #1,r6\n mov.l @r15+,r12\n mov.l @r15+,r7\n bra 1b\n mov.l @r15+,r6\n"
".align 2\n21: .long 0x9E3779B1\n22: .long 0x85EBCA6B\n23: .long 0xC2B2AE3D\n24: .word 0x4000\n.align 2\n"
"9: mov.l r8,@r4\n mov.l r9,@(4,r4)\n mov.l r10,@(8,r4)\n mov.l r11,@(12,r4)\n mov.l r14,@(32,r4)\n mov.l r5,@(40,r4)\n mov.l r7,@(44,r4)\n mov.l r6,@(48,r4)\n"
"  lds.l @r15+,mach\n lds.l @r15+,macl\n mov.l @r15+,r14\n mov.l @r15+,r13\n mov.l @r15+,r12\n mov.l @r15+,r11\n mov.l @r15+,r10\n mov.l @r15+,r9\n rts\n mov.l @r15+,r8\n");
#else
struct copy { uint32_t keep, set, high; };
static int cel_plain4(const uint32_t *e, uint8_t *d, int groups, int step) {
    int g; for(g = 0; g < groups && !((e[0] | e[1] | e[2] | e[3]) >> 30); g++, e += 4) for(int k = 0; k < 4; k++, d += step) *(uint16_t *)d = e[k];
    return g;
}
static const uint32_t *cel_column(const uint32_t *e, uint8_t *d, int pairs, int s1, int s2, uint32_t *skipped) {
    for(; pairs--; d += s2) for(int k = 0; k < 2; k++, e++) { if((int32_t)*e < 0) ++*skipped; else if(*e >> 30) return e; else *(uint16_t *)d = *e; if(!k) d += s1; }
    return e;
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
