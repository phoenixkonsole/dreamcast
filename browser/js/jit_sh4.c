/*
 * Translator of QuickJS bytecode to SH-4 code, included by quickjs.c.
 *
 * A function that has run often is watched for a few rounds (js_jit_look):
 * which instructions run, on which types. Then only what ran is translated,
 * for the types seen. Anything else leaves to the interpreter, which goes on
 * at that instruction and returns to the code at the next jump target. After
 * some such misses the function is translated anew with what was learnt.
 *
 * Operands stay in registers or are only noted ("local 3") as long as
 * possible; locals are always written to memory at once, so leaving needs only
 * the operand stack to be stored.
 *
 * R14 locals, R11 arguments, R12 operand stack, R13 js_jit_state, R10 the
 * addend of doubles in a JSValue; R4-R9 and DR2-DR10 are given out, R0-R3 and
 * DR0 are for the moment. FPSCR is set to double precision, C gets its own.
 *
 * (c) 2026 Pascal Papara, MIT licence (as QuickJS).
 */
#ifdef __DREAMCAST__
#include <arch/cache.h>
#include <malloc.h>
#else
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#pragma push_macro("malloc")
#pragma push_macro("realloc")
#pragma push_macro("free")
#undef malloc
#undef realloc
#undef free

typedef struct js_jit_ic {
    JSShape *shape;             /* 0: owned, so nobody changes it in place */
    uint32_t off;               /* 4: of the value in JSObject.prop */
    JSObject *holder;           /* 8: the prototype that has it, NULL: the object itself */
    JSShape *hshape;            /* 12: its shape, owned */
    JSShape *pshape;            /* 16: of the object if the prototype has it, owned */
    JSAtom atom;
} js_jit_ic;

#define JIT_MEMORY (768 * 1024) /* at most for all code */
#define JIT_BUILDS 12           /* of one function */
#define JIT_MISSES 3            /* before a new build */

int js_jit_on = 1;
int js_jit_stat[4];             /* builds, bytes, misses, failures */
static js_jit_code *jit_codes;
static size_t jit_memory;

/* ---- the way in and out, and routines for the code ---- */

int js_jit_enter(js_jit_state *st, void *code);
extern char js_jit_leave[], js_jit_call[], js_jit_drop[], js_jit_gone[], js_jit_d2i[];
void js_jit_free_ref(JSContext *ctx, void *p, int tag);
uint32_t js_jit_d2i_c(uint32_t hi, uint32_t lo);

#ifdef __DREAMCAST__
#define SYM "_"
#else
#define SYM ""
#endif
__asm__(
"   .text\n   .align 5\n"
"   .global " SYM "js_jit_enter, " SYM "js_jit_leave, " SYM "js_jit_call, " SYM "js_jit_drop, "
            SYM "js_jit_gone, " SYM "js_jit_d2i\n"
SYM "js_jit_enter:\n"
"   mov.l r8,@-r15\n   mov.l r9,@-r15\n   mov.l r10,@-r15\n   mov.l r11,@-r15\n"
"   mov.l r12,@-r15\n  mov.l r13,@-r15\n  mov.l r14,@-r15\n   sts.l pr,@-r15\n"
"   mov r4,r13\n"
"   mov.l @(4,r13),r14\n   mov.l @(8,r13),r12\n   mov.l @(12,r13),r11\n"
"   sts fpscr,r0\n   mov.l r0,@(40,r13)\n"
"   mov.l 1f,r1\n    or r1,r0\n"
"   mov.l 2f,r10\n   mov.l r0,@(44,r13)\n"
"   jmp @r5\n        lds r0,fpscr\n"
SYM "js_jit_leave:\n"
"   mov.l @(40,r13),r1\n   lds r1,fpscr\n"
"   lds.l @r15+,pr\n   mov.l @r15+,r14\n   mov.l @r15+,r13\n   mov.l @r15+,r12\n"
"   mov.l @r15+,r11\n  mov.l @r15+,r10\n   mov.l @r15+,r9\n"
"   rts\n   mov.l @r15+,r8\n"
"   .align 2\n1: .long 0x80000\n2: .long 0x7ff8000a\n"
/* r0(r13, r5, r6), R7 the place in the bytecode; T: went well */
"   .align 5\n"
SYM "js_jit_call:\n"
"   mov.l @(52,r13),r1\n   sts.l pr,@-r15\n"
"   mov.l @(40,r13),r2\n   mov.l r7,@(28,r1)\n"
"   lds r2,fpscr\n   jsr @r0\n   mov r13,r4\n"
"   mov.l @(44,r13),r2\n   lds.l @r15+,pr\n   lds r2,fpscr\n   rts\n   tst r0,r0\n"
/* gives back the reference R2 with the tag R1 < 0; all but R0-R2 stay */
"   .align 5\n"
SYM "js_jit_drop:\n"
"   mov.l @r2,r0\n   dt r0\n   bt/s " SYM "js_jit_gone\n   mov.l r0,@r2\n   rts\n   nop\n"
SYM "js_jit_gone:\n"
"   sts.l pr,@-r15\n   mov.l r3,@-r15\n   mov.l r4,@-r15\n   mov.l r5,@-r15\n"
"   mov.l r6,@-r15\n   mov.l r7,@-r15\n"
"   fmov.s fr2,@-r15\n   fmov.s fr3,@-r15\n   fmov.s fr4,@-r15\n   fmov.s fr5,@-r15\n"
"   fmov.s fr6,@-r15\n   fmov.s fr7,@-r15\n   fmov.s fr8,@-r15\n   fmov.s fr9,@-r15\n"
"   fmov.s fr10,@-r15\n  fmov.s fr11,@-r15\n"
"   mov.l @(40,r13),r0\n   mov.l @(0,r13),r4\n   lds r0,fpscr\n"
"   mov.l 3f,r0\n   mov r2,r5\n   jsr @r0\n   mov r1,r6\n"
"   mov.l @(44,r13),r0\n   lds r0,fpscr\n"
"   fmov.s @r15+,fr11\n   fmov.s @r15+,fr10\n   fmov.s @r15+,fr9\n   fmov.s @r15+,fr8\n"
"   fmov.s @r15+,fr7\n   fmov.s @r15+,fr6\n   fmov.s @r15+,fr5\n   fmov.s @r15+,fr4\n"
"   fmov.s @r15+,fr3\n   fmov.s @r15+,fr2\n"
"   mov.l @r15+,r7\n   mov.l @r15+,r6\n   mov.l @r15+,r5\n   mov.l @r15+,r4\n   mov.l @r15+,r3\n"
"   lds.l @r15+,pr\n   rts\n   nop\n"
"   .align 2\n3: .long " SYM "js_jit_free_ref\n"
/* DR0 to int32 as JavaScript does it: R0; all but R0-R3 stay */
"   .align 5\n"
SYM "js_jit_d2i:\n"
"   ftrc dr0,fpul\n   mov.l 4f,r1\n   sts fpul,r0\n   mov #1,r3\n"
"   mov r0,r2\n   xor r1,r2\n   add #1,r2\n   cmp/hi r3,r2\n   bf 5f\n   rts\n   nop\n"
"5: sts.l pr,@-r15\n   mov.l r4,@-r15\n   mov.l r5,@-r15\n   mov.l r6,@-r15\n   mov.l r7,@-r15\n"
"   flds fr0,fpul\n   sts fpul,r4\n   flds fr1,fpul\n   mov.l 6f,r0\n   jsr @r0\n   sts fpul,r5\n"
"   mov.l @r15+,r7\n   mov.l @r15+,r6\n   mov.l @r15+,r5\n   mov.l @r15+,r4\n"
"   lds.l @r15+,pr\n   rts\n   nop\n"
"   .align 2\n4: .long 0x7fffffff\n6: .long " SYM "js_jit_d2i_c\n");
_Static_assert(offsetof(JSStackFrame, cur_pc) == 28, "js_jit_call");
_Static_assert(JS_FLOAT64_TAG_ADDEND == 0x7ff8000a, "js_jit_enter");

void js_jit_free_ref(JSContext *ctx, void *p, int tag)
{
    __JS_FreeValueRT(ctx->rt, JS_MKPTR(tag, p));
}

uint32_t js_jit_d2i_c(uint32_t hi, uint32_t lo)
{
    int e = ((hi >> 20) & 0x7ff) - 1075;
    uint64_t m = (uint64_t)((hi & 0xfffff) | 0x100000) << 32 | lo;
    uint32_t r;

    if (e >= 32 || e <= -53)
        return 0;
    r = e >= 0 ? (uint32_t)m << e : (uint32_t)(m >> -e);
    return (int32_t)hi < 0 ? -r : r;
}

/* ---- what the code calls: h(st, sp, arg), 0 or -1 with an exception; then
        all operands are still on the stack, or undefined ---- */

typedef int js_jit_helper(js_jit_state *st, JSValue *sp, uint32_t arg);

static int jh_fail(JSValue *sp, int n)
{
    while (n > 0)
        sp[-n--] = JS_UNDEFINED;
    return -1;
}

static int jh_add(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    if (JS_IsString(sp[-2]) && JS_IsString(sp[-1])) {
        JSValue v = JS_ConcatString(st->ctx, sp[-2], sp[-1]);
        if (JS_IsException(v))
            return jh_fail(sp, 2);
        sp[-2] = v;
        return 0;
    }
    return js_add_slow(st->ctx, sp);
}

static int jh_add_loc(js_jit_state *st, JSValue *sp, uint32_t idx)
{
    JSContext *ctx = st->ctx;
    JSValue *pv = &st->var_buf[idx], v = sp[-1], ops[2];

    sp[-1] = JS_UNDEFINED;
    if (JS_IsString(*pv) && JS_IsString(v)) {
        if (JS_ConcatStringInPlace(ctx, JS_VALUE_GET_STRING(*pv), v)) {
            JS_FreeValue(ctx, v);
            return 0;
        }
        v = JS_ConcatString(ctx, JS_DupValue(ctx, *pv), v);
        if (JS_IsException(v))
            return -1;
        set_value(ctx, pv, v);
        return 0;
    }
    ops[0] = JS_DupValue(ctx, *pv);
    ops[1] = v;
    if (js_add_slow(ctx, ops + 2))
        return -1;
    set_value(ctx, pv, ops[0]);
    return 0;
}

static int jh_arith(js_jit_state *st, JSValue *sp, uint32_t op) { return js_binary_arith_slow(st->ctx, sp, op); }
static int jh_logic(js_jit_state *st, JSValue *sp, uint32_t op) { return js_binary_logic_slow(st->ctx, sp, op); }
static int jh_shr(js_jit_state *st, JSValue *sp, uint32_t op) { return js_shr_slow(st->ctx, sp); }
static int jh_rel(js_jit_state *st, JSValue *sp, uint32_t op) { return js_relational_slow(st->ctx, sp, op); }
static int jh_eq(js_jit_state *st, JSValue *sp, uint32_t neq) { return js_eq_slow(st->ctx, sp, neq); }
static int jh_seq(js_jit_state *st, JSValue *sp, uint32_t neq) { return js_strict_eq_slow(st->ctx, sp, neq); }
static int jh_unary(js_jit_state *st, JSValue *sp, uint32_t op) { return js_unary_arith_slow(st->ctx, sp, op); }
static int jh_not(js_jit_state *st, JSValue *sp, uint32_t op) { return js_not_slow(st->ctx, sp); }
static int jh_post(js_jit_state *st, JSValue *sp, uint32_t op) { return js_post_inc_slow(st->ctx, sp, op); }
static int jh_in(js_jit_state *st, JSValue *sp, uint32_t op) { return js_operator_in(st->ctx, sp); }
static int jh_instanceof(js_jit_state *st, JSValue *sp, uint32_t op) { return js_operator_instanceof(st->ctx, sp); }
static int jh_delete(js_jit_state *st, JSValue *sp, uint32_t op) { return js_operator_delete(st->ctx, sp); }
static int jh_poll(js_jit_state *st, JSValue *sp, uint32_t op) { st->poll = 5000; return __js_poll_interrupts(st->ctx); }

static int jh_inc_loc(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    JSValue *pv = &st->var_buf[arg >> 8], v = JS_DupValue(st->ctx, *pv);
    if (js_unary_arith_slow(st->ctx, &v + 1, arg & 255))
        return -1;
    set_value(st->ctx, pv, v);
    return 0;
}

static int jh_bool(js_jit_state *st, JSValue *sp, uint32_t not)
{
    int r = JS_ToBoolFree(st->ctx, sp[-1]);
    sp[-1] = JS_NewBool(st->ctx, r ^ not);
    return 0;
}

static int jh_typeof(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    JSAtom a = js_operator_typeof(st->ctx, sp[-1]);
    JS_FreeValue(st->ctx, sp[-1]);
    sp[-1] = arg ? JS_NewBool(st->ctx, a == arg) : JS_AtomToString(st->ctx, a);
    return 0;
}

static void ic_clear(JSRuntime *rt, js_jit_ic *ic)
{
    JSShape *a = ic->shape, *b = ic->hshape, *c = ic->pshape;
    ic->shape = ic->hshape = ic->pshape = NULL;
    ic->holder = NULL;
    if (a)
        js_free_shape(rt, a);
    if (b)
        js_free_shape(rt, b);
    if (c)
        js_free_shape(rt, c);
}

/* finds an ordinary property of P or its prototype and notes where */
static JSProperty *ic_find(js_jit_state *st, js_jit_ic *ic, JSObject *p, int need)
{
    JSObject *h = p;
    JSProperty *pr;
    JSShapeProperty *prs = find_own_property(&pr, p, ic->atom);

    if (prs == NULL) {
        if (need || p->is_exotic || (h = p->shape->proto) == NULL)
            return NULL;
        prs = find_own_property(&pr, h, ic->atom);
        if (prs == NULL)
            return NULL;
    }
    if ((prs->flags & (JS_PROP_TMASK | need)) != need)
        return NULL;
    if (need && (prs->flags & JS_PROP_LENGTH))
        return NULL;
    if (p->shape->is_hashed && h->shape->is_hashed) {
        ic_clear(st->ctx->rt, ic);
        ic->off = (char *)pr - (char *)h->prop;
        if (h == p) {
            ic->shape = js_dup_shape(p->shape);
        } else {
            ic->holder = h;
            ic->pshape = js_dup_shape(p->shape);
            ic->hshape = js_dup_shape(h->shape);
        }
    }
    return pr;
}

static JSValue jh_property(js_jit_state *st, JSValueConst obj, js_jit_ic *ic)
{
    if (JS_VALUE_GET_TAG(obj) == JS_TAG_OBJECT) {
        JSObject *p = JS_VALUE_GET_OBJ(obj);
        JSProperty *pr;
        if (ic->pshape == p->shape && ic->holder->shape == ic->hshape)
            pr = (JSProperty *)((char *)ic->holder->prop + ic->off);
        else
            pr = ic_find(st, ic, p, 0);
        if (pr)
            return JS_DupValue(st->ctx, pr->u.value);
    }
    return JS_GetProperty(st->ctx, obj, ic->atom);
}

static int jh_get_field(js_jit_state *st, JSValue *sp, uint32_t ic)
{
    JSValue v = jh_property(st, sp[-1], (js_jit_ic *)ic);
    if (JS_IsException(v))
        return -1;
    JS_FreeValue(st->ctx, sp[-1]);
    sp[-1] = v;
    return 0;
}

static int jh_get_field2(js_jit_state *st, JSValue *sp, uint32_t ic)
{
    sp[0] = jh_property(st, sp[-1], (js_jit_ic *)ic);
    return JS_IsException(sp[0]) ? -1 : 0;
}

static int jh_put_field(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    js_jit_ic *ic = (js_jit_ic *)arg;
    JSContext *ctx = st->ctx;
    JSValue obj = sp[-2], val = sp[-1];
    int r = 0;

    sp[-2] = sp[-1] = JS_UNDEFINED;
    if (JS_VALUE_GET_TAG(obj) == JS_TAG_OBJECT) {
        JSProperty *pr = ic_find(st, ic, JS_VALUE_GET_OBJ(obj), JS_PROP_WRITABLE);
        if (pr) {
            set_value(ctx, &pr->u.value, val);
            goto done;
        }
    }
    r = JS_SetPropertyInternal(ctx, obj, ic->atom, val, obj, JS_PROP_THROW_STRICT);
done:
    JS_FreeValue(ctx, obj);
    return r < 0 ? -1 : 0;
}

/* ARG: + 1 to throw if there is none */
static int jh_get_var(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    js_jit_ic *ic = (js_jit_ic *)(arg & ~1);
    JSContext *ctx = st->ctx;
    JSObject *g = JS_VALUE_GET_OBJ(ctx->global_obj), *l = JS_VALUE_GET_OBJ(ctx->global_var_obj), *h = l;
    JSProperty *pr;
    JSShapeProperty *prs = find_own_property(&pr, l, ic->atom);

    if (prs == NULL)
        prs = find_own_property(&pr, h = g, ic->atom);
    if (prs && (prs->flags & JS_PROP_TMASK) == JS_PROP_NORMAL && !JS_IsUninitialized(pr->u.value) &&
        l->shape->is_hashed && g->shape->is_hashed) {
        ic_clear(ctx->rt, ic);
        ic->shape = js_dup_shape(g->shape);
        ic->hshape = js_dup_shape(l->shape);
        ic->holder = h;
        ic->off = (char *)pr - (char *)h->prop;
    }
    sp[0] = JS_GetGlobalVar(ctx, ic->atom, arg & 1);
    return JS_IsException(sp[0]) ? -1 : 0;
}

static int jh_get_length(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    JSValue v;
    if (JS_VALUE_GET_TAG(sp[-1]) == JS_TAG_STRING)
        v = JS_NewInt32(st->ctx, JS_VALUE_GET_STRING(sp[-1])->len);
    else
        v = JS_GetProperty(st->ctx, sp[-1], JS_ATOM_length);
    if (JS_IsException(v))
        return -1;
    JS_FreeValue(st->ctx, sp[-1]);
    sp[-1] = v;
    return 0;
}

