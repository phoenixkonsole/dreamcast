/* Atoll Nord: Lua 5.1 with a limit for memory and time. What scripts find there is written in content/compat.lua.
   (c) 2026 Pascal Papara, GPL v3 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "script.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#ifndef MOST
#define MOST ((3 << 20) / 4 * sizeof(void *))            /* bytes for all scripts; on a PC everything is twice as big */
#endif
#define LONG 200000                                      /* steps for one call from outside */
typedef struct { char name[96]; uint32_t at, size; } FileRec;
static lua_State *L; static size_t used; static const uint8_t *all; static const FileRec *files; static uint32_t nfile; static ScriptOut to;
static void *room(void *u, void *p, size_t old, size_t new_) {
    (void)u; if (!new_) { free(p); used -= p ? old : 0; return NULL; }
    const size_t was = p ? old : 0; if (new_ > was && used + new_ - was > MOST) return NULL;
    void *q = realloc(p, new_); if (q) used += new_ - was; return q;
}
static void too_long(lua_State *l, lua_Debug *d) { (void)d; lua_sethook(l, too_long, LUA_MASKCOUNT, 1); luaL_error(l, "runs for too long"); }       /* from now on at every step, so that no pcall of the script holds it up */
static int l_log(lua_State *l) { if (to.log) to.log(luaL_checkstring(l, 1)); return 0; }
static int l_message(lua_State *l) { const char *a = luaL_checkstring(l, 1); if (to.message) to.message(a, luaL_optstring(l, 2, a), (float)luaL_optnumber(l, 3, 4)); return 0; }
static int l_wake(lua_State *l) { if (to.wake) to.wake(luaL_optint(l, 1, -1)); return 0; }
static int l_ground(lua_State *l) { lua_pushnumber(l, land.height ? ground((float)luaL_checknumber(l, 1), land.size - (float)luaL_checknumber(l, 2)) : 0); return 1; }     /* y to the north, as scripts expect it */
static int l_player(lua_State *l) { lua_pushnumber(l, g.x); lua_pushnumber(l, land.size - g.z); lua_pushnumber(l, g.y); return 3; }
static int l_output(lua_State *l) { char b[128]; snprintf(b, sizeof b, "%s.%s", luaL_checkstring(l, 1), luaL_checkstring(l, 2)); if (to.log) to.log(b); return 0; }
static int l_load(lua_State *l) {                        /* text only: compiled Lua could break out */
    const char *n = luaL_checkstring(l, 1); for (uint32_t i = 0; i < nfile; i++) if (!strncmp(files[i].name, n, 96)) { const char *t = (const char *)all + files[i].at; if (t[0] == LUA_SIGNATURE[0]) return luaL_error(l, "%s: compiled", n); if (luaL_loadbuffer(l, t, files[i].size, lua_pushfstring(l, "=%s", n))) { lua_pushnil(l); lua_insert(l, -2); return 2; } return 1; }
    lua_pushnil(l); lua_pushfstring(l, "%s: not on the disc", n); return 2;
}
static int call(int nargs, int nres) { lua_sethook(L, too_long, LUA_MASKCOUNT, LONG); const int bad = lua_pcall(L, nargs, nres, 0); lua_sethook(L, NULL, 0, 0); if (bad) { const char *s = lua_tostring(L, -1); if (to.log) to.log(s ? s : "error"); lua_pop(L, 1); lua_gc(L, LUA_GCCOLLECT, 0); } return bad; }
static int method(const char *f) { lua_getglobal(L, "Atoll"); if (!lua_istable(L, -1)) { lua_pop(L, 1); return -1; } lua_pushstring(L, f); lua_rawget(L, -2); lua_remove(L, -2); if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return -1; } return 0; }
void script_stop(void) { if (L) lua_close(L); L = NULL; }
int script_kbytes(void) { return (int)(used >> 10); }
static int setup(lua_State *l) {                         /* only what cannot leave the machine: no io, os, debug, package */
    static const luaL_Reg libs[] = { { "", luaopen_base }, { "table", luaopen_table }, { "string", luaopen_string }, { "math", luaopen_math }, { NULL, NULL } }; for (const luaL_Reg *r = libs; r->func; r++) { lua_pushcfunction(l, r->func); lua_pushstring(l, r->name); lua_call(l, 1, 0); }
    static const char *const off[] = { "dofile", "loadfile", "load", "loadstring", "print", "coroutine", NULL }; for (int i = 0; off[i]; i++) { lua_pushnil(l); lua_setglobal(l, off[i]); }
    static const luaL_Reg own[] = { { "log", l_log }, { "message", l_message }, { "wake", l_wake }, { "ground", l_ground }, { "player", l_player }, { "output", l_output }, { "load", l_load }, { NULL, NULL } }; lua_newtable(l); for (const luaL_Reg *r = own; r->func; r++) { lua_pushcfunction(l, r->func); lua_setfield(l, -2, r->name); } lua_setglobal(l, "Atoll"); return 0;
}
static int run_here(const char *path) { lua_pushcfunction(L, l_load); lua_pushstring(L, path); if (call(1, 2)) return -1; if (lua_isfunction(L, -2)) { lua_pop(L, 1); return call(0, 0); } if (to.log && lua_isstring(L, -1)) to.log(lua_tostring(L, -1)); lua_pop(L, 2); return -1; }
int script_start(const void *file, uint32_t size, const ScriptOut *out) {
    script_stop(); all = file; to = *out; if (size < 8 || memcmp(file, "SCR1", 4)) return -1;
    nfile = ((const uint32_t *)file)[1]; files = (const FileRec *)(all + 8); if (nfile > (size - 8) / sizeof(FileRec)) return -1;
    for (uint32_t i = 0; i < nfile; i++) if (files[i].at > size || files[i].size >= size - files[i].at || files[i].name[95]) return -1;
    used = 0; L = lua_newstate(room, NULL); if (!L) return -1;
    if (lua_cpcall(L, setup, NULL)) { if (to.log) to.log(lua_tostring(L, -1) ? lua_tostring(L, -1) : "no room"); script_stop(); return -1; }
    if (run_here("atoll/compat.lua")) { script_stop(); return -1; }
    run_here("atoll/main.lua"); return 0;
}
int script_run(const char *path) { return L ? run_here(path) : -1; }
int script_spawn(const char *name) { if (!L || method("spawn")) return -1; lua_pushstring(L, name); if (call(1, 1)) return -1; const int ok = lua_istable(L, -1); lua_pop(L, 1); return ok ? 0 : -1; }
void script_frame(float dt) { if (!L || method("frame")) return; lua_pushnumber(L, dt); if (!call(1, 0)) lua_gc(L, LUA_GCSTEP, 2); }
void script_event(const char *name, const char *a, const char *b) { if (!L || method("event")) return; lua_pushstring(L, name); if (a) lua_pushstring(L, a); else lua_pushnil(L); if (b) lua_pushstring(L, b); else lua_pushnil(L); call(3, 0); }
