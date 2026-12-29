/* (c) 2026 Pascal Papara, MIT licence as QuickJS */
#ifndef ENGINE_H
#define ENGINE_H
#include <stdbool.h>
#include "quickjs.h"

JSRuntime *js_engine_new(void);
/* frees everything the runtime has, without running finalizers */
void js_engine_drop(JSRuntime *rt);
size_t js_engine_memory(JSRuntime *rt);
void js_engine_jit(bool on);
void js_engine_tell(JSRuntime *rt);     /* prints memory and what the JIT did */
/* V is an object without own properties that nobody else has */
int js_engine_only_ref(JSValueConst v);
#endif