static int jh_put_var(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    JSValue v = sp[-1];
    sp[-1] = JS_UNDEFINED;
    return JS_SetGlobalVar(st->ctx, get_u32((uint8_t *)arg + 1), v, *(uint8_t *)arg - OP_put_var) < 0 ? -1 : 0;
}

static int jh_get_el(js_jit_state *st, JSValue *sp, uint32_t two)
{
    JSValue i = sp[-1], v;
    sp[-1] = JS_UNDEFINED;
    v = JS_GetPropertyValue(st->ctx, sp[-2], i);
    if (JS_IsException(v))
        return -1;
    if (two) {
        sp[-1] = v;
    } else {
        JS_FreeValue(st->ctx, sp[-2]);
        sp[-2] = v;
    }
    return 0;
}

static int jh_put_el(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    JSValue i = sp[-2], v = sp[-1], o = sp[-3];
    int r;
    jh_fail(sp, 3);
    r = JS_SetPropertyValue(st->ctx, o, i, v, JS_PROP_THROW_STRICT);
    JS_FreeValue(st->ctx, o);
    return r < 0 ? -1 : 0;
}

static JSValue js_string_charCodeAt(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

static inline int js_jit_ready(JSFunctionBytecode *b)
{
    return b->jit && b->jit->code && b->jit->entry[0] && !b->jit->again;
}

/* ARG: number of arguments, times 2, plus 1 for a method */
static int jh_call(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    JSContext *ctx = st->ctx;
    int n = arg >> 1, i;
    JSValue *argv = sp - n, r;

    if (JS_VALUE_GET_TAG(argv[-1]) == JS_TAG_OBJECT) {
        JSObject *p = JS_VALUE_GET_OBJ(argv[-1]);
        if (p->class_id == JS_CLASS_BYTECODE_FUNCTION && js_jit_ready(p->u.func.function_bytecode)) {
            r = js_jit_invoke(ctx, argv[-1], arg & 1 ? argv[-2] : JS_UNDEFINED, JS_UNDEFINED, n, argv, 0);
            goto done;
        }
        if (p->class_id == JS_CLASS_C_FUNCTION) {
            if (p->u.cfunc.c_function.generic == js_string_charCodeAt && n == 1 &&
                JS_VALUE_GET_TAG(argv[0]) == JS_TAG_INT && (arg & 1) &&
                JS_VALUE_GET_TAG(argv[-2]) == JS_TAG_STRING) {
                JSString *s = JS_VALUE_GET_STRING(argv[-2]);
                i = JS_VALUE_GET_INT(argv[0]);
                r = (uint32_t)i < s->len ? JS_NewInt32(ctx, string_get(s, i)) : JS_NAN;
            } else {
                r = js_call_c_function(ctx, argv[-1], arg & 1 ? argv[-2] : JS_UNDEFINED, n, (JSValueConst *)argv, 0);
            }
            goto done;
        }
    }
    r = JS_CallInternal(ctx, argv[-1], arg & 1 ? argv[-2] : JS_UNDEFINED, JS_UNDEFINED, n, argv, 0);
done:
    if (JS_IsException(r))
        return -1;
    for (i = -1 - (int)(arg & 1); i < n; i++)
        JS_FreeValue(ctx, argv[i]);
    argv[-1 - (int)(arg & 1)] = r;
    return 0;
}

static int jh_new(js_jit_state *st, JSValue *sp, uint32_t n)
{
    JSContext *ctx = st->ctx;
    JSValue *argv = sp - n, r;
    int i;

    r = JS_CallConstructorInternal(ctx, argv[-2], argv[-1], n, argv, 0);
    if (JS_IsException(r))
        return -1;
    for (i = -2; i < (int)n; i++)
        JS_FreeValue(ctx, argv[i]);
    argv[-2] = r;
    return 0;
}

static int jh_array(js_jit_state *st, JSValue *sp, uint32_t n)
{
    JSContext *ctx = st->ctx;
    JSValue r = JS_NewArray(ctx), v;
    uint32_t i;

    if (JS_IsException(r))
        return -1;
    for (i = 0; i < n; i++) {
        v = sp[(int)(i - n)];
        sp[(int)(i - n)] = JS_UNDEFINED;
        if (JS_DefinePropertyValue(ctx, r, __JS_AtomFromUInt32(i), v, JS_PROP_C_W_E | JS_PROP_THROW) < 0) {
            JS_FreeValue(ctx, r);
            return -1;
        }
    }
    sp[-(int)n] = r;
    return 0;
}

static int jh_closure(js_jit_state *st, JSValue *sp, uint32_t pv)
{
    sp[0] = js_closure(st->ctx, JS_DupValue(st->ctx, *(JSValue *)pv), st->var_refs, st->sf);
    return JS_IsException(sp[0]) ? -1 : 0;
}

static int jh_object(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    sp[0] = JS_NewObject(st->ctx);
    return JS_IsException(sp[0]) ? -1 : 0;
}

static int jh_define_field(js_jit_state *st, JSValue *sp, uint32_t atom)
{
    JSValue v = sp[-1];
    sp[-1] = JS_UNDEFINED;
    return JS_DefinePropertyValue(st->ctx, sp[-2], atom, v, JS_PROP_C_W_E | JS_PROP_THROW) < 0 ? -1 : 0;
}

static int jh_close_loc(js_jit_state *st, JSValue *sp, uint32_t idx)
{
    close_lexical_var(st->ctx, st->sf, idx);
    return 0;
}

static int jh_for_of_start(js_jit_state *st, JSValue *sp, uint32_t arg)
{
    if (js_for_of_start(st->ctx, sp, FALSE))
        return -1;
    sp[1] = JS_NewCatchOffset(st->ctx, 0);
    return 0;
}

static int jh_for_of_next(js_jit_state *st, JSValue *sp, uint32_t arg) { return js_for_of_next(st->ctx, sp, -3 - (int)arg) ? -1 : 0; }
static int jh_for_in_start(js_jit_state *st, JSValue *sp, uint32_t arg) { return js_for_in_start(st->ctx, sp) ? -1 : 0; }
static int jh_for_in_next(js_jit_state *st, JSValue *sp, uint32_t arg) { return js_for_in_next(st->ctx, sp) ? -1 : 0; }

/* as opcode_info, with the short ones in place */
static const struct jit_opcode { uint8_t size, n_pop, n_push, fmt; } jit_opcode[256] = {
#define FMT(f)
#define DEF(id, size, n_pop, n_push, f) { size, n_pop, n_push, OP_FMT_ ## f },
#define def(id, size, n_pop, n_push, f)
#include "quickjs-opcode.h"
#undef def
#undef DEF
#undef FMT
};

/* ---- what is known while translating ---- */

/* sets of types */
enum { TI = 1, TB = 2, TN = 4, TU = 8, TX = 16, TF = 32, TO = 64, TR = 128, TALL = 255, TREF = TO | TR };

/* js_jit.mode: for numbers and conditions which types were seen, for elements the class */
enum { M_INT = 1, M_FLT = 2, M_OBJ = 4, M_ANY = 8, M_CLASS_ANY = 127, M_SEEN = 128 };

/* where an operand is */
enum { K_MEM, K_IMM, K_KREF, K_FLT, K_LOC, K_REG, K_PAIR, K_FR };

typedef struct jent {
    uint8_t kind, t;
    uint8_t r, r2;              /* K_REG: r; K_PAIR: low, high; K_FR: of the pair */
    int16_t slot;               /* K_MEM */
    int16_t loc;                /* K_LOC */
    uint32_t lo, hi;            /* K_IMM, K_KREF: value and tag; K_FLT: the double */
} jent;

/* ways out of the straight code, their code is at the end */
typedef struct jstub {
    uint8_t slow;
    int8_t what;                /* leaving: JIT_ */
    uint8_t rlo, rhi;           /* slow: registers of the result, 0: none */
    int depth, base;            /* operands; slow: those below BASE stay as they are */
    uint32_t pc;                /* of the bytecode */
    jent *ents;
    js_jit_helper *fn;
    uint32_t arg;
    int res, peek;              /* slow: slot of the result; the last operand stays and is needed */
    int join, at;               /* half words */
    int16_t mirror[16], fmirror[16];
} jstub;

enum { R_LABEL, R_STUB, R_TAIL };
typedef struct jref { int loc, kind, id; uint8_t small; } jref;

typedef struct jgen {
    JSContext *ctx;
    JSFunctionBytecode *b;
    js_jit *j;
    uint16_t *c;
    int n, size;
    int fail, far;
    /* bytecode */
    uint8_t *leader;            /* 1: jump target, 2: entered from the interpreter */
    int16_t *depth;             /* operands before each instruction, -1: never reached */
    int *label;                 /* half word of each leader, -1 */
    uint8_t *captured;
    int nloc;
    uint32_t pc, next;
    /* operands */
    jent *st;
    int sp;
    jent *snap;
    int snap_sp, exit_id;
    uint8_t *ltype;
    int16_t mirror[16], fmirror[16];
    uint8_t use[16], fuse[16];
    int turn;
    /* literals */
    struct { uint32_t v; int loc; } lit[256];
    int nlit;
    /* jumps */
    jref *ref;
    int nref, sref;
    jstub *stub;
    int nstub, sstub;
    int tail[4];
    js_jit_ic *ic;
    int nic, sic;
    jent late[12];              /* registers to be free after the instruction */
    int open;                   /* a short jump forward has no target yet */
    int solo;                   /* arith() is only a part of the instruction */
    int nlate, fixed;           /* FIXED: between slow() and join() */
} jgen;

/* no translation; the line helps to find out why */
#define FAIL(g) ((g)->fail = (g)->fail ? (g)->fail : __LINE__)

static void *jgrow(jgen *g, void *p, int n, int *size, size_t el)
{
    void *q;
    if (n < *size)
        return p;
    q = realloc(p, (*size ? *size * 2 : 64) * el);
    if (q == NULL) {
        FAIL(g);
        return p;
    }
    *size = *size ? *size * 2 : 64;
    return q;
}

static void o(jgen *g, unsigned w)
{
    if (g->n >= 65000)
        FAIL(g);
    g->c = jgrow(g, g->c, g->n, &g->size, 2);
    if (!g->fail)
        g->c[g->n++] = w;
}

#define NM(op, n, m) o(g, (op) | (n) << 8 | (m) << 4)
#define mov(m, n) NM(0x6003, n, m)
#define movi(i, n) o(g, 0xE000 | (n) << 8 | ((i) & 255))
#define addi(i, n) o(g, 0x7000 | (n) << 8 | ((i) & 255))
#define add(m, n) NM(0x300C, n, m)
#define tst(m, n) NM(0x2008, n, m)
#define cmpeqi(i) o(g, 0x8800 | ((i) & 255))
#define ldl(d, m, n) o(g, 0x5000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define stl(m, d, n) o(g, 0x1000 | (n) << 8 | (m) << 4 | (d) >> 2)
#define nop() o(g, 9)
#define F2(op, n, m) o(g, 0xF000 | (n) << 8 | (m) << 4 | (op))
#define lds_fpul(r) o(g, 0x405A | (r) << 8)
#define sts_fpul(r) o(g, 0x005A | (r) << 8)
#define fsts(f) o(g, 0xF00D | (f) << 8)
#define flds(f) o(g, 0xF01D | (f) << 8)
#define ftof(d) o(g, 0xF02D | (d) << 8)
#define ftrc(d) o(g, 0xF03D | (d) << 8)
#define BT 0x8900
#define BF 0x8B00

/* N = N + M or N - M (SUB), T: overflow */
static void addv(jgen *g, int m, int n, int sub)
{
#ifdef __DREAMCAST__
    NM(sub ? 0x300B : 0x300F, n, m);
#else
    if (sub) {                  /* qemu before 9.0 has T wrong */
        mov(n, 3);
        NM(0x200A, 3, m);
        mov(n, 1);
        NM(0x3008, n, m);
        NM(0x200A, 1, n);
        NM(0x2009, 1, 3);
        o(g, 0x4100);           /* shll r1 */
    } else {                    /* and here it writes the result to M */
        mov(m, 3);
        NM(0x300F, n, 3);
        mov(3, n);
    }
#endif
}

static void island(jgen *g, int reachable, int limit);

static int skip(jgen *g, int op)
{
    if (!g->open)               /* rather now than within the jump */
        island(g, 1, g->far ? 30 : 45);
    g->open++;
    o(g, op);
    return g->n - 1;
}     /* a short jump forward */

static void patch(jgen *g, int loc)      /* the jump at LOC goes here */
{
    int d = g->n - loc - 2;
    if (g->fail)
        return;
    if ((g->c[loc] & 0xF000) == 0xA000) {
        if (d > 2047)
            FAIL(g);
        g->c[loc] |= d & 0xFFF;
    } else {
        if (d > 127)
            FAIL(g);
        g->c[loc] |= d & 255;
    }
}

static void here(jgen *g, int loc)
{
    g->open--;
    patch(g, loc);
}

static void lit(jgen *g, int r, uint32_t v)
{
    if ((int32_t)v >= -128 && (int32_t)v < 128) {
        movi(v, r);
        return;
    }
    if (g->nlit >= 256) {
        FAIL(g);
        return;
    }
    g->lit[g->nlit].v = v;
    g->lit[g->nlit++].loc = g->n;
    o(g, 0xD000 | r << 8);
}

static void litd(jgen *g, int fr, uint32_t lo, uint32_t hi)
{
    if (g->nlit >= 255) {
        FAIL(g);
        return;
    }
    g->lit[g->nlit].v = lo;
    g->lit[g->nlit++].loc = g->n;
    g->lit[g->nlit].v = hi;
    g->lit[g->nlit++].loc = -1; /* follows the one before */
    o(g, 0xC700);               /* mova */
    F2(9, fr + 1, 0);
    F2(8, fr, 0);
}

static void pool(jgen *g, int reachable, int limit)
{
    int i, k, over = 0, at;

    if (g->nlit == 0 || g->n - g->lit[0].loc < limit)
        return;
    if (reachable) {
        over = skip(g, 0xA000);
        nop();
    }
    if (g->n & 1)
        nop();
    at = g->n;
    for (i = 0; i < g->nlit && !g->fail; i++) {
        int loc = g->lit[i].loc, pos = -1, d;
        int pair = i + 1 < g->nlit && g->lit[i + 1].loc < 0;
        if (loc < 0)
            continue;
        for (k = at; k + (pair ? 4 : 2) <= g->n; k += 2)
            if (g->c[k] == (uint16_t)g->lit[i].v && g->c[k + 1] == g->lit[i].v >> 16 &&
                (!pair || (g->c[k + 2] == (uint16_t)g->lit[i + 1].v && g->c[k + 3] == g->lit[i + 1].v >> 16))) {
                pos = k;
                break;
            }
        if (pos < 0) {
            pos = g->n;
            o(g, g->lit[i].v);
            o(g, g->lit[i].v >> 16);
            if (pair) {
                o(g, g->lit[i + 1].v);
                o(g, g->lit[i + 1].v >> 16);
            }
        }
        d = (pos - ((loc & ~1) + 2)) / 2;
        if (d > 255)
            FAIL(g);
        if (!g->fail)
            g->c[loc] |= d;
    }
    g->nlit = 0;
    if (over)
        here(g, over);
}

static void add_ref(jgen *g, int loc, int kind, int id, int small)
{
    g->ref = jgrow(g, g->ref, g->nref, &g->sref, sizeof(jref));
    if (g->fail)
        return;
    g->ref[g->nref++] = (jref){ loc, kind, id, small };
}

/* a jump to anywhere; R0 is lost if the code is long */
static void jump(jgen *g, int kind, int id)
{
    if (!g->far) {
        add_ref(g, g->n, kind, id, 0);
        o(g, 0xA000);
        nop();
        return;
    }
    if (g->n & 1)
        nop();
    o(g, 0xD001);               /* mov.l 1f,r0; braf r0; nop; .align; 1: */
    o(g, 0x0023);
    nop();
    nop();
    add_ref(g, g->n, kind, id, 0);
    o(g, 0);
    o(g, 0);
}

/* short jumps get their long ones here before they are too far away */
static void island(jgen *g, int reachable, int limit)
{
    int i, k, over = 0;

    for (i = g->nref - 1, k = -1; i >= 0 && i > g->nref - 200; i--)
        if (g->ref[i].small)
            k = i;
    if (k < 0 || g->n - g->ref[k].loc < limit)
        return;
    if (reachable) {
        g->open++;
        o(g, 0xA000);
        over = g->n - 1;
        nop();
    }
    for (i = k; i < g->nref && !g->fail; i++) {
        if (!g->ref[i].small)
            continue;
        g->ref[i].small = 0;
        for (k = i + 1; k < g->nref; k++)       /* others to the same place */
            if (g->ref[k].small && g->ref[k].kind == g->ref[i].kind && g->ref[k].id == g->ref[i].id) {
                patch(g, g->ref[k].loc);
                g->ref[k].small = 0;
                g->ref[k].kind = -1;
            }
        patch(g, g->ref[i].loc);
        k = g->ref[i].kind;
        g->ref[i].kind = -1;
        jump(g, k, g->ref[i].id);
    }
    if (over)
        here(g, over);
}

/* OP: BT or BF, not to be followed by something that needs R0 */
static void branch(jgen *g, int op, int kind, int id)
{
    island(g, 1, g->open ? 105 : g->far ? 70 : 85);
    if (kind == R_LABEL && g->label[id] >= 0 && g->n + 2 - g->label[id] < 128) {
        o(g, op | ((g->label[id] - g->n - 2) & 255));
        return;
    }
    add_ref(g, g->n, kind, id, 1);
    o(g, op);
}

/* ---- memory: BASE + OFF; R0 may be lost ---- */

static void ld(jgen *g, int base, int off, int r)
{
    if (off <= 60) {
        ldl(off, base, r);
    } else {
        lit(g, 0, off);
        NM(0x000E, r, base);
    }
}

static void sto(jgen *g, int r, int base, int off)
{
    if (off <= 60) {
        stl(r, off, base);
    } else {
        lit(g, 0, off);
        NM(0x0006, base, r);
    }
}

static void ldf(jgen *g, int base, int off, int f)
{
    if (off == 0) {
        F2(8, f, base);
    } else {
        lit(g, 0, off);
        F2(6, f, base);
    }
}

static void ld_dbl(jgen *g, int base, int off, int d)   /* known to be a double; R1 is lost */
{
    ld(g, base, off + 4, 1);
    add(10, 1);
    lds_fpul(1);
    fsts(d);
    ldf(g, base, off, d + 1);
}

static void sto_dbl(jgen *g, int d, int base, int off)
{
    flds(d);
    sts_fpul(1);
    NM(0x3008, 1, 10);
    sto(g, 1, base, off + 4);
    if (off == 0) {
        F2(0xA, base, d + 1);
    } else {
        lit(g, 0, off);
        F2(7, base, d + 1);
    }
}

static int loc_base(jgen *g, int l) { return l < g->b->arg_count ? 11 : 14; }
static int loc_off(jgen *g, int l) { return (l < g->b->arg_count ? l : l - g->b->arg_count) * 8; }

/* T: the tag in H is one of a reference (many doubles have negative ones, too); R is lost */
static void test_ref(jgen *g, int h, int r)
{
    movi(JS_TAG_FIRST, r);
    NM(0x3002, h, r);           /* cmp/hs */
}

/* one more reference to the pointer P, if the tag in H is one of a reference */
static void dup_ref(jgen *g, int p, int h, int t)
{
    int s = 0;
    if (!(t & TREF))
        return;
    if (t != TO) {
        test_ref(g, h, 0);
        s = skip(g, BF);
    }
    NM(0x6002, 0, p);
    addi(1, 0);
    NM(0x2002, p, 0);
    if (s)
        here(g, s);
}

static uint32_t tag_of(int t) { return t == TO ? -1 : t == TB ? 1 : 0; }

/* stores an operand with a reference of its own; R0-R3 are lost */
static void store(jgen *g, const jent *e, int base, int off, int skip_tag)
{
    switch (e->kind) {
    case K_MEM:
        ld(g, 12, e->slot * 8, 2);
        ld(g, 12, e->slot * 8 + 4, 3);
        sto(g, 2, base, off);
        sto(g, 3, base, off + 4);
        break;
    case K_IMM:
    case K_KREF:
        lit(g, 1, e->lo);
        sto(g, 1, base, off);
        if (e->kind == K_KREF) {
            NM(0x6002, 0, 1);
            addi(1, 0);
            NM(0x2002, 1, 0);
        }
        if (!skip_tag) {
            if (e->hi != e->lo)
                lit(g, 1, e->hi);
            sto(g, 1, base, off + 4);
        }
        break;
    case K_FLT:
        lit(g, 1, e->lo);
        sto(g, 1, base, off);
        lit(g, 1, e->hi - 0x7ff8000a);
        sto(g, 1, base, off + 4);
        break;
    case K_LOC:
        ld(g, loc_base(g, e->loc), loc_off(g, e->loc), 2);
        ld(g, loc_base(g, e->loc), loc_off(g, e->loc) + 4, 3);
        sto(g, 2, base, off);
        sto(g, 3, base, off + 4);
        dup_ref(g, 2, 3, e->t);
        break;
    case K_REG:
        sto(g, e->r, base, off);
        if (!skip_tag) {
            movi(tag_of(e->t), 1);
            sto(g, 1, base, off + 4);
        }
        break;
    case K_PAIR:
        sto(g, e->r, base, off);
        sto(g, e->r2, base, off + 4);
        break;
    case K_FR:
        sto_dbl(g, e->r, base, off);
        break;
    }
}

/* ---- registers ---- */

static void release(jgen *g, jent *e)
{
    if (e->kind == K_REG || e->kind == K_PAIR)
        g->use[e->r]--;
    if (e->kind == K_PAIR)
        g->use[e->r2]--;
    if (e->kind == K_FR)
        g->fuse[e->r]--;
}

static void later(jgen *g, int kind, int r)
{
    if (g->nlate < 12)
        g->late[g->nlate++] = (jent){ kind, 0, r };
    else
        FAIL(g);
}

static void spill(jgen *g, int i)
{
    jent *e = &g->st[i];
    if (e->kind == K_MEM)
        return;
    if (!g->open)
        island(g, 1, g->far ? 45 : 60);
    store(g, e, 12, i * 8, 0);
    release(g, e);
    *e = (jent){ K_MEM, e->t, .slot = i };
    if (i < g->snap_sp && g->snap[i].kind != K_MEM) {
        g->snap[i] = *e;
        g->exit_id = -1;
    }
}

static int reg(jgen *g)         /* a free register, in use from now on */
{
    int pass, i, k;
    if (g->fixed)
        FAIL(g);
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < 6; i++) {
            k = 4 + (g->turn + i) % 6;
            if (g->use[k] == 0 && (pass || g->mirror[k] < 0)) {
                g->turn = k - 3;
                g->mirror[k] = -1;
                g->use[k] = 1;
                return k;
            }
        }
    }
    for (i = 0; i < g->sp; i++)
        if (g->st[i].kind == K_REG || g->st[i].kind == K_PAIR) {
            spill(g, i);
            return reg(g);
        }
    FAIL(g);
    return 4;
}

