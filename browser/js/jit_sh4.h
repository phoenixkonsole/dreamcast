/*
 * Translator of QuickJS bytecode to SH-4 code: what the interpreter in
 * quickjs.c needs. The rest is jit_sh4.c. (c) 2026 Pascal Papara, MIT licence
 * (as QuickJS).
 */
#ifndef JIT_SH4_H
#define JIT_SH4_H
#if defined(__sh__) && !defined(NO_JIT)
#define JS_JIT 1

struct JSFunctionBytecode;

/* what translated code and the interpreter hand to each other */
typedef struct js_jit_state {
    JSContext *ctx;             /* 0 */
    JSValue *var_buf;           /* 4: R14 */
    JSValue *stack_buf;         /* 8: R12 */
    JSValue *arg_buf;           /* 12: R11 */
    struct JSVarRef **var_refs; /* 16 */
    JSValue *sp;                /* 20: out */
    const uint8_t *pc;          /* 24: out */
    uint32_t ret_lo, ret_hi;    /* 28, 32: out */
    void *leave;                /* 36: the way back, in R0 a JIT_ number */
    uint32_t fpscr_c, fpscr_double; /* 40, 44: as C wants it, as here */
    int poll;                   /* 48: rounds until interrupts are asked for */
    struct JSStackFrame *sf;    /* 52 */
    uint32_t this_lo, this_hi;  /* 56, 60 */
} js_jit_state;

/* JIT_STEP: the interpreter does the instruction at pc, then goes on here.
   JIT_GUESS: the same, and the types were not as expected. */
enum { JIT_STEP, JIT_EXCEPTION, JIT_RETURN, JIT_GUESS };

typedef struct js_jit_code {
    uint16_t *code;
    uint32_t size;
    JSRuntime *rt;
    int active;                 /* calls running in it */
    int old;                    /* to be freed when the last one ends */
    int ic_count;
    struct js_jit_ic *ics;
    struct js_jit_code *next, **prev;       /* all of them */
} js_jit_code;

typedef struct js_jit {
    js_jit_code *code;
    uint16_t *entry;            /* for each byte of bytecode: half word of the code + 1, 0: none */
    uint8_t *mode;              /* for each instruction: which types it met */
    int learned, misses, builds;
    char again, dead;           /* translate anew; not worth it */
} js_jit;

#define JIT_HOT 60              /* calls and rounds of loops before a function is watched */
#define JIT_LEARN 10            /* calls and rounds watched before it is translated */
#define JIT_NEVER 0x7fffffff

/* a call by js_jit_invoke() that goes on in JS_CallInternal() */
#define JS_CALL_FLAG_JIT (1 << 7)
typedef struct js_jit_frame {
    struct JSStackFrame *sf;
    JSValue *local_buf, *argv;
    js_jit_state *st;
    int what;
} js_jit_frame;

static JSValue js_jit_invoke(JSContext *caller_ctx, JSValueConst func_obj, JSValueConst this_obj,
                             JSValueConst new_target, int argc, JSValue *argv, int flags);
static int js_jit_hot(struct JSFunctionBytecode *b);
static int js_jit_new(JSContext *ctx, struct JSFunctionBytecode *b);
static int js_jit_run(js_jit_state *st, js_jit_code *c, unsigned entry);
static void js_jit_look(JSContext *ctx, struct JSFunctionBytecode *b, const uint8_t *pc, JSValue *sp,
                        JSValue *var_buf);
static void js_jit_missed(JSContext *ctx, struct JSFunctionBytecode *b);
static void js_jit_free(JSRuntime *rt, struct JSFunctionBytecode *b);
static void js_jit_gc(JSRuntime *rt);
#endif
#endif
