/* Atoll Nord: Lua 5.1 with a limit for memory and time. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_SCRIPT_H
#define ATOLL_SCRIPT_H
#include <stdint.h>
typedef struct { void (*message)(const char *en, const char *de, float time); void (*wake)(int mast); void (*log)(const char *text); } ScriptOut;
int  script_start(const void *file, uint32_t size, const ScriptOut *out);        /* 0: runs; the file stays in use */
void script_stop(void);
void script_frame(float dt);
void script_event(const char *name, const char *a, const char *b);      /* a, b may be NULL */
int  script_kbytes(void);
int  script_run(const char *path);                       /* 0: ran without an error */
int  script_spawn(const char *name);                     /* 0: an entity of this class exists now */
#endif