static int freg(jgen *g)
{
    int pass, i, k;
    if (g->fixed)
        FAIL(g);
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < 5; i++) {
            k = 2 + (g->turn + i) % 5 * 2;
            if (g->fuse[k] == 0 && (pass || g->fmirror[k] < 0)) {
                g->turn++;
                g->fmirror[k] = -1;
                g->fuse[k] = 1;
                return k;
            }
        }
    for (i = 0; i < g->sp; i++)
        if (g->st[i].kind == K_FR) {
            spill(g, i);
            return freg(g);
        }
    FAIL(g);
    return 2;
}

static void unmirror(jgen *g, int loc)  /* -1: all */
{
    int i;
    for (i = 0; i < 16; i++) {
        if (loc < 0 || g->mirror[i] == loc)
            g->mirror[i] = -1;
        if (loc < 0 || g->fmirror[i] == loc)
            g->fmirror[i] = -1;
    }
}

static int find_mirror(int16_t *m, int loc)
{
    int i;
    for (i = 0; i < 16; i++)
        if (m[i] == loc)
            return i;
    return -1;
}

/* ---- operands ---- */

static jent pop(jgen *g) { return g->st[--g->sp]; }
static void push(jgen *g, jent e) { g->st[g->sp++] = e; }
static void push_mem(jgen *g, int t) { g->st[g->sp] = (jent){ K_MEM, t, .slot = g->sp }; g->sp++; }
static void push_reg(jgen *g, int r, int t) { push(g, (jent){ K_REG, t, r }); }
static void push_fr(jgen *g, int d) { push(g, (jent){ K_FR, TF, d }); }
static void push_imm(jgen *g, uint32_t v, uint32_t tag)
{
    static const uint8_t ts[] = { TI, TB, TN, TU, TX, TR };
    push(g, (jent){ K_IMM, tag < 6 ? ts[tag] : TR, .lo = v, .hi = tag });
}

static int new_stub(jgen *g)
{
    int i;
    jstub *s;
    g->stub = jgrow(g, g->stub, g->nstub, &g->sstub, sizeof(jstub));
    if (g->fail)
        return 0;
    s = &g->stub[g->nstub];
    memset(s, 0, sizeof(*s));
    s->depth = g->snap_sp;
    s->ents = malloc((g->snap_sp + 1) * sizeof(jent));
    if (s->ents == NULL) {
        FAIL(g);
        return 0;
    }
    for (i = 0; i < g->snap_sp; i++)
        s->ents[i] = g->snap[i];
    s->at = -1;
    return g->nstub++;
}

/* the way out before the instruction, as the types are not the expected ones */
static int guess(jgen *g)
{
    if (g->exit_id < 0) {
        int i = new_stub(g);
        if (g->fail)
            return 0;
        g->stub[i].what = JIT_GUESS;
        g->stub[i].pc = g->pc;
        g->exit_id = i;
    }
    return g->exit_id;
}

static void leave_if(jgen *g, int op) { branch(g, op, R_STUB, guess(g)); }

static int leave_stub(jgen *g, int what, uint32_t pc)
{
    int i = new_stub(g);
    if (!g->fail) {
        g->stub[i].what = what;
        g->stub[i].pc = pc;
    }
    return i;
}

static void set_ltype(jgen *g, int l, int t) { g->ltype[l] = g->captured[l] ? TALL : t; }

/* E as an integer in a register; leaves if it is none */
static int get_int(jgen *g, jent *e)
{
    int r, d;
    switch (e->kind) {
    case K_IMM:
        if (e->t != TI) {
            o(g, 0x0008);       /* clrt */
            leave_if(g, BF);
        }
        r = reg(g);
        lit(g, r, e->lo);
        break;
    case K_KREF:
        o(g, 0x0008);
        leave_if(g, BF);
        r = reg(g);
        break;
    case K_REG:
        if (e->t != TI) {
            o(g, 0x0008);
            leave_if(g, BF);
        }
        return e->r;
    case K_PAIR:
        if (e->t != TI) {
            tst(e->r2, e->r2);
            leave_if(g, BF);
            e->t = TI;
        }
        return e->r;
    case K_FLT:
    case K_FR:
        if (e->kind == K_FLT) {
            d = freg(g);
            litd(g, d, e->lo, e->hi);
            *e = (jent){ K_FR, TF, d };
        }
        r = reg(g);
        ftrc(e->r);
        ftof(0);
        F2(4, 0, e->r);
        leave_if(g, BF);
        sts_fpul(r);            /* float left it there */
        later(g, K_FR, e->r);
        break;
    case K_LOC:
        if (g->ltype[e->loc] != TI) {
            ld(g, loc_base(g, e->loc), loc_off(g, e->loc) + 4, 0);
            tst(0, 0);
            leave_if(g, BF);
            set_ltype(g, e->loc, TI);
        }
        r = find_mirror(g->mirror, e->loc);
        if (r >= 0) {
            g->use[r]++;
            break;
        }
        r = reg(g);
        ld(g, loc_base(g, e->loc), loc_off(g, e->loc), r);
        if (!g->captured[e->loc])
            g->mirror[r] = e->loc;
        break;
    default:
        if (e->t != TI) {
            ld(g, 12, e->slot * 8 + 4, 0);
            tst(0, 0);
            leave_if(g, BF);
        }
        r = reg(g);
        ld(g, 12, e->slot * 8, r);
    }
    *e = (jent){ K_REG, TI, r };
    return r;
}

/* the same, but a small constant goes to R0 */
static int get_int0(jgen *g, jent *e)
{
    if (e->kind == K_IMM && e->t == TI) {
        lit(g, 0, e->lo);
        return 0;
    }
    return get_int(g, e);
}

static int is_int(jgen *g, const jent *e)
{
    return e->kind == K_LOC ? g->ltype[e->loc] == TI : e->t == TI;
}

static int is_dbl(jgen *g, const jent *e)
{
    return e->kind == K_LOC ? g->ltype[e->loc] == TF : e->t == TF;
}

/* a number, high word in R1, low word at BASE + OFF or in LO */
static void any_dbl(jgen *g, int lo, int base, int off, int d)
{
    int a, z;
    tst(1, 1);
    a = skip(g, BF);
    if (lo)
        lds_fpul(lo);
    else {
        ld(g, base, off, 2);
        lds_fpul(2);
    }
    ftof(d);
    z = skip(g, 0xA000);
    nop();
    here(g, a);
    mov(1, 0);
    addi(-JS_TAG_FIRST, 0);
    movi(JS_TAG_FLOAT64 - JS_TAG_FIRST, 2);
    NM(0x3002, 0, 2);           /* cmp/hs */
    leave_if(g, BF);
    add(10, 1);
    lds_fpul(1);
    fsts(d);
    if (lo) {
        lds_fpul(lo);
        fsts(d + 1);
    } else {
        ldf(g, base, off, d + 1);
    }
    here(g, z);
}

/* E as a double */
static int get_dbl(jgen *g, jent *e)
{
    int d, base, off, t;
    union { double d; uint32_t w[2]; } u;

    switch (e->kind) {
    case K_FR:
        return e->r;
    case K_FLT:
        d = freg(g);
        litd(g, d, e->lo, e->hi);
        break;
    case K_IMM:
        if (e->t != TI) {
            o(g, 0x0008);
            leave_if(g, BF);
        }
        u.d = (int32_t)e->lo;
        d = freg(g);
        litd(g, d, u.w[0], u.w[1]);
        break;
    case K_KREF:
        o(g, 0x0008);
        leave_if(g, BF);
        d = freg(g);
        break;
    case K_REG:
        if (e->t != TI) {
            o(g, 0x0008);
            leave_if(g, BF);
        }
        d = freg(g);
        lds_fpul(e->r);
        ftof(d);
        later(g, K_REG, e->r);
        break;
    case K_PAIR:
        d = freg(g);
        mov(e->r2, 1);
        any_dbl(g, e->r, 0, 0, d);
        later(g, K_REG, e->r);
        later(g, K_REG, e->r2);
        break;
    default:
        if (e->kind == K_LOC) {
            base = loc_base(g, e->loc);
            off = loc_off(g, e->loc);
            t = g->ltype[e->loc];
            d = find_mirror(g->fmirror, e->loc);
            if (d >= 0) {
                g->fuse[d]++;
                break;
            }
            if (t == TI) {
                get_int(g, e);
                return get_dbl(g, e);
            }
        } else {
            base = 12;
            off = e->slot * 8;
            t = e->t;
        }
        d = freg(g);
        if (t == TF) {
            ld_dbl(g, base, off, d);
            if (e->kind == K_LOC && !g->captured[e->loc])
                g->fmirror[d] = e->loc;
        } else {
            ld(g, base, off + 4, 1);
            any_dbl(g, 0, base, off, d);
            if (e->kind == K_LOC && !g->captured[e->loc]) {
                g->ltype[e->loc] &= TI | TF;
                g->fmirror[d] = e->loc;
            }
        }
    }
    *e = (jent){ K_FR, TF, d };
    return d;
}

static void call_routine(jgen *g, void *f)
{
    lit(g, 0, (uint32_t)f);
    o(g, 0x400B);
    nop();
}

/* the registers of later() are free now: no way out follows that would need them */
static void free_late(jgen *g)
{
    int k;
    for (k = 0; k < g->nlate; k++)
        if (g->late[k].kind == K_FR)
            g->fuse[g->late[k].r]--;
        else
            g->use[g->late[k].r]--;
    g->nlate = 0;
}

/* E as an integer or a double, in a register */
static void get_number(jgen *g, jent *e, int mode)
{
    if (is_int(g, e) || (!(mode & M_FLT) && !is_dbl(g, e)))
        get_int(g, e);
    else
        get_dbl(g, e);
}

/* and that as JavaScript makes an int32 of it */
static int to_int32(jgen *g, jent *e)
{
    int r;
    if (e->kind != K_FR)
        return e->r;
    r = reg(g);
    F2(0xC, 0, e->r);
    F2(0xC, 1, e->r + 1);
    call_routine(g, js_jit_d2i);
    mov(0, r);
    g->fuse[e->r]--;
    *e = (jent){ K_REG, TI, r };
    return r;
}

static int get_int32(jgen *g, jent *e, int mode)
{
    get_number(g, e, mode);
    if (e->kind == K_FR) {
        later(g, K_FR, e->r);   /* ways out may follow */
        g->fuse[e->r]++;
    }
    return to_int32(g, e);
}

/* the pointer of an object; *OWN: E has a reference to be given back */
static int get_obj(jgen *g, jent *e, int *own)
{
    int r, base, off, t;
    *own = 0;
    switch (e->kind) {
    case K_REG:
        if (e->t != TO)
            break;
        *own = 1;
        return e->r;
    case K_PAIR:
        if (e->t != TO) {
            mov(e->r2, 0);
            cmpeqi(-1);
            leave_if(g, BF);
            e->t = TO;
        }
        *own = 1;
        return e->r;
    case K_LOC:
    case K_MEM:
        base = e->kind == K_LOC ? loc_base(g, e->loc) : 12;
        off = e->kind == K_LOC ? loc_off(g, e->loc) : e->slot * 8;
        t = e->kind == K_LOC ? g->ltype[e->loc] : e->t;
        if (t != TO) {
            ld(g, base, off + 4, 0);
            cmpeqi(-1);
            leave_if(g, BF);
            if (e->kind == K_LOC)
                set_ltype(g, e->loc, TO);
        }
        if (e->kind == K_LOC && (r = find_mirror(g->mirror, e->loc)) >= 0) {
            g->use[r]++;
        } else {
            r = reg(g);
            ld(g, base, off, r);
            if (e->kind == K_LOC && !g->captured[e->loc])
                g->mirror[r] = e->loc;
        }
        *own = e->kind == K_MEM;
        *e = (jent){ K_REG, TO, r };
        return r;
    }
    o(g, 0x0008);
    leave_if(g, BF);
    r = reg(g);
    if (e->kind == K_FR)
        later(g, K_FR, e->r);
    if (e->kind == K_REG)
        later(g, K_REG, e->r);
    *e = (jent){ K_REG, TO, r };
    return r;
}

/* gives back the reference to the object in R */
static void drop_obj(jgen *g, int r)
{
    int s;
    NM(0x6002, 0, r);
    o(g, 0x4010);               /* dt r0 */
    NM(0x2002, r, 0);
    s = skip(g, BF);
    mov(r, 2);
    movi(-1, 1);
    call_routine(g, js_jit_gone);
    here(g, s);
}

