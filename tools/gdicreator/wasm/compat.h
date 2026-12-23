/*
 * Doom 3 Dreamcast port - what WASI lacks for the script compiler build
 * (tools/gdicreator/wasm/Makefile). Force-included into every engine file.
 *
 * Licensed under the GPL v3 like the engine it belongs to.
 */
#ifndef DC_WASM_COMPAT_H
#define DC_WASM_COMPAT_H

#include <stddef.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

#if defined( DC_TDM ) && defined( __cplusplus )
// before idlib turns strcmp and others into macros
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <ctime>
#include <functional>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stack>
#include <stdexcept>
#include <string>
#include <vector>
#endif

#ifdef __cplusplus
extern "C" {
#endif

struct mallinfo2 { size_t arena, hblkhd, uordblks, fordblks; };
static inline struct mallinfo2 mallinfo2( void ) { struct mallinfo2 m = { 0, 0, 0, 0 }; return m; }
static inline void malloc_stats( void ) {}

static inline int fork( void ) { return -1; }
static inline int execl( const char *path, const char *arg, ... ) { return -1; }

#ifndef SA_NODEFER
#define SA_NODEFER 0
struct sigaction { void ( *sa_handler )( int ); void ( *sa_sigaction )( int, void *, void * ); int sa_mask, sa_flags; };
static inline int sigaction( int sig, const struct sigaction *act, struct sigaction *old ) { return 0; }
static inline int sigemptyset( int *set ) { return 0; }
#endif

#ifdef __cplusplus
}
#endif
#endif
