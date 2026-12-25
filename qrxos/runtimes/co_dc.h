/* Windows threads on the SH-4: the C stack switch (included by threads.c) */
void qw_co_switch(qctx *from, qctx *to);
__asm__(
    ".text\n.align 2\n.globl _qw_co_switch\n"
    "_qw_co_switch:\n"
    "    mov.l r8,@-r15\n    mov.l r9,@-r15\n    mov.l r10,@-r15\n    mov.l r11,@-r15\n"
    "    mov.l r12,@-r15\n    mov.l r13,@-r15\n    mov.l r14,@-r15\n    sts.l pr,@-r15\n"
    "    sts.l mach,@-r15\n    sts.l macl,@-r15\n    sts.l fpscr,@-r15\n"
    "    fmov.s fr12,@-r15\n    fmov.s fr13,@-r15\n    fmov.s fr14,@-r15\n    fmov.s fr15,@-r15\n"
    "    mov.l r15,@r4\n"
    "    mov.l @r5,r15\n"
    "    fmov.s @r15+,fr15\n    fmov.s @r15+,fr14\n    fmov.s @r15+,fr13\n    fmov.s @r15+,fr12\n"
    "    lds.l @r15+,fpscr\n    lds.l @r15+,macl\n    lds.l @r15+,mach\n"
    "    lds.l @r15+,pr\n    mov.l @r15+,r14\n    mov.l @r15+,r13\n    mov.l @r15+,r12\n"
    "    mov.l @r15+,r11\n    mov.l @r15+,r10\n    mov.l @r15+,r9\n"
    "    rts\n    mov.l @r15+,r8\n");
static void co_prepare(qctx *c, void *stack, size_t size, void (*entry)(void))
{
    uint32_t *sp = (uint32_t *)(((uintptr_t)stack + size - 32u) & ~(uintptr_t)7u) - 15, fpscr;
    __asm__("sts fpscr,%0" : "=r"(fpscr));
    memset(sp, 0, 15 * 4);
    sp[4] = fpscr;
    sp[7] = (uint32_t)(uintptr_t)entry;
    c->sp = sp;
}