/* gives back R2, tag R1 */
static void drop21(jgen *g, int t)
{
    int s = 0;
    if (!(t & TREF))
        return;
    if (t != TO) {
        test_ref(g, 1, 0);
        s = skip(g, BF);
    }
    call_routine(g, js_jit_drop);
    if (s)
        here(g, s);
}

static void drop_ent(jgen *g, jent *e)
{
    if (e->kind == K_MEM && (e->t & TREF)) {
        ld(g, 12, e->slot * 8 + 4, 1);
        ld(g, 12, e->slot * 8, 2);
        drop21(g, e->t);
    } else if (e->kind == K_PAIR && (e->t & TREF)) {
        mov(e->r2, 1);
        mov(e->r, 2);
        drop21(g, e->t);
    } else if (e->kind == K_REG && e->t == TO) {
        drop_obj(g, e->r);
    }
    release(g, e);
}

/* E in a pair of registers or as a constant or whatever is easy to have twice */
static void to_pair(jgen *g, jent *e)
{
    int a, b;
    if (e->kind != K_MEM)
        return;
    a = reg(g);
    b = reg(g);
    ld(g, 12, e->slot * 8, a);
    ld(g, 12, e->slot * 8 + 4, b);
    *e = (jent){ K_PAIR, e->t, a, b };
}

static void to_pair_at(jgen *g, int i)
{
    jent e = g->st[i];
    to_pair(g, &e);
    g->st[i] = e;
}

/* the registers of E are in use once more */
static void hold(jgen *g, const jent *e)
{
    if (e->kind == K_REG || e->kind == K_PAIR)
        g->use[e->r]++;
    if (e->kind == K_PAIR)
        g->use[e->r2]++;
    if (e->kind == K_FR)
        g->fuse[e->r]++;
}

/* another one like E */
static jent copy(jgen *g, jent *e)
{
    if ((e->kind == K_REG || e->kind == K_PAIR) && (e->t & TREF))
        dup_ref(g, e->r, e->r2, e->t);
    hold(g, e);
    return *e;
}

/* local L is about to change: what refers to it gets its value now */
static void settle(jgen *g, int l)
{
    int i, r;
    for (i = 0; i < g->sp; i++) {
        if (g->st[i].kind != K_LOC || g->st[i].loc != l)
            continue;
        r = g->ltype[l] == TI ? find_mirror(g->mirror, l) : -1;
        if (r >= 0) {
            g->use[r]++;
            g->st[i] = (jent){ K_REG, TI, r };
        } else {
            spill(g, i);
        }
    }
}

static void flush(jgen *g)
{
    int i;
    for (i = 0; i < g->sp; i++)
        spill(g, i);
}

static void put_loc(jgen *g, int l, jent *e)
{
    int base = loc_base(g, l), off = loc_off(g, l), old = g->captured[l] ? TALL : g->ltype[l], r, t = e->t;

    if (e->kind == K_LOC) {
        t = g->ltype[e->loc];
        if (e->loc == l) {
            release(g, e);
            return;
        }
        if (t == TI) {
            get_int(g, e);
        } else if (t == TF) {
            get_dbl(g, e);
        } else {
            jent p = { K_PAIR, t };
            p.r = reg(g);
            p.r2 = reg(g);
            ld(g, loc_base(g, e->loc), loc_off(g, e->loc), p.r);
            ld(g, loc_base(g, e->loc), loc_off(g, e->loc) + 4, p.r2);
            dup_ref(g, p.r, p.r2, t);
            *e = p;
        }
    }
    if (old & TREF) {
        jent p = { K_PAIR, old };
        if (e->kind == K_MEM)
            to_pair(g, e);
        p.r = reg(g);
        p.r2 = reg(g);
        ld(g, base, off, p.r);
        ld(g, base, off + 4, p.r2);
        store(g, e, base, off, 0);
        drop_ent(g, &p);
    } else {
        store(g, e, base, off, (e->kind == K_REG || e->kind == K_IMM) && t == old && (t == TI || t == TB || t == TO));
    }
    unmirror(g, l);
    if (g->captured[l]) {
        g->ltype[l] = TALL;
    } else {
        g->ltype[l] = t;
        if (e->kind == K_REG || (e->kind == K_PAIR && (t == TI || t == TO))) {
            r = e->r;
            if (g->mirror[r] < 0)
                g->mirror[r] = l;
        } else if (e->kind == K_FR && g->fmirror[e->r] < 0) {
            g->fmirror[e->r] = l;
        }
    }
    release(g, e);
}

/* ---- calls ---- */

static void after_call(jgen *g)
{
    int i;
    for (i = 0; i < 16; i++) {
        if (i < 8)
            g->mirror[i] = -1;
        g->fmirror[i] = -1;
    }
    for (i = 0; i < g->nloc; i++)
        if (g->captured[i])
            g->ltype[i] = TALL;
}

static void call_code(jgen *g, js_jit_helper *fn, uint32_t arg, int depth, uint32_t next)
{
    mov(12, 5);
    if (depth * 8 < 128) {
        if (depth)
            addi(depth * 8, 5);
    } else {
        lit(g, 0, depth * 8);
        add(0, 5);
    }
    lit(g, 6, arg);
    lit(g, 7, (uint32_t)g->b->byte_code_buf + next);
    lit(g, 0, (uint32_t)fn);
    lit(g, 1, (uint32_t)js_jit_call);
    o(g, 0x410B);
    nop();
}

/* takes N operands, returns with M on the stack */
static void call(jgen *g, js_jit_helper *fn, uint32_t arg, int n, int m)
{
    int i, x;
    flush(g);
    call_code(g, fn, arg, g->sp, g->next);
    g->snap_sp = g->sp;
    for (i = 0; i < g->sp; i++)
        g->snap[i] = g->st[i];
    x = leave_stub(g, JIT_EXCEPTION, g->next);
    branch(g, BF, R_STUB, x);
    g->exit_id = -1;
    after_call(g);
    g->sp -= n;
    while (m--)
        push_mem(g, TALL);
}

/* a slow way beside the straight one: FN does the whole instruction, N operands;
   to be used before anything is changed */
static int slow(jgen *g, js_jit_helper *fn, uint32_t arg, int n)
{
    int i = new_stub(g);
    if (g->fail)
        return 0;
    g->stub[i].slow = 1;
    g->stub[i].fn = fn;
    g->stub[i].arg = arg;
    g->stub[i].base = g->snap_sp - n;
    g->stub[i].res = g->snap_sp - n;
    g->stub[i].pc = g->next;
    g->fixed = 1;               /* registers stay as they are until join() */
    return i;
}

/* both ways meet, the result is in LO, HI; before it is pushed */
static void join(jgen *g, int s, int lo, int hi)
{
    jstub *x = &g->stub[s];
    g->fixed = 0;
    if (g->fail)
        return;
    x->rlo = lo;
    x->rhi = hi;
    x->join = g->n;
    memcpy(x->mirror, g->mirror, sizeof(x->mirror));
    memcpy(x->fmirror, g->fmirror, sizeof(x->fmirror));
}

/* ---- the code at the end ---- */

static void stub_code(jgen *g, int id)
{
    jstub *x = &g->stub[id];
    int i, k;

    x->at = g->n;
    if (!x->slow) {
        for (i = 0; i < x->depth; i++)
            if (x->ents[i].kind != K_MEM)
                store(g, &x->ents[i], 12, i * 8, 0);
        lit(g, 1, x->depth * 8);
        lit(g, 2, (uint32_t)g->b->byte_code_buf + x->pc);
        jump(g, R_TAIL, x->what);
        return;
    }
    for (i = 0; i < x->depth; i++) {
        jent *e = &x->ents[i];
        if (e->kind != K_MEM && (i >= x->base || e->kind == K_REG || e->kind == K_PAIR || e->kind == K_FR))
            store(g, e, 12, i * 8, 0);
    }
    if (x->peek && x->ents[x->depth - 1].kind == K_LOC) {
        jent e = x->ents[x->depth - 1];
        e.t &= ~TREF;           /* only lent */
        store(g, &e, 12, (x->depth - 1) * 8, 0);
    }
    call_code(g, x->fn, x->arg, x->depth, x->pc);
    k = skip(g, BF);
    i = skip(g, 0xA000);
    nop();
    here(g, k);
    {
        for (k = 0; k < x->base; k++)
            if (x->ents[k].kind == K_IMM || x->ents[k].kind == K_KREF || x->ents[k].kind == K_FLT || x->ents[k].kind == K_LOC)
                store(g, &x->ents[k], 12, k * 8, 0);
        lit(g, 1, x->depth * 8);
        lit(g, 2, (uint32_t)g->b->byte_code_buf + x->pc);
        jump(g, R_TAIL, JIT_EXCEPTION);
    }
    here(g, i);
    for (i = 0; i < x->base; i++) {
        jent *e = &x->ents[i];
        if (e->kind == K_REG || e->kind == K_PAIR)
            ld(g, 12, i * 8, e->r);
        if (e->kind == K_PAIR)
            ld(g, 12, i * 8 + 4, e->r2);
        if (e->kind == K_FR)
            ld_dbl(g, 12, i * 8, e->r);
    }
    for (i = 4; i < 8; i++)
        if (x->mirror[i] >= 0)
            ld(g, loc_base(g, x->mirror[i]), loc_off(g, x->mirror[i]), i);
    for (i = 2; i < 12; i += 2)
        if (x->fmirror[i] >= 0) {
            /* the variable itself may be an integer, its copy never is */
            int base = loc_base(g, x->fmirror[i]), off = loc_off(g, x->fmirror[i]), j;
            ld(g, base, off + 4, 1);
            tst(1, 1);
            k = skip(g, BF);
            ld(g, base, off, 1);
            lds_fpul(1);
            ftof(i);
            j = skip(g, 0xA000);
            nop();
            here(g, k);
            ld_dbl(g, base, off, i);
            here(g, j);
        }
    if (x->rlo)
        ld(g, 12, x->res * 8, x->rlo);
    if (x->rhi)
        ld(g, 12, x->res * 8 + 4, x->rhi);
    if (!g->far) {
        i = x->join - g->n - 2;
        if (i < -2048)
            g->far = 2;
        o(g, 0xA000 | (i & 0xFFF));
        nop();
    } else {
        if (g->n & 1)
            nop();
        o(g, 0xD001);
        o(g, 0x0023);
        nop();
        nop();
        i = (x->join - (g->n - 1)) * 2;
        o(g, i);
        o(g, i >> 16);
    }
}

static void tails(jgen *g)
{
    int k;
    for (k = 0; k < 4; k++) {
        g->tail[k] = g->n;
        if (k != JIT_RETURN) {
            add(12, 1);
            stl(1, 20, 13);
            stl(2, 24, 13);
        }
        ldl(36, 13, 3);
        o(g, 0x432B);           /* jmp @r3 */
        movi(k, 0);
        pool(g, 0, 100);
    }
}

static void link_refs(jgen *g)
{
    int i;
    for (i = 0; i < g->nref && !g->fail; i++) {
        jref *r = &g->ref[i];
        int to, d;
        if (r->kind < 0)
            continue;
        to = r->kind == R_LABEL ? g->label[r->id] : r->kind == R_STUB ? g->stub[r->id].at : g->tail[r->id];
        if (to < 0) {
            FAIL(g);
            return;
        }
        if (r->small) {
            d = to - r->loc - 2;
            if (d < -128 || d > 127)
                FAIL(g);
            g->c[r->loc] |= d & 255;
        } else if (!g->far || g->far == 2) {
            d = to - r->loc - 2;
            if (d < -2048 || d > 2047)
                g->far = 2;
            g->c[r->loc] |= d & 0xFFF;
        } else {
            d = (to - (r->loc - 1)) * 2;        /* braf is 3 half words before, + 2 */
            g->c[r->loc] = d;
            g->c[r->loc + 1] = d >> 16;
        }
    }
}

/* ---- the instructions ---- */

#define CMPEQ(m, n) NM(0x3000, n, m)
#define OBJ(f) offsetof(JSObject, f)

static int seen(jgen *g, uint32_t pc) { return g->j->mode[pc] & M_SEEN; }

static uint32_t jump_target(const uint8_t *bc, uint32_t pc)
{
    switch (bc[pc]) {
    case OP_goto8: case OP_if_true8: case OP_if_false8:
        return pc + 1 + (int8_t)bc[pc + 1];
    case OP_goto16:
        return pc + 1 + (int16_t)get_u16(bc + pc + 1);
    default:
        return pc + 1 + (int32_t)get_u32(bc + pc + 1);
    }
}

static void snap(jgen *g)
{
    int i;
    g->snap_sp = g->sp;
    for (i = 0; i < g->sp; i++)
        g->snap[i] = g->st[i];
    g->exit_id = -1;
}

/* all operands are in memory */
static void jump_to(jgen *g, uint32_t pc)
{
    if (seen(g, pc)) {
        jump(g, R_LABEL, pc);
    } else {
        snap(g);
        jump(g, R_STUB, leave_stub(g, JIT_GUESS, pc));
    }
}

static void poll(jgen *g)
{
    int s = slow(g, jh_poll, 0, 0);
    ldl(48, 13, 0);
    o(g, 0x4010);
    stl(0, 48, 13);
    branch(g, BT, R_STUB, s);
    join(g, s, 0, 0);
}

/* is the result only for a conditional jump? Then the other operands go to memory before
   the comparison; the operands of the instruction have been popped */
static int fused(jgen *g)
{
    const uint8_t *bc = g->b->byte_code_buf;
    uint32_t n = g->next;
    while (bc[n] == OP_lnot && !g->leader[n] && seen(g, n))
        n++;
    if (g->leader[n] || !seen(g, n) ||
        (bc[n] != OP_if_false8 && bc[n] != OP_if_true8 && bc[n] != OP_if_false && bc[n] != OP_if_true))
        return 0;
    flush(g);
    if (jump_target(bc, n) <= n)
        poll(g);
    return 1;
}

/* the condition is true if T == POL */
static void cond(jgen *g, int pol, int fuse)
{
    const uint8_t *bc = g->b->byte_code_buf;
    uint32_t to;
    int r, x;

    if (!fuse) {
        if (pol) {
            r = reg(g);
            NM(0x0029, r, 0);   /* movt */
        } else {
            NM(0x0029, 0, 0);
            r = reg(g);
            o(g, 0xCA01);       /* xor #1,r0 */
            mov(0, r);
        }
        push_reg(g, r, TB);
        return;
    }
    for (; bc[g->next] == OP_lnot; g->next++)
        pol ^= 1;
    to = jump_target(bc, g->next);
    if (bc[g->next] == OP_if_false8 || bc[g->next] == OP_if_false)
        pol ^= 1;
    g->next += jit_opcode[bc[g->next]].size;
    if (seen(g, to)) {
        branch(g, pol ? BT : BF, R_LABEL, to);
    } else {
        snap(g);
        x = leave_stub(g, JIT_GUESS, to);
        branch(g, pol ? BT : BF, R_STUB, x);
    }
}

/* operand E neither in memory nor a local */
static void settle_ent(jgen *g, jent *e)
{
    int t;
    if (e->kind == K_LOC) {
        jent p = { K_PAIR };
        t = g->ltype[e->loc];
        if (t == TI) {
            get_int(g, e);
        } else if (t == TF) {
            get_dbl(g, e);
        } else {
            p.t = t;
            p.r = reg(g);
            p.r2 = reg(g);
            ld(g, loc_base(g, e->loc), loc_off(g, e->loc), p.r);
            ld(g, loc_base(g, e->loc), loc_off(g, e->loc) + 4, p.r2);
            dup_ref(g, p.r, p.r2, t);
            *e = p;
        }
    } else {
        to_pair(g, e);
    }
}

/* the last N operands become those in MAP ("10": swapped); 0: could not */
static int permute(jgen *g, int n, const char *map)
{
    jent e[8];
    uint8_t used[8] = { 0 };
    int i, k;

    for (i = g->sp - n; i < g->sp; i++) {
        jent x = g->st[i];
        if (x.kind == K_MEM) {
            to_pair(g, &x);
            g->st[i] = x;
        }
    }
    for (i = 0; i < n; i++) {
        e[i] = g->st[g->sp - n + i];
        if (e[i].kind == K_MEM)
            return 0;
    }
    g->sp -= n;
    for (; *map; map++) {
        k = *map - '0';
        push(g, used[k] ? copy(g, &e[k]) : e[k]);
        used[k] = 1;
    }
    return 1;
}

static void get_local(jgen *g, int l)
{
    if (g->captured[l]) {
        jent e = { K_LOC, TALL, .loc = l };
        settle_ent(g, &e);
        push(g, e);
    } else {
        push(g, (jent){ K_LOC, g->ltype[l], .loc = l });
    }
}

/* leaves if local L is not initialized yet */
static void check_local(jgen *g, int l, int mode)
{
    if (!(g->ltype[l] & TX))
        return;
    ld(g, loc_base(g, l), loc_off(g, l) + 4, 0);
    if (mode == M_INT) {
        tst(0, 0);
        leave_if(g, BF);
        set_ltype(g, l, TI);
    } else {
        cmpeqi(JS_TAG_UNINITIALIZED);
        leave_if(g, BT);
        if (!g->captured[l])
            g->ltype[l] &= ~TX;
    }
}

static void put_local(jgen *g, int l)
{
    jent e = pop(g);
    settle(g, l);
    put_loc(g, l, &e);
}

static void set_local(jgen *g, int l)
{
    jent e = pop(g), c;
    settle_ent(g, &e);
    settle(g, l);
    c = copy(g, &e);
    push(g, e);
    put_loc(g, l, &c);
}

static void load_var_ref(jgen *g, int idx, int r)       /* the address of the variable */
{
    ldl(16, 13, r);
    ld(g, r, idx * 4, r);
    ldl(offsetof(JSVarRef, pvalue), r, r);
}

static void get_ref(jgen *g, int idx, int check)
{
    int a = reg(g), b = reg(g);
    load_var_ref(g, idx, 1);
    ldl(4, 1, b);
    if (check) {
        mov(b, 0);
        cmpeqi(JS_TAG_UNINITIALIZED);
        leave_if(g, BT);
        /* leave_if keeps R1 */
    }
    ldl(0, 1, a);
    dup_ref(g, a, b, TALL);
    push(g, (jent){ K_PAIR, check ? TALL & ~TX : TALL, a, b });
}

static void put_ref(jgen *g, int idx, int check, int keep)
{
    jent e = pop(g), c, p = { K_PAIR, TALL };
    settle_ent(g, &e);
    p.r = reg(g);
    p.r2 = reg(g);
    load_var_ref(g, idx, 3);
    ldl(4, 3, p.r2);
    if (check) {
        mov(p.r2, 0);
        cmpeqi(JS_TAG_UNINITIALIZED);
        leave_if(g, BT);
    }
    ldl(0, 3, p.r);
    c = keep ? copy(g, &e) : e;
    store(g, &c, 3, 0, 0);
    drop_ent(g, &p);
    release(g, &c);
    if (keep)
        push(g, e);
}

static js_jit_ic *new_ic(jgen *g, JSAtom atom)
{
    if (g->nic >= g->sic) {
        FAIL(g);
        return g->ic;
    }
    g->ic[g->nic].atom = atom;
    return &g->ic[g->nic++];
}

/* the value at R0 + (properties of the object in R), given an offset in the cache at R1 */
static void load_prop(jgen *g, int obj, int a, int b)
{
    ldl(OBJ(prop), obj, 2);
    ldl(4, 1, 0);
    NM(0x000E, a, 2);
    addi(4, 0);
    NM(0x000E, b, 2);
    dup_ref(g, a, b, TALL);
}

static void get_field(jgen *g, JSAtom atom, int two, int mode)
{
    js_jit_ic *ic = new_ic(g, atom);
    js_jit_helper *fn = two ? jh_get_field2 : jh_get_field;
    jent e = g->st[g->sp - 1], x;
    int p, own, a, b, s;

    if (mode & M_ANY) {
        call(g, fn, (uint32_t)ic, two ? 0 : 1, 1);
        return;
    }
    x = e;
    if (two && e.kind != K_LOC) {       /* the object stays an operand */
        if (e.kind == K_MEM) {
            to_pair(g, &e);
            g->st[g->sp - 1] = e;
            g->snap[g->sp - 1] = e;     /* the reference is now there */
            g->exit_id = -1;
        }
        x = e;
        hold(g, &e);
    }
    g->sp--;
    p = get_obj(g, &x, &own);
    if (two)
        own = 0;
    a = reg(g);
    b = reg(g);
    s = slow(g, fn, (uint32_t)ic, two ? 0 : 1);
    if (two && !g->fail) {
        g->stub[s].res = g->sp + 1;
        g->stub[s].peek = 1;
    }
    lit(g, 1, (uint32_t)ic);
    ldl(OBJ(shape), p, 2);
    if (mode & M_FLT) {
        ldl(offsetof(js_jit_ic, pshape), 1, 0);
        CMPEQ(2, 0);
        branch(g, BF, R_STUB, s);
        ldl(offsetof(js_jit_ic, holder), 1, 3);
        ldl(offsetof(js_jit_ic, hshape), 1, 0);
        ldl(OBJ(shape), 3, 2);
        CMPEQ(2, 0);
        branch(g, BF, R_STUB, s);
        load_prop(g, 3, a, b);
    } else {
        ldl(offsetof(js_jit_ic, shape), 1, 0);
        CMPEQ(2, 0);
        branch(g, BF, R_STUB, s);
        load_prop(g, p, a, b);
    }
    if (own)
        drop_obj(g, p);
    join(g, s, a, b);
    if (two)
        g->sp++;
    release(g, &x);
    push(g, (jent){ K_PAIR, TALL, a, b });
}

static void put_field(jgen *g, JSAtom atom, int mode)
{
    js_jit_ic *ic = new_ic(g, atom);
    jent v, x;
    int p, own, s, k;

    if (mode & M_ANY) {
        call(g, jh_put_field, (uint32_t)ic, 2, 0);
        return;
    }
    v = pop(g);
    x = pop(g);
    p = get_obj(g, &x, &own);
    if (v.kind == K_MEM || (v.kind == K_LOC && g->ltype[v.loc] == TI))
        settle_ent(g, &v);
    s = slow(g, jh_put_field, (uint32_t)ic, 2);
    lit(g, 1, (uint32_t)ic);
    ldl(OBJ(shape), p, 2);
    ldl(offsetof(js_jit_ic, shape), 1, 0);
    CMPEQ(2, 0);
    branch(g, BF, R_STUB, s);
    ldl(OBJ(prop), p, 2);
    ldl(4, 1, 3);
    add(2, 3);
    ldl(4, 3, 0);
    test_ref(g, 0, 1);          /* the old value is a reference: the slow way */
    branch(g, BT, R_STUB, s);
    if (v.kind == K_LOC) {      /* store() would lose R3 */
        k = 2;
        ld(g, loc_base(g, v.loc), loc_off(g, v.loc), 2);
        stl(2, 0, 3);
        ld(g, loc_base(g, v.loc), loc_off(g, v.loc) + 4, 1);
        stl(1, 4, 3);
        dup_ref(g, k, 1, g->ltype[v.loc]);
    } else {
        store(g, &v, 3, 0, 0);
    }
    if (own)
        drop_obj(g, p);
    join(g, s, 0, 0);
    release(g, &x);
    release(g, &v);
}

static void get_global(jgen *g, JSAtom atom, int must)
{
    js_jit_ic *ic = new_ic(g, atom);
    int a = reg(g), b = reg(g), s;

    s = slow(g, jh_get_var, (uint32_t)ic + must, 0);
    lit(g, 1, (uint32_t)ic);
    lit(g, 2, (uint32_t)JS_VALUE_GET_PTR(g->ctx->global_obj));
    ldl(offsetof(js_jit_ic, shape), 1, 0);
    ldl(OBJ(shape), 2, 2);
    CMPEQ(2, 0);
    branch(g, BF, R_STUB, s);
    lit(g, 2, (uint32_t)JS_VALUE_GET_PTR(g->ctx->global_var_obj));
    ldl(offsetof(js_jit_ic, hshape), 1, 0);
    ldl(OBJ(shape), 2, 2);
    CMPEQ(2, 0);
    branch(g, BF, R_STUB, s);
    ldl(offsetof(js_jit_ic, holder), 1, 3);
    load_prop(g, 3, a, b);
    join(g, s, a, b);
    push(g, (jent){ K_PAIR, TALL, a, b });
}

/* the length of a typed array */
static void typed_length(jgen *g)
{
    jent x = pop(g);
    int own, p = get_obj(g, &x, &own), r = reg(g);

    o(g, 0x8500 | p << 4 | OBJ(class_id) / 2);
    addi(-JS_CLASS_UINT8C_ARRAY, 0);
    movi(JS_TYPED_ARRAY_COUNT, 1);
    NM(0x3002, 0, 1);
    leave_if(g, BT);
    ldl(OBJ(shape), p, 1);
    ldl(offsetof(JSShape, prop_count), 1, 1);
    tst(1, 1);
    leave_if(g, BF);
    ldl(OBJ(u.array.count), p, r);
    if (own)
        drop_obj(g, p);
    release(g, &x);
    push_reg(g, r, TI);
}

/* R0: the offset of element IDX */
static void scale(jgen *g, int idx, int shift)
{
    mov(idx, 0);
    if (shift & 2)
        o(g, 0x4008);           /* shll2 */
    if (shift & 1)
        add(0, 0);
}

static int class_shift(int c)
{
    switch (c) {
    case JS_CLASS_ARRAY: case JS_CLASS_ARGUMENTS: case JS_CLASS_FLOAT64_ARRAY:
        return 3;
    case JS_CLASS_INT32_ARRAY: case JS_CLASS_UINT32_ARRAY: case JS_CLASS_FLOAT32_ARRAY:
        return 2;
    case JS_CLASS_INT16_ARRAY: case JS_CLASS_UINT16_ARRAY:
        return 1;
    case JS_CLASS_INT8_ARRAY: case JS_CLASS_UINT8_ARRAY: case JS_CLASS_UINT8C_ARRAY:
        return 0;
    }
    return -1;
}

static void check_class(jgen *g, int p, int cls)
{
    o(g, 0x8500 | p << 4 | OBJ(class_id) / 2);
    cmpeqi(cls);
    leave_if(g, BF);
}

/* KEEP: object index -> object index value, for a[i] += x */
static void get_el(jgen *g, int cls, int keep)
{
    jent ex, ei;
    int p, i, own, a = 0, b = 0, d = 0;

    if (class_shift(cls) < 0) {
        call(g, jh_get_el, 0, 2, 1);
        return;
    }
    if (keep) {
        for (i = 0; i < 4; i++)         /* reg() may put one back */
            to_pair_at(g, g->sp - 2 + (i & 1));
        ex = g->st[g->sp - 2];
        ei = g->st[g->sp - 1];
        hold(g, &ex);
        hold(g, &ei);
    } else {
        ei = pop(g);
        ex = pop(g);
    }
    i = get_int(g, &ei);
    p = get_obj(g, &ex, &own);
    if (cls == JS_CLASS_FLOAT32_ARRAY || cls == JS_CLASS_FLOAT64_ARRAY)
        d = freg(g);
    else
        a = reg(g);
    if (cls == JS_CLASS_ARRAY || cls == JS_CLASS_ARGUMENTS)
        b = reg(g);
    check_class(g, p, cls);
    ldl(OBJ(u.array.count), p, 0);
    NM(0x3002, i, 0);
    leave_if(g, BT);
    ldl(OBJ(u.array.u.ptr), p, 2);
    scale(g, i, class_shift(cls));
    switch (cls) {
    case JS_CLASS_ARRAY:
    case JS_CLASS_ARGUMENTS:
        NM(0x000E, a, 2);
        addi(4, 0);
        NM(0x000E, b, 2);
        dup_ref(g, a, b, TALL);
        break;
    case JS_CLASS_INT8_ARRAY:
        NM(0x000C, a, 2);
        break;
    case JS_CLASS_UINT8_ARRAY:
    case JS_CLASS_UINT8C_ARRAY:
        NM(0x000C, a, 2);
        NM(0x600C, a, a);
        break;
    case JS_CLASS_INT16_ARRAY:
        NM(0x000D, a, 2);
        break;
    case JS_CLASS_UINT16_ARRAY:
        NM(0x000D, a, 2);
        NM(0x600D, a, a);
        break;
    case JS_CLASS_INT32_ARRAY:
        NM(0x000E, a, 2);
        break;
    case JS_CLASS_UINT32_ARRAY:
        NM(0x000E, a, 2);
        o(g, 0x4011 | a << 8);
        leave_if(g, BF);
        break;
    case JS_CLASS_FLOAT32_ARRAY:
        NM(0x000E, 1, 2);
        lds_fpul(1);
        o(g, 0xF0AD | d << 8);
        break;
    case JS_CLASS_FLOAT64_ARRAY:
        add(0, 2);
        F2(9, d + 1, 2);
        F2(8, d, 2);
        F2(4, d, d);
        leave_if(g, BF);
        break;
    }
    if (own && !keep)
        drop_obj(g, p);
    release(g, &ei);
    release(g, &ex);
    if (d)
        push_fr(g, d);
    else if (b)
        push(g, (jent){ K_PAIR, TALL, a, b });
    else
        push_reg(g, a, TI);
}

static void put_el(jgen *g, int cls, int mode)
{
    jent v, ei, ex;
    int p, i, own, r = 0, d = 0, s = -1;

    if (class_shift(cls) < 0) {
        call(g, jh_put_el, 0, 3, 0);
        return;
    }
    v = pop(g);
    ei = pop(g);
    ex = pop(g);
    i = get_int(g, &ei);
    p = get_obj(g, &ex, &own);
    if (class_shift(cls) == 3 && cls != JS_CLASS_FLOAT64_ARRAY) {
        if (v.kind == K_LOC && g->ltype[v.loc] == TI)
            get_int(g, &v);
    } else if (cls == JS_CLASS_FLOAT32_ARRAY || cls == JS_CLASS_FLOAT64_ARRAY) {
        d = get_dbl(g, &v);
    } else if (cls == JS_CLASS_UINT8C_ARRAY) {
        r = get_int(g, &v);
    } else {
        r = get_int32(g, &v, M_FLT);
    }
    check_class(g, p, cls);
    if (d == 0 && r == 0)
        s = slow(g, jh_put_el, 0, 3);
    ldl(OBJ(u.array.count), p, 0);
    NM(0x3002, i, 0);
    if (s >= 0)
        branch(g, BT, R_STUB, s);
    else
        leave_if(g, BT);
    ldl(OBJ(u.array.u.ptr), p, 3);
    scale(g, i, class_shift(cls));
    if (s >= 0) {
        add(0, 3);
        ldl(4, 3, 0);
        test_ref(g, 0, 1);
        branch(g, BT, R_STUB, s);
        if (v.kind == K_LOC || v.kind == K_MEM) {
            int base = v.kind == K_LOC ? loc_base(g, v.loc) : 12, off = v.kind == K_LOC ? loc_off(g, v.loc) : v.slot * 8;
            ld(g, base, off, 2);
            stl(2, 0, 3);
            ld(g, base, off + 4, 1);
            stl(1, 4, 3);
            if (v.kind == K_LOC)
                dup_ref(g, 2, 1, g->ltype[v.loc]);
        } else {
            store(g, &v, 3, 0, 0);
        }
        if (own)
            drop_obj(g, p);
        join(g, s, 0, 0);
    } else {
        switch (cls) {
        case JS_CLASS_UINT8C_ARRAY: {
            int k;
            mov(r, 1);
            o(g, 0x4111);
            k = skip(g, BT);
            movi(0, 1);
            here(g, k);
            movi(-1, 2);
            NM(0x600C, 2, 2);
            NM(0x3007, 1, 2);
            k = skip(g, BF);
            mov(2, 1);
            here(g, k);
            NM(0x0004, 3, 1);
            break;
        }
        case JS_CLASS_INT8_ARRAY:
        case JS_CLASS_UINT8_ARRAY:
            NM(0x0004, 3, r);
            break;
        case JS_CLASS_INT16_ARRAY:
        case JS_CLASS_UINT16_ARRAY:
            NM(0x0005, 3, r);
            break;
        case JS_CLASS_INT32_ARRAY:
        case JS_CLASS_UINT32_ARRAY:
            NM(0x0006, 3, r);
            break;
        case JS_CLASS_FLOAT32_ARRAY:
            o(g, 0xF0BD | d << 8);
            sts_fpul(1);
            NM(0x0006, 3, 1);
            break;
        case JS_CLASS_FLOAT64_ARRAY:
            add(0, 3);
            F2(0xA, 3, d + 1);
            addi(4, 3);
            F2(0xA, 3, d);
            break;
        }
        if (own)
            drop_obj(g, p);
    }
    release(g, &v);
    release(g, &ei);
    release(g, &ex);
}

/* are the next instructions "push 0, or"? */
static int to_int_next(jgen *g)
{
    const uint8_t *bc = g->b->byte_code_buf + g->next;
    return !g->solo && bc[0] == OP_push_0 && bc[1] == OP_or && !g->leader[g->next] && !g->leader[g->next + 1] &&
        seen(g, g->next + 1);
}

static void arith(jgen *g, int op, int mode)
{
    jent a, b;
    int ra, rb, r, d, k;

    if ((mode & M_ANY) || (op == OP_mod && (mode & M_FLT)) || op == OP_pow) {
        call(g, op == OP_add ? jh_add : jh_arith, op, 2, 1);
        return;
    }
    b = pop(g);
    a = pop(g);
    if (op != OP_mod && ((mode & M_FLT) || op == OP_div || is_dbl(g, &a) || is_dbl(g, &b))) {
        ra = get_dbl(g, &a);
        rb = get_dbl(g, &b);
        d = freg(g);
        F2(0xC, d, ra);
        F2(0xC, d + 1, ra + 1);
        F2(op == OP_add ? 0 : op == OP_sub ? 1 : op == OP_mul ? 2 : 3, d, rb);
        release(g, &a);
        release(g, &b);
        push_fr(g, d);
        return;
    }
    ra = get_int(g, &a);
    if (op == OP_mod) {
        int64_t m = b.kind == K_IMM && b.t == TI ? (int32_t)b.lo : 0;
        if (m > 0 && (m & (m - 1)) == 0) {
            r = reg(g);
            o(g, 0x4011 | ra << 8);
            leave_if(g, BF);
            lit(g, r, m - 1);
            NM(0x2009, r, ra);
        } else {
            rb = get_int(g, &b);
            r = reg(g);
            d = freg(g);
            o(g, 0x4011 | ra << 8);
            leave_if(g, BF);
            o(g, 0x4015 | rb << 8);
            leave_if(g, BF);
            lds_fpul(ra);
            ftof(0);
            lds_fpul(rb);
            ftof(d);
            F2(3, 0, d);
            ftrc(0);
            sts_fpul(0);
            NM(0x0007, 0, rb);  /* mul.l */
            mov(ra, r);
            NM(0x001A, 0, 0);
            NM(0x3008, r, 0);
            g->fuse[d]--;
        }
    } else if (op == OP_mul) {
        rb = get_int(g, &b);
        r = reg(g);
        NM(0x300D, ra, rb);     /* dmuls.l */
        NM(0x001A, r, 0);
        NM(0x000A, 1, 0);
        if (to_int_next(g)) {   /* exact in a double: the low half is it */
            movi(-20, 0);
            NM(0x400C, 1, 0);
            addi(1, 1);
            movi(1, 0);
            NM(0x3006, 1, 0);
            leave_if(g, BT);
            g->next += 2;
        } else {
            mov(r, 0);
            o(g, 0x4000);       /* shll, subc: the sign */
            NM(0x300A, 0, 0);
            CMPEQ(0, 1);
            leave_if(g, BF);
            tst(r, r);
            k = skip(g, BF);
            mov(ra, 0);
            NM(0x200B, 0, rb);
            o(g, 0x4011);
            leave_if(g, BF);
            here(g, k);
        }
    } else {
        int easy = to_int_next(g);
        r = reg(g);
        if (b.kind == K_IMM && b.t == TI) {
            rb = 0;
        } else {
            rb = get_int(g, &b);
        }
        mov(ra, r);
        if (rb == 0)
            lit(g, 0, b.lo);
        if (easy) {
            NM(op == OP_add ? 0x300C : 0x3008, r, rb);
            g->next += 2;
        } else {
            addv(g, rb, r, op == OP_sub);
            leave_if(g, BT);
        }
    }
    release(g, &a);
    release(g, &b);
    push_reg(g, r, TI);
}

static void logic(jgen *g, int op, int mode)
{
    jent a, b;
    int ra, rb, r, n = -1;

    if (mode & M_ANY) {
        call(g, op == OP_shr ? jh_shr : jh_logic, op, 2, 1);
        return;
    }
    b = pop(g);
    a = pop(g);
    get_number(g, &a, mode);
    if (b.kind == K_IMM && b.t == TI)
        n = b.lo & 31;
    else
        get_number(g, &b, mode);
    if (a.kind == K_FR || b.kind == K_FR)
        free_late(g);           /* OP_shr has no way out then, see js_jit_look() */
    ra = to_int32(g, &a);
    rb = n >= 0 ? 0 : to_int32(g, &b);
    r = reg(g);
    mov(ra, r);
    if (op == OP_and || op == OP_or || op == OP_xor) {
        if (!(op != OP_and && n >= 0 && b.lo == 0)) {
            if (n >= 0)
                lit(g, 0, b.lo);
            NM(op == OP_and ? 0x2009 : op == OP_or ? 0x200B : 0x200A, r, rb);
        }
    } else if (n != 0) {
        if (n > 0) {
            movi(op == OP_shl ? n : -n, 0);
        } else {
            mov(rb, 0);
            o(g, 0xC91F);       /* and #31,r0 */
            if (op != OP_shl)
                NM(0x600B, 0, 0);
        }
        if (n < 0 && op == OP_shr) {    /* by 0 is "by 32" for shld */
            int k;
            tst(0, 0);
            k = skip(g, BT);
            NM(0x400D, r, 0);
            here(g, k);
        } else {
            NM(op == OP_shr ? 0x400D : 0x400C, r, 0);
        }
    }
    if (op == OP_shr && n <= 0) {
        if (mode & M_OBJ) {     /* results above 2^31 were seen */
            int d = freg(g), k;
            lds_fpul(r);
            ftof(d);
            o(g, 0x4011 | r << 8);
            k = skip(g, BT);
            litd(g, 0, 0, 0x41F00000);
            F2(0, d, 0);
            here(g, k);
            release(g, &a);
            release(g, &b);
            g->use[r]--;
            push_fr(g, d);
            return;
        }
        o(g, 0x4011 | r << 8);
        leave_if(g, BF);
    }
    release(g, &a);
    release(g, &b);
    push_reg(g, r, TI);
}

static void compare(jgen *g, int op, int mode)
{
    jent a, b;
    int ra, rb, f, k, pol = 1;

    if (op == OP_strict_eq || op == OP_strict_neq) {
        /* with a constant that is no number, only the tag counts */
        b = g->st[g->sp - 1];
        if (b.kind == K_IMM && (b.t & (TB | TN | TU)) && g->st[g->sp - 2].kind != K_IMM) {
            a = g->st[g->sp - 2];
            if (a.kind == K_LOC || !(a.t & TREF) || !(mode & M_ANY)) {
                int base = 0, off = 0;
                g->sp -= 2;
                f = fused(g);
                if (a.kind == K_LOC) {
                    base = loc_base(g, a.loc);
                    off = loc_off(g, a.loc);
                } else if (a.kind == K_MEM) {
                    base = 12;
                    off = a.slot * 8;
                }
                if (a.kind == K_FR || a.kind == K_FLT || a.kind == K_KREF) {
                    o(g, 0x0008);
                } else if (a.kind == K_REG) {
                    if (a.t == b.t) {   /* a truth value */
                        mov(a.r, 0);
                        cmpeqi(b.lo);
                    } else {
                        o(g, 0x0008);
                    }
                } else {
                    if (a.kind == K_PAIR)
                        mov(a.r2, 0);
                    else
                        ld(g, base, off + 4, 0);
                    if (a.kind != K_LOC && (a.t & TREF)) {      /* seen: no references */
                        test_ref(g, 0, 1);
                        leave_if(g, BT);
                    }
                    cmpeqi(b.hi);
                    if (b.t == TB) {
                        k = skip(g, BF);
                        if (a.kind == K_PAIR)
                            mov(a.r, 0);
                        else
                            ld(g, base, off, 0);
                        cmpeqi(b.lo);
                        here(g, k);
                    }
                }
                release(g, &a);
                cond(g, op == OP_strict_eq, f);
                return;
            }
        }
    }
    if (mode & M_ANY) {
        if (op == OP_eq || op == OP_neq)
            call(g, jh_eq, op == OP_neq, 2, 1);
        else if (op == OP_strict_eq || op == OP_strict_neq)
            call(g, jh_seq, op == OP_strict_neq, 2, 1);
        else
            call(g, jh_rel, op, 2, 1);
        g->st[g->sp - 1].t = TB;
        return;
    }
    b = pop(g);
    a = pop(g);
    f = fused(g);
    if ((mode & M_FLT) || is_dbl(g, &a) || is_dbl(g, &b)) {
        ra = get_dbl(g, &a);
        rb = get_dbl(g, &b);
        switch (op) {
        case OP_lt: F2(5, rb, ra); break;
        case OP_gt: F2(5, ra, rb); break;
        case OP_lte: case OP_gte:
            if (op == OP_lte) F2(5, rb, ra); else F2(5, ra, rb);
            k = skip(g, BT);
            F2(4, ra, rb);
            here(g, k);
            break;
        default:
            F2(4, ra, rb);
            pol = op == OP_eq || op == OP_strict_eq;
        }
    } else {
        ra = get_int(g, &a);
        if (b.kind == K_IMM && b.t == TI && b.lo == 0 && (op == OP_lt || op == OP_gte || op == OP_gt || op == OP_lte)) {
            o(g, (op == OP_lt || op == OP_gte ? 0x4011 : 0x4015) | ra << 8);
            pol = op == OP_gte || op == OP_gt;
        } else {
            rb = get_int0(g, &b);
            switch (op) {
            case OP_lt: NM(0x3007, rb, ra); break;
            case OP_gt: NM(0x3007, ra, rb); break;
            case OP_lte: NM(0x3003, rb, ra); break;
            case OP_gte: NM(0x3003, ra, rb); break;
            default:
                CMPEQ(rb, ra);
                pol = op == OP_eq || op == OP_strict_eq;
            }
        }
    }
    release(g, &a);
    release(g, &b);
    cond(g, pol, f);
}

/* the truth of the last operand, for a jump or lnot (NOT) */
static void truth(jgen *g, int mode, int not, int jumping)
{
    jent e = g->st[g->sp - 1];
    int f, base = 0, off = 0, lo = 0, k1, k2, t, borrowed;

    t = e.kind == K_LOC ? g->ltype[e.loc] : e.t;
    borrowed = e.kind == K_LOC;
    if ((mode & M_ANY) || ((mode & M_OBJ) && !borrowed && (t & TREF)) || e.kind == K_KREF || t == TF ||
        e.kind == K_FLT) {
        call(g, jh_bool, not, 1, 1);
        g->st[g->sp - 1].t = TB;
        if (!jumping)
            return;
        e = g->st[g->sp - 1];
        t = TB;
        not = 0;
        snap(g);
    }
    g->sp--;
    if (jumping) {
        flush(g);
        if (jump_target(g->b->byte_code_buf, g->pc) <= g->pc)
            poll(g);
        g->next = g->pc;        /* cond() reads the jump itself */
        f = 1;
    } else {
        f = fused(g);
    }
    if (e.kind == K_IMM) {
        lit(g, 0, e.lo);
        tst(0, 0);
    } else if (e.kind == K_REG) {
        if (e.t == TO)
            o(g, 0x0008);       /* a reference is lost: not reached, see above */
        else
            tst(e.r, e.r);
    } else {
        if (e.kind == K_LOC) {
            base = loc_base(g, e.loc);
            off = loc_off(g, e.loc);
        } else if (e.kind == K_MEM) {
            base = 12;
            off = e.slot * 8;
        } else {
            lo = e.r;
        }
        if (t & ~(TI | TB | TN | TU)) {
            if (lo)
                mov(e.r2, 1);
            else
                ld(g, base, off + 4, 1);
            movi(3, 0);
            NM(0x3006, 1, 0);   /* cmp/hi: neither number, truth value, null nor undefined */
            if (mode & M_OBJ) {
                k1 = skip(g, BF);
                mov(1, 0);
                cmpeqi(-1);
                leave_if(g, BF);
                k2 = skip(g, 0xA000);
                o(g, 0x0008);   /* clrt: true */
                here(g, k1);
            } else {
                leave_if(g, BT);
                k2 = 0;
            }
        } else {
            k2 = 0;
        }
        if (lo) {
            tst(lo, lo);
        } else {
            ld(g, base, off, 0);
            tst(0, 0);
        }
        if (k2)
            here(g, k2);
    }
    release(g, &e);
    cond(g, not, f);            /* T: false */
}

/* + 1 or - 1 */
static void step1(jgen *g, int op, int mode)
{
    int post = op == OP_post_inc || op == OP_post_dec, inc = op == OP_inc || op == OP_post_inc, r, r2, d, d2;
    jent e;

    if (mode & M_ANY) {
        call(g, post ? jh_post : jh_unary, op, 1, post ? 2 : 1);
        return;
    }
    e = pop(g);
    if ((mode & M_FLT) || is_dbl(g, &e)) {
        d = get_dbl(g, &e);
        d2 = freg(g);
        litd(g, d2, 0, inc ? 0x3FF00000 : 0xBFF00000);
        F2(0, d2, d);
        if (post)
            push(g, e);
        else
            release(g, &e);
        push_fr(g, d2);
        return;
    }
    r = get_int(g, &e);
    r2 = reg(g);
    movi(inc ? 1 : -1, r2);
    addv(g, r, r2, 0);
    leave_if(g, BT);
    if (post)
        push(g, e);
    else
        release(g, &e);
    push_reg(g, r2, TI);
}

static void step_loc(jgen *g, int l, int op, int mode)
{
    jent e = { K_LOC, TALL, .loc = l }, n;
    int r, r2, inc = op == OP_inc_loc;

    if ((mode & M_ANY) || g->captured[l]) {
        settle(g, l);
        call(g, jh_inc_loc, (l - g->b->arg_count) << 8 | (inc ? OP_inc : OP_dec), 0, 0);
        g->ltype[l] = TALL;
        unmirror(g, l);
        return;
    }
    if ((mode & M_FLT) || g->ltype[l] == TF) {
        r = get_dbl(g, &e);
        r2 = freg(g);
        litd(g, r2, 0, inc ? 0x3FF00000 : 0xBFF00000);
        F2(0, r2, r);
        n = (jent){ K_FR, TF, r2 };
    } else {
        r = get_int(g, &e);
        r2 = reg(g);
        movi(inc ? 1 : -1, r2);
        addv(g, r, r2, 0);
        leave_if(g, BT);
        n = (jent){ K_REG, TI, r2 };
    }
    release(g, &e);
    settle(g, l);
    put_loc(g, l, &n);
}

static void step_out(jgen *g)   /* the interpreter does it */
{
    if (g->next < g->b->byte_code_len)
        g->leader[g->next] |= 2;        /* and comes back there */
    flush(g);
    snap(g);
    jump(g, R_STUB, leave_stub(g, JIT_STEP, g->pc));
}

/* 0: what follows is not reached from here */
static int instruction(jgen *g)
{
    JSContext *ctx = g->ctx;
    JSFunctionBytecode *b = g->b;
    const uint8_t *p = b->byte_code_buf + g->pc;
    int op = *p, mode = g->j->mode[g->pc] & 127, args = b->arg_count, i;
    jent e;

    p++;
    switch (op) {
    case OP_nop:
        break;
    case OP_push_i32: push_imm(g, get_u32(p), JS_TAG_INT); break;
    case OP_push_minus1: case OP_push_0: case OP_push_1: case OP_push_2: case OP_push_3:
    case OP_push_4: case OP_push_5: case OP_push_6: case OP_push_7:
        push_imm(g, op - OP_push_0, JS_TAG_INT);
        break;
    case OP_push_i8: push_imm(g, (int8_t)*p, JS_TAG_INT); break;
    case OP_push_i16: push_imm(g, (int16_t)get_u16(p), JS_TAG_INT); break;
    case OP_undefined: push_imm(g, 0, JS_TAG_UNDEFINED); break;
    case OP_null: push_imm(g, 0, JS_TAG_NULL); break;
    case OP_push_false: push_imm(g, 0, JS_TAG_BOOL); break;
    case OP_push_true: push_imm(g, 1, JS_TAG_BOOL); break;
    case OP_push_const: case OP_push_const8: {
        JSValue v = b->cpool[op == OP_push_const ? get_u32(p) : *p];
        uint32_t t = JS_VALUE_GET_TAG(v);
        if (JS_TAG_IS_FLOAT64(t))
            push(g, (jent){ K_FLT, TF, .lo = (uint32_t)v, .hi = t + JS_FLOAT64_TAG_ADDEND });
        else if ((int)t < 0)
            push(g, (jent){ K_KREF, t == JS_TAG_OBJECT ? TO : TR, .lo = (uint32_t)v, .hi = t });
        else
            push_imm(g, (uint32_t)v, t);
        break;
    }
    case OP_push_atom_value: case OP_push_empty_string: {
        JSAtom a = op == OP_push_empty_string ? JS_ATOM_empty_string : get_u32(p);
        JSAtomStruct *s;
        if (__JS_AtomIsTaggedInt(a))
            goto step;
        s = ctx->rt->atom_array[a];
        push(g, (jent){ K_KREF, TR, .lo = (uint32_t)s,
                        .hi = s->atom_type == JS_ATOM_TYPE_STRING ? JS_TAG_STRING : JS_TAG_SYMBOL });
        break;
    }
    case OP_push_this: {
        int a = reg(g), h = reg(g);
        ldl(60, 13, h);
        if (!(b->js_mode & JS_MODE_STRICT)) {
            mov(h, 0);
            cmpeqi(-1);
            i = leave_stub(g, JIT_STEP, g->pc);
            branch(g, BF, R_STUB, i);
        }
        ldl(56, 13, a);
        i = b->js_mode & JS_MODE_STRICT ? TALL & ~TX : TO;
        dup_ref(g, a, h, i);
        push(g, (jent){ K_PAIR, i, a, h });
        break;
    }
    case OP_object: call(g, jh_object, 0, 0, 1); g->st[g->sp - 1].t = TO; break;
    case OP_fclosure: call(g, jh_closure, (uint32_t)&b->cpool[get_u32(p)], 0, 1); g->st[g->sp - 1].t = TO; break;
    case OP_fclosure8: call(g, jh_closure, (uint32_t)&b->cpool[*p], 0, 1); g->st[g->sp - 1].t = TO; break;

    case OP_drop: e = pop(g); drop_ent(g, &e); break;
    case OP_nip: if (!permute(g, 2, "10")) goto step; e = pop(g); drop_ent(g, &e); break;
    case OP_nip1: if (!permute(g, 3, "120")) goto step; e = pop(g); drop_ent(g, &e); break;
    case OP_dup: if (!permute(g, 1, "00")) goto step; break;
    case OP_dup1: if (!permute(g, 2, "001")) goto step; break;
    case OP_dup2: if (!permute(g, 2, "0101")) goto step; break;
    case OP_dup3: if (!permute(g, 3, "012012")) goto step; break;
    case OP_insert2: if (!permute(g, 2, "101")) goto step; break;
    case OP_insert3: if (!permute(g, 3, "2012")) goto step; break;
    case OP_insert4: if (!permute(g, 4, "30123")) goto step; break;
    case OP_perm3: if (!permute(g, 3, "102")) goto step; break;
    case OP_perm4: if (!permute(g, 4, "2013")) goto step; break;
    case OP_perm5: if (!permute(g, 5, "30124")) goto step; break;
    case OP_swap: if (!permute(g, 2, "10")) goto step; break;
    case OP_swap2: if (!permute(g, 4, "2301")) goto step; break;
    case OP_rot3l: if (!permute(g, 3, "120")) goto step; break;
    case OP_rot3r: if (!permute(g, 3, "201")) goto step; break;
    case OP_rot4l: if (!permute(g, 4, "1230")) goto step; break;
    case OP_rot5l: if (!permute(g, 5, "12340")) goto step; break;

    case OP_call: i = get_u16(p); call(g, jh_call, i * 2, i + 1, 1); break;
    case OP_call0: case OP_call1: case OP_call2: case OP_call3:
        i = op - OP_call0;
        call(g, jh_call, i * 2, i + 1, 1);
        break;
    case OP_call_method: i = get_u16(p); call(g, jh_call, i * 2 + 1, i + 2, 1); break;
    case OP_call_constructor: i = get_u16(p); call(g, jh_new, i, i + 2, 1); break;
    case OP_tail_call: i = get_u16(p); call(g, jh_call, i * 2, i + 1, 1); goto ret;
    case OP_tail_call_method: i = get_u16(p); call(g, jh_call, i * 2 + 1, i + 2, 1); goto ret;
    case OP_array_from: i = get_u16(p); call(g, jh_array, i, i, 1); g->st[g->sp - 1].t = TO; break;
    case OP_return_undef:
        push_imm(g, 0, JS_TAG_UNDEFINED);
        /* fall through */
    case OP_return:
    ret:
        e = pop(g);
        store(g, &e, 13, 28, 0);
        release(g, &e);
        flush(g);
        lit(g, 1, g->sp * 8);
        add(12, 1);
        stl(1, 20, 13);
        jump(g, R_TAIL, JIT_RETURN);
        return 0;

    case OP_get_var_undef: case OP_get_var: get_global(g, get_u32(p), op - OP_get_var_undef); break;
    case OP_put_var: case OP_put_var_init: call(g, jh_put_var, (uint32_t)(p - 1), 1, 0); break;
    case OP_get_field: get_field(g, get_u32(p), 0, mode); break;
    case OP_get_field2: get_field(g, get_u32(p), 1, mode); break;
    case OP_put_field: put_field(g, get_u32(p), mode); break;
    case OP_get_length:
        if (mode == M_OBJ)
            typed_length(g);
        else if (mode & (M_ANY | M_OBJ))
            call(g, jh_get_length, 0, 1, 1);
        else
            get_field(g, JS_ATOM_length, 0, mode);
        break;
    case OP_get_array_el: get_el(g, mode, 0); break;
    case OP_get_array_el2: call(g, jh_get_el, 1, 1, 1); break;
    case OP_get_array_el3:
        if (class_shift(mode) < 0)
            goto step;
        get_el(g, mode, 1);
        break;
    case OP_put_array_el: put_el(g, mode, 0); break;
    case OP_define_field: call(g, jh_define_field, get_u32(p), 1, 0); break;

    case OP_get_loc: get_local(g, args + get_u16(p)); break;
    case OP_get_loc8: get_local(g, args + *p); break;
    case OP_get_loc0: case OP_get_loc1: case OP_get_loc2: case OP_get_loc3: get_local(g, args + op - OP_get_loc0); break;
    case OP_get_arg: get_local(g, get_u16(p)); break;
    case OP_get_arg0: case OP_get_arg1: case OP_get_arg2: case OP_get_arg3:
        if (op - OP_get_arg0 >= args)
            goto step;
        get_local(g, op - OP_get_arg0);
        break;
    case OP_put_loc: put_local(g, args + get_u16(p)); break;
    case OP_put_loc8: put_local(g, args + *p); break;
    case OP_put_loc0: case OP_put_loc1: case OP_put_loc2: case OP_put_loc3: put_local(g, args + op - OP_put_loc0); break;
    case OP_put_arg: put_local(g, get_u16(p)); break;
    case OP_put_arg0: case OP_put_arg1: case OP_put_arg2: case OP_put_arg3: put_local(g, op - OP_put_arg0); break;
    case OP_set_loc: set_local(g, args + get_u16(p)); break;
    case OP_set_loc8: set_local(g, args + *p); break;
    case OP_set_loc0: case OP_set_loc1: case OP_set_loc2: case OP_set_loc3: set_local(g, args + op - OP_set_loc0); break;
    case OP_set_arg: set_local(g, get_u16(p)); break;
    case OP_set_arg0: case OP_set_arg1: case OP_set_arg2: case OP_set_arg3: set_local(g, op - OP_set_arg0); break;
    case OP_get_loc_check: check_local(g, args + get_u16(p), mode); get_local(g, args + get_u16(p)); break;
    case OP_put_loc_check: check_local(g, args + get_u16(p), 0); put_local(g, args + get_u16(p)); break;
    case OP_set_loc_uninitialized: push_imm(g, 0, JS_TAG_UNINITIALIZED); put_local(g, args + get_u16(p)); break;
    case OP_get_var_ref: get_ref(g, get_u16(p), 0); break;
    case OP_get_var_ref0: case OP_get_var_ref1: case OP_get_var_ref2: case OP_get_var_ref3: get_ref(g, op - OP_get_var_ref0, 0); break;
    case OP_put_var_ref: put_ref(g, get_u16(p), 0, 0); break;
    case OP_put_var_ref0: case OP_put_var_ref1: case OP_put_var_ref2: case OP_put_var_ref3: put_ref(g, op - OP_put_var_ref0, 0, 0); break;
    case OP_set_var_ref: put_ref(g, get_u16(p), 0, 1); break;
    case OP_set_var_ref0: case OP_set_var_ref1: case OP_set_var_ref2: case OP_set_var_ref3: put_ref(g, op - OP_set_var_ref0, 0, 1); break;
    case OP_get_var_ref_check: get_ref(g, get_u16(p), 1); break;
    case OP_put_var_ref_check: put_ref(g, get_u16(p), 1, 0); break;
    case OP_close_loc:
        call(g, jh_close_loc, get_u16(p), 0, 0);
        break;

    case OP_goto: case OP_goto8: case OP_goto16: {
        uint32_t to = jump_target(b->byte_code_buf, g->pc);
        flush(g);
        if (to <= g->pc)
            poll(g);
        jump_to(g, to);
        return 0;
    }
    case OP_if_true: case OP_if_true8: case OP_if_false: case OP_if_false8: truth(g, mode, 0, 1); break;
    case OP_lnot: truth(g, mode, 1, 0); break;
    case OP_catch: push_imm(g, jump_target(b->byte_code_buf, g->pc), JS_TAG_CATCH_OFFSET); break;

    case OP_for_of_start: call(g, jh_for_of_start, 0, 1, 3); break;
    case OP_for_of_next: call(g, jh_for_of_next, *p, 0, 2); g->st[g->sp - 1].t = TB; break;
    case OP_for_in_start: call(g, jh_for_in_start, 0, 1, 1); break;
    case OP_for_in_next: call(g, jh_for_in_next, 0, 0, 2); g->st[g->sp - 1].t = TB; break;

    case OP_inc: case OP_dec: case OP_post_inc: case OP_post_dec: step1(g, op, mode); break;
    case OP_inc_loc: case OP_dec_loc: step_loc(g, args + *p, op, mode); break;
    case OP_add_loc: {
        int l = args + *p;
        if ((mode & M_ANY) || g->captured[l]) {
            settle(g, l);
            call(g, jh_add_loc, *p, 1, 0);
            g->ltype[l] = TALL;
            unmirror(g, l);
            break;
        }
        e = pop(g);
        push(g, (jent){ K_LOC, g->ltype[l], .loc = l });
        push(g, e);
        g->solo = 1;
        arith(g, OP_add, mode);
        g->solo = 0;
        put_local(g, l);
        break;
    }
    case OP_plus: case OP_neg: {
        int r, d, d2;
        if (mode & M_ANY) {
            call(g, jh_unary, op, 1, 1);
            break;
        }
        e = pop(g);
        if ((mode & M_FLT) || is_dbl(g, &e)) {
            d = get_dbl(g, &e);
            if (op == OP_plus) {
                push(g, e);
                break;
            }
            d2 = freg(g);
            F2(0xC, d2, d);
            F2(0xC, d2 + 1, d + 1);
            o(g, 0xF04D | d2 << 8);
            release(g, &e);
            push_fr(g, d2);
            break;
        }
        r = get_int(g, &e);
        if (op == OP_plus) {
            push(g, e);
            break;
        }
        d = reg(g);
        NM(0x600B, d, r);
        mov(d, 0);              /* 0 and the smallest are the same negated */
        add(0, 0);
        tst(0, 0);
        leave_if(g, BT);
        release(g, &e);
        push_reg(g, d, TI);
        break;
    }
    case OP_not: {
        int r, d;
        if (mode & M_ANY) {
            call(g, jh_not, 0, 1, 1);
            break;
        }
        e = pop(g);
        r = get_int32(g, &e, mode);
        d = reg(g);
        NM(0x6007, d, r);
        release(g, &e);
        push_reg(g, d, TI);
        break;
    }
    case OP_add: case OP_sub: case OP_mul: case OP_div: case OP_mod: case OP_pow: arith(g, op, mode); break;
    case OP_and: case OP_or: case OP_xor: case OP_shl: case OP_sar: case OP_shr: logic(g, op, mode); break;
    case OP_lt: case OP_lte: case OP_gt: case OP_gte:
    case OP_eq: case OP_neq: case OP_strict_eq: case OP_strict_neq: compare(g, op, mode); break;
    case OP_is_undefined: case OP_is_null:
        push_imm(g, 0, op == OP_is_null ? JS_TAG_NULL : JS_TAG_UNDEFINED);
        compare(g, OP_strict_eq, mode);
        break;
    case OP_typeof: call(g, jh_typeof, 0, 1, 1); break;
    case OP_typeof_is_undefined: call(g, jh_typeof, JS_ATOM_undefined, 1, 1); g->st[g->sp - 1].t = TB; break;
    case OP_typeof_is_function: call(g, jh_typeof, JS_ATOM_function, 1, 1); g->st[g->sp - 1].t = TB; break;
    case OP_instanceof: call(g, jh_instanceof, 0, 2, 1); break;
    case OP_in: call(g, jh_in, 0, 2, 1); break;
    case OP_delete: call(g, jh_delete, 0, 2, 1); break;
    default:
    step:
        step_out(g);
        return 0;
    }
    return 1;
}

/* ---- watching the interpreter ---- */

static int number_mode(JSValue a, JSValue b)
{
    int x = JS_VALUE_GET_TAG(a), y = JS_VALUE_GET_TAG(b);
    if (x == JS_TAG_INT && y == JS_TAG_INT)
        return M_INT;
    if ((x == JS_TAG_INT || JS_TAG_IS_FLOAT64(x)) && (y == JS_TAG_INT || JS_TAG_IS_FLOAT64(y)))
        return M_FLT;
    return M_ANY;
}

static int element_mode(JSValue o, JSValue i, JSValue v, int put, int old)
{
    JSObject *p;
    uint32_t n = JS_VALUE_GET_INT(i);
    int c;

    if (JS_VALUE_GET_TAG(o) != JS_TAG_OBJECT || number_mode(i, i) == M_ANY)
        return M_CLASS_ANY;
    if (JS_VALUE_GET_TAG(i) != JS_TAG_INT) {
        double d = JS_VALUE_GET_FLOAT64(i);
        if (!(d >= 0 && d < 0x7fffffff) || d != (int)d)
            return M_CLASS_ANY;
        n = d;
    }
    p = JS_VALUE_GET_OBJ(o);
    c = p->class_id;
    if (class_shift(c) < 0 || (old && old != c))
        return M_CLASS_ANY;
    if (n >= p->u.array.count && !(put && c == JS_CLASS_ARRAY && n == p->u.array.count))
        return M_CLASS_ANY;
    if (put && c != JS_CLASS_ARRAY && c != JS_CLASS_ARGUMENTS &&
        number_mode(v, v) > (c == JS_CLASS_UINT8C_ARRAY ? M_INT : M_FLT))
        return M_CLASS_ANY;
    if (!put && c == JS_CLASS_UINT32_ARRAY && p->u.array.u.int32_ptr[n] < 0)
        return M_CLASS_ANY;
    if (!put && c == JS_CLASS_FLOAT64_ARRAY && isnan(p->u.array.u.double_ptr[n]))
        return M_CLASS_ANY;
    return c;
}

static int field_mode(JSValue v, JSAtom atom, int put)
{
    JSObject *p, *h;
    JSProperty *pr;
    JSShapeProperty *prs;

    if (JS_VALUE_GET_TAG(v) != JS_TAG_OBJECT)
        return M_ANY;
    p = JS_VALUE_GET_OBJ(v);
    prs = find_own_property(&pr, p, atom);
    if (prs) {
        if (prs->flags & JS_PROP_TMASK)
            return M_ANY;
        /* a reference to be replaced is for the helper */
        return put && (!(prs->flags & JS_PROP_WRITABLE) || JS_VALUE_HAS_REF_COUNT(pr->u.value)) ? M_ANY : M_INT;
    }
    if (put || p->is_exotic || (h = p->shape->proto) == NULL)
        return M_ANY;
    prs = find_own_property(&pr, h, atom);
    return prs && !(prs->flags & JS_PROP_TMASK) ? M_FLT : M_ANY;
}

/* the instruction at PC is about to run */
static void js_jit_look(JSContext *ctx, JSFunctionBytecode *b, const uint8_t *pc, JSValue *sp, JSValue *var_buf)
{
    uint8_t *m = &b->jit->mode[pc - b->byte_code_buf];
    int old = *m & 127, n = old, x, y;
    int64_t r;

    switch (*pc) {
    case OP_add: case OP_sub: case OP_mul:
        n |= number_mode(sp[-2], sp[-1]);
        if (n & M_INT) {
            x = JS_VALUE_GET_INT(sp[-2]);
            y = JS_VALUE_GET_INT(sp[-1]);
            r = *pc == OP_add ? (int64_t)x + y : *pc == OP_sub ? (int64_t)x - y : (int64_t)x * y;
            if (number_mode(sp[-2], sp[-1]) == M_INT && (r != (int)r || (*pc == OP_mul && r == 0 && (x | y) < 0)) &&
                !(pc[1] == OP_push_0 && pc[2] == OP_or && *pc != OP_mul))
                n |= M_FLT;
        }
        break;
    case OP_div:
        n |= number_mode(sp[-2], sp[-1]) == M_ANY ? M_ANY : M_FLT;
        break;
    case OP_mod:
        n |= number_mode(sp[-2], sp[-1]);
        if (n == M_INT && (JS_VALUE_GET_INT(sp[-2]) < 0 || JS_VALUE_GET_INT(sp[-1]) <= 0))
            n |= M_FLT;
        break;
    case OP_shr:
        n |= number_mode(sp[-2], sp[-1]);
        if (number_mode(sp[-2], sp[-1]) == M_INT) {
            if ((int)((uint32_t)JS_VALUE_GET_INT(sp[-2]) >> (JS_VALUE_GET_INT(sp[-1]) & 31)) < 0)
                n |= M_OBJ;
        } else if (!(n & M_ANY)) {
            n |= M_OBJ;
        }
        break;
    case OP_and: case OP_or: case OP_xor: case OP_shl: case OP_sar:
    case OP_lt: case OP_lte: case OP_gt: case OP_gte: case OP_eq: case OP_neq:
        n |= number_mode(sp[-2], sp[-1]);
        break;
    case OP_strict_eq: case OP_strict_neq:
        x = JS_VALUE_GET_TAG(sp[-1]);
        if (x > 0 && x <= JS_TAG_UNDEFINED) {
            if (JS_VALUE_HAS_REF_COUNT(sp[-2]))
                n |= M_ANY;
            else if (number_mode(sp[-2], sp[-1]) == M_ANY && !(pc[-1] >= OP_undefined && pc[-1] <= OP_push_true))
                n |= M_ANY;     /* not a constant, perhaps */
            break;
        }
        n |= number_mode(sp[-2], sp[-1]);
        break;
    case OP_is_undefined: case OP_is_null:
        if (JS_VALUE_HAS_REF_COUNT(sp[-1]))
            n |= M_ANY;
        break;
    case OP_inc: case OP_post_inc: case OP_dec: case OP_post_dec: case OP_plus: case OP_not: case OP_neg:
        n |= number_mode(sp[-1], sp[-1]);
        x = JS_VALUE_GET_INT(sp[-1]);
        if (number_mode(sp[-1], sp[-1]) == M_INT && *pc != OP_not && *pc != OP_plus &&
            (x == INT32_MAX || x == INT32_MIN || (*pc == OP_neg && x == 0)))
            n |= M_FLT;
        break;
    case OP_inc_loc: case OP_dec_loc:
        n |= number_mode(var_buf[pc[1]], var_buf[pc[1]]);
        x = JS_VALUE_GET_INT(var_buf[pc[1]]);
        if (n == M_INT && (x == INT32_MAX || x == INT32_MIN))
            n |= M_FLT;
        break;
    case OP_add_loc:
        n |= number_mode(var_buf[pc[1]], sp[-1]);
        if (n == M_INT) {
            r = (int64_t)JS_VALUE_GET_INT(var_buf[pc[1]]) + JS_VALUE_GET_INT(sp[-1]);
            if (r != (int)r)
                n |= M_FLT;
        }
        break;
    case OP_if_true: case OP_if_false: case OP_if_true8: case OP_if_false8: case OP_lnot:
        x = JS_VALUE_GET_TAG(sp[-1]);
        n |= (uint32_t)x <= JS_TAG_UNDEFINED ? M_INT : x == JS_TAG_OBJECT ? M_OBJ : M_ANY;
        break;
    case OP_get_loc_check:
        x = JS_VALUE_GET_TAG(var_buf[get_u16(pc + 1)]);
        n |= x == JS_TAG_INT ? M_INT : M_ANY;
        break;
    case OP_get_field: case OP_get_field2:
        n |= field_mode(sp[-1], get_u32(pc + 1), 0);
        break;
    case OP_put_field:
        n |= field_mode(sp[-2], get_u32(pc + 1), 1);
        break;
    case OP_get_length:
        if (JS_VALUE_GET_TAG(sp[-1]) == JS_TAG_OBJECT && JS_VALUE_GET_OBJ(sp[-1])->class_id >= JS_CLASS_UINT8C_ARRAY &&
            JS_VALUE_GET_OBJ(sp[-1])->class_id <= JS_CLASS_FLOAT64_ARRAY && JS_VALUE_GET_OBJ(sp[-1])->shape->prop_count == 0)
            n |= M_OBJ;
        else
            n |= field_mode(sp[-1], JS_ATOM_length, 0);
        break;
    case OP_get_array_el: case OP_get_array_el3:
        n = element_mode(sp[-2], sp[-1], JS_UNDEFINED, 0, old);
        break;
    case OP_put_array_el:
        n = element_mode(sp[-3], sp[-2], sp[-1], 1, old);
        break;
    case OP_goto: case OP_goto8: case OP_goto16:
        if ((int8_t)pc[*pc == OP_goto ? 4 : *pc == OP_goto16 ? 2 : 1] < 0)
            b->jit->learned++;
        break;
    }
    if (pc == b->byte_code_buf ||
        ((*pc == OP_if_true || *pc == OP_if_true8) &&
         jump_target(b->byte_code_buf, pc - b->byte_code_buf) < pc - b->byte_code_buf))
        b->jit->learned++;
    *m = n | M_SEEN;
}

/* ---- a function ---- */

/* operands before each instruction, as compute_stack_size() does it */
static int depths(jgen *g)
{
    const uint8_t *bc = g->b->byte_code_buf;
    int len = g->b->byte_code_len, i, n = 0, pos, d, c, next, op, pops, ok = 0;
    int16_t *depth = g->depth;
    int *todo = malloc(len * sizeof(int)), *ctch = malloc(len * sizeof(int));
    const struct jit_opcode *oi;

    if (todo == NULL || ctch == NULL)
        goto end;
    for (i = 0; i < len; i++)
        depth[i] = -1;
#define GO(P, D, C) do { int p_ = (P); if (p_ < 0 || p_ >= len) goto end; \
        if (depth[p_] < 0) { depth[p_] = (D); ctch[p_] = (C); todo[n++] = p_; } } while (0)
    GO(0, 0, -1);
    while (n > 0) {
        pos = todo[--n];
        op = bc[pos];
        oi = &jit_opcode[op];
        d = depth[pos];
        c = ctch[pos];
        pops = oi->n_pop;
        if (oi->fmt == OP_FMT_npop || oi->fmt == OP_FMT_npop_u16)
            pops += get_u16(bc + pos + 1);
        else if (oi->fmt == OP_FMT_npopx)
            pops += op - OP_call0;
        d += oi->n_push - pops;
        next = pos + oi->size;
        switch (op) {
        case OP_tail_call: case OP_tail_call_method: case OP_return: case OP_return_undef: case OP_return_async:
        case OP_throw: case OP_throw_error: case OP_ret:
            continue;
        case OP_goto: case OP_goto8: case OP_goto16:
            next = jump_target(bc, pos);
            g->leader[next] |= 1;
            break;
        case OP_if_true: case OP_if_false: case OP_if_true8: case OP_if_false8:
            i = jump_target(bc, pos);
            GO(i, d, c);
            g->leader[i] |= 1;
            break;
        case OP_gosub:
            i = jump_target(bc, pos);
            GO(i, d + 1, c);
            g->leader[i] |= 1;
            break;
        case OP_with_get_var: case OP_with_delete_var:
        case OP_with_make_ref: case OP_with_get_ref: case OP_with_put_var:
            i = pos + 5 + (int32_t)get_u32(bc + pos + 5);
            GO(i, d + (op == OP_with_put_var ? -1 : op == OP_with_get_var || op == OP_with_delete_var ? 1 : 2), c);
            g->leader[i] |= 1;
            break;
        case OP_catch:
            i = jump_target(bc, pos);
            GO(i, d, c);
            g->leader[i] |= 1;
            c = pos;
            break;
        case OP_for_of_start: case OP_for_await_of_start:
            c = pos;
            break;
        case OP_drop: case OP_nip: case OP_nip1: case OP_iterator_close:
            if (c >= 0) {
                int level = op == OP_drop ? d : op == OP_iterator_close ? d + 2 : d - 1;
                if (level == depth[c] + (bc[c] != OP_catch))
                    c = ctch[c];
            }
            break;
        case OP_nip_catch:
            if (c < 0)
                goto end;
            d = depth[c] + (bc[c] != OP_catch) + 1;
            c = ctch[c];
            break;
        }
        GO(next, d, c);
    }
    ok = 1;
end:
    free(todo);
    free(ctch);
    return ok;
}

static void code_free(js_jit_code *c)
{
    int i;
    for (i = 0; i < c->ic_count; i++)
        ic_clear(c->rt, &c->ics[i]);
    *c->prev = c->next;
    if (c->next)
        c->next->prev = c->prev;
    jit_memory -= c->size;
#ifdef __DREAMCAST__
    free(c->code);
#else
    munmap(c->code, c->size);
#endif
    free(c->ics);
    free(c);
}

static uint16_t *code_place(const uint16_t *from, uint32_t size)
{
#ifdef __DREAMCAST__
    uint16_t *p = memalign(32, (size + 31) & ~31);
    if (p) {
        memcpy(p, from, size);
        icache_flush_range((uintptr_t)p, (size + 31) & ~31);
    }
    return p;
#else
    uint16_t *p = mmap(NULL, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED)
        return NULL;
    memcpy(p, from, size);
    return p;
#endif
}

static void once(jgen *g)
{
    JSFunctionBytecode *b = g->b;
    int len = b->byte_code_len, i, live = 0, k;

    g->n = g->nlit = g->nref = g->nic = g->sp = g->fail = g->nlate = g->fixed = g->open = 0;
    for (i = 0; i < g->nstub; i++)
        free(g->stub[i].ents);
    g->nstub = 0;
    memset(g->use, 0, sizeof(g->use));
    memset(g->fuse, 0, sizeof(g->fuse));
    for (i = 0; i < len; i++)
        g->label[i] = -1;
    for (g->pc = 0; g->pc < len && !g->fail; g->pc = g->next) {
        g->next = g->pc + jit_opcode[b->byte_code_buf[g->pc]].size;
        if (!live && !(g->leader[g->pc] && seen(g, g->pc) && g->depth[g->pc] >= 0))
            continue;
        if (!seen(g, g->pc)) {  /* never came here */
            flush(g);
            jump_to(g, g->pc);
            live = 0;
            continue;
        }
        if (!live || g->leader[g->pc]) {
            if (live)
                flush(g);
            pool(g, live, 200);
            island(g, live, 40);
            g->label[g->pc] = g->n;
            g->sp = 0;
            while (g->sp < g->depth[g->pc])
                push_mem(g, TALL);
            unmirror(g, -1);
            memset(g->ltype, TALL, g->nloc);
            if (g->pc == 0 && !(g->leader[0] & 1))
                for (i = b->arg_count; i < g->nloc; i++)
                    if (!g->captured[i])
                        g->ltype[i] = TU;
        }
        if (g->sp != g->depth[g->pc]) {
            FAIL(g);
            break;
        }
        snap(g);
        live = instruction(g);
        free_late(g);
#ifdef JIT_DEBUG
        if (live && !g->fail) { /* are all registers accounted for? */
            uint8_t u[16] = { 0 }, f[16] = { 0 };
            for (k = 0; k < g->sp; k++) {
                jent *e = &g->st[k];
                if (e->kind == K_REG || e->kind == K_PAIR)
                    u[e->r]++;
                if (e->kind == K_PAIR)
                    u[e->r2]++;
                if (e->kind == K_FR)
                    f[e->r]++;
            }
            if (memcmp(u, g->use, 16) || memcmp(f, g->fuse, 16) || g->open || g->fixed)
                printf("[jit] op %d at %d leaves registers in use or a jump open\n", b->byte_code_buf[g->pc], (int)g->pc);
        }
#endif
        if (!live)
            for (k = 0; k < 16; k++)
                g->use[k] = g->fuse[k] = 0;
        pool(g, live, live ? 260 : 120);
        island(g, live, live ? 45 : 30);
    }
    for (i = 0; i < g->nstub && !g->fail; i++) {
        pool(g, 0, 260);
        island(g, 0, 40);
        stub_code(g, i);
    }
    pool(g, 0, 200);
    island(g, 0, 0);
    tails(g);
    pool(g, 0, 0);
    link_refs(g);
}

/* another call or round: is it time to watch the function? */
static int js_jit_hot(JSFunctionBytecode *b)
{
    js_jit *j = b->jit;

    if (j)
        return !j->dead;
    if (++b->jit_count < JIT_HOT || b->func_kind != JS_FUNC_NORMAL || !js_jit_on)
        return 0;
    j = calloc(1, sizeof(*j));
    if (j == NULL)
        return 0;
    j->mode = calloc(b->byte_code_len, 1);
    if (j->mode == NULL) {
        free(j);
        return 0;
    }
    b->jit = j;
    return 1;
}

static int js_jit_new(JSContext *ctx, JSFunctionBytecode *b)
{
    js_jit *j = b->jit;
    jgen g_s, *g = &g_s;
    js_jit_code *c;
    uint16_t *entry;
    int len = b->byte_code_len, i, l, ok = 0;

    j->builds++;
    j->misses = 0;
    if (jit_memory > JIT_MEMORY || len > 60000 || j->builds > JIT_BUILDS * 2)
        return 0;
    memset(g, 0, sizeof(*g));
    g->ctx = ctx;
    g->b = b;
    g->j = j;
    g->nloc = b->arg_count + b->var_count;
    g->leader = calloc(len + 1, 1);
    g->depth = malloc(len * sizeof(int16_t));
    g->label = malloc(len * sizeof(int));
    g->captured = calloc(g->nloc + 1, 1);
    g->ltype = malloc(g->nloc + 1);
    g->st = malloc((b->stack_size + 8) * sizeof(jent));
    g->snap = malloc((b->stack_size + 8) * sizeof(jent));
    entry = calloc(len, sizeof(uint16_t));
    c = calloc(1, sizeof(*c));
    if (!g->leader || !g->depth || !g->label || !g->captured || !g->ltype || !g->st || !g->snap || !entry || !c ||
        !depths(g))
        goto end;
    g->leader[0] |= 2;
    for (i = 0; i < g->nloc; i++)
        g->captured[i] = b->vardefs != NULL && b->vardefs[i].is_captured;
    if (b->vardefs == NULL)
        /* without debug data: ask the functions in this one what they use */
        for (i = 0; i < b->cpool_count; i++) {
            JSFunctionBytecode *f;
            if (JS_VALUE_GET_TAG(b->cpool[i]) != JS_TAG_FUNCTION_BYTECODE)
                continue;
            f = JS_VALUE_GET_PTR(b->cpool[i]);
            for (l = 0; l < f->closure_var_count; l++)
                if (f->closure_var[l].is_local)
                    g->captured[f->closure_var[l].var_idx + (f->closure_var[l].is_arg ? 0 : b->arg_count)] = 1;
        }
    for (i = 0; i < len; i += l) {
        const uint8_t *p = b->byte_code_buf + i;
        l = jit_opcode[*p].size;
        switch (*p) {
        case OP_get_field: case OP_get_field2: case OP_put_field: case OP_get_length: case OP_get_var: case OP_get_var_undef:
            g->sic += (j->mode[i] & M_SEEN) != 0;
            break;
        case OP_special_object:
            if (p[1] == OP_SPECIAL_OBJECT_MAPPED_ARGUMENTS)
                memset(g->captured, 1, b->arg_count);
            break;
        case OP_make_loc_ref:
            g->captured[b->arg_count + get_u16(p + 5)] = 1;
            break;
        case OP_make_arg_ref:
            g->captured[get_u16(p + 5)] = 1;
            break;
        case OP_eval: case OP_apply_eval:
            memset(g->captured, 1, g->nloc);
            break;
        }
    }
    g->ic = calloc(g->sic + 1, sizeof(js_jit_ic));
    if (g->ic == NULL)
        goto end;
    once(g);
    if (g->far == 2) {
        g->far = 1;
        memset(g->ic, 0, (g->sic + 1) * sizeof(js_jit_ic));
        once(g);
    }
    if (g->fail)
        goto end;
    c->size = g->n * 2;
    c->rt = ctx->rt;
    c->code = code_place(g->c, c->size);
    if (c->code == NULL)
        goto end;
    c->ics = g->ic;
    c->ic_count = g->nic;
    g->ic = NULL;
    for (i = 0; i < len; i++)
        entry[i] = g->label[i] + 1;
    c->next = jit_codes;
    c->prev = &jit_codes;
    if (jit_codes)
        jit_codes->prev = &c->next;
    jit_codes = c;
    jit_memory += c->size;
    if (j->code) {
        if (j->code->active)
            j->code->old = 1;
        else
            code_free(j->code);
    }
    free(j->entry);
    j->code = c;
    j->entry = entry;
    js_jit_stat[0]++;
    js_jit_stat[1] += c->size;
    c = NULL;
    entry = NULL;
    ok = 1;
end:
    js_jit_stat[3] += !ok;
#ifdef JIT_DEBUG
    {
        char buf[64];
        const char *dump = getenv("JIT_DUMP");
        if (dump && js_jit_stat[0] + js_jit_stat[3] == atoi(dump)) {
            FILE *f = fopen("/tmp/jit.bin", "wb");
            fwrite(g->c, 2, g->n, f);
            fclose(f);
            for (i = 0; i < len; i += jit_opcode[b->byte_code_buf[i]].size)
                printf("  %3d op %3d mode %02x depth %d leader %d label %x\n", i, b->byte_code_buf[i],
                       j->mode[i], g->depth[i], g->leader[i], g->label[i] * 2);
        }
        printf("[jit] %d %s:%d %s %d bytecode -> %d, stubs %d, build %d%s, line %d at %d\n",
               js_jit_stat[0] + js_jit_stat[3], JS_AtomGetStr(ctx, buf, sizeof(buf), b->func_name), b->debug.source_len, ok ? "ok" : "FAILED", len, g->n * 2,
               g->nstub, j->builds, g->far ? " far" : "", g->fail, (int)g->pc);
        if (g->fail)
            printf("op %d use %d %d %d %d %d %d sp %d late %d\n", b->byte_code_buf[g->pc], g->use[4], g->use[5], g->use[6], g->use[7], g->use[8], g->use[9], g->sp, g->nlate), printf("open %d fixed %d nref %d n %d last ref %d\n", g->open, g->fixed, g->nref, g->n, g->nref ? g->ref[g->nref - 1].loc : 0);
    }
#endif
    for (i = 0; i < g->nstub; i++)
        free(g->stub[i].ents);
    free(g->stub);
    free(g->ref);
    free(g->c);
    free(g->ic);
    free(g->leader);
    free(g->depth);
    free(g->label);
    free(g->captured);
    free(g->ltype);
    free(g->st);
    free(g->snap);
    free(entry);
    free(c);
    return ok;
}

static int js_jit_run(js_jit_state *st, js_jit_code *c, unsigned entry)
{
    int r;
    c->active++;
    st->leave = js_jit_leave;
    r = js_jit_enter(st, c->code + entry - 1);
    if (--c->active == 0 && c->old)
        code_free(c);
    return r;
}

/* JS_CallInternal() for a translated function */
static no_inline JSValue js_jit_invoke(JSContext *caller_ctx, JSValueConst func_obj, JSValueConst this_obj,
                                       JSValueConst new_target, int argc, JSValue *argv, int flags)
{
    JSRuntime *rt = caller_ctx->rt;
    JSObject *p = JS_VALUE_GET_OBJ(func_obj);
    JSFunctionBytecode *b = p->u.func.function_bytecode;
    JSStackFrame sf;
    JSValue *local, *v, *end, r;
    js_jit_state st;
    int copied = argc < b->arg_count || (flags & JS_CALL_FLAG_COPY_ARGV) ? b->arg_count : 0, i, what;
    size_t size = sizeof(JSValue) * (copied + b->var_count + b->stack_size);

    if (js_poll_interrupts(caller_ctx))
        return JS_EXCEPTION;
    if (js_check_stack_overflow(rt, size))
        return JS_ThrowStackOverflow(caller_ctx);
    v = local = alloca(size);
    sf.arg_buf = argv;
    sf.arg_count = argc;
    if (copied) {
        for (i = 0; i < copied; i++)
            *v++ = i < argc ? JS_DupValue(caller_ctx, argv[i]) : JS_UNDEFINED;
        sf.arg_buf = local;
        sf.arg_count = copied;
    }
    sf.var_buf = v;
    for (end = v + b->var_count; v < end; v++)
        *v = JS_UNDEFINED;
    sf.js_mode = b->js_mode;
    sf.cur_func = (JSValue)func_obj;
    sf.cur_sp = NULL;
    sf.cur_pc = b->byte_code_buf;
    init_list_head(&sf.var_ref_list);
    sf.prev_frame = rt->current_stack_frame;
    rt->current_stack_frame = &sf;

    st.ctx = b->realm;
    st.var_buf = sf.var_buf;
    st.stack_buf = v;
    st.arg_buf = sf.arg_buf;
    st.var_refs = p->u.func.var_refs;
    st.poll = 5000;
    st.sf = &sf;
    st.this_lo = this_obj;
    st.this_hi = this_obj >> 32;
    what = js_jit_run(&st, b->jit->code, b->jit->entry[0]);
    if (what != JIT_RETURN) {
        js_jit_frame f = { &sf, local, argv, &st, what };
        return JS_CallInternal(caller_ctx, func_obj, this_obj, new_target, argc, (JSValue *)&f, JS_CALL_FLAG_JIT);
    }
    r = (uint64_t)st.ret_hi << 32 | st.ret_lo;
    if (unlikely(!list_empty(&sf.var_ref_list)))
        close_var_refs(rt, &sf);
    for (v = local; v < st.sp; v++)
        JS_FreeValueRT(rt, *v);
    rt->current_stack_frame = sf.prev_frame;
    return r;
}

static void js_jit_missed(JSContext *ctx, JSFunctionBytecode *b)
{
    js_jit *j = b->jit;
    js_jit_stat[2]++;
    if (++j->misses >= JIT_MISSES << (j->builds / 3) && j->builds < JIT_BUILDS)
        j->again = 1;
}

static void js_jit_free(JSRuntime *rt, JSFunctionBytecode *b)
{
    js_jit *j = b->jit;
    if (j == NULL)
        return;
    b->jit = NULL;
    if (j->code)
        code_free(j->code);
    free(j->entry);
    free(j->mode);
    free(j);
}

/* the caches hold shapes, which hold prototypes: they would never go */
static void js_jit_gc(JSRuntime *rt)
{
    js_jit_code *c;
    int i;

    for (c = jit_codes; c; c = c->next)
        if (c->rt == rt)
            for (i = 0; i < c->ic_count; i++)
                ic_clear(rt, &c->ics[i]);
}

#pragma pop_macro("malloc")
#pragma pop_macro("realloc")
#pragma pop_macro("free")
