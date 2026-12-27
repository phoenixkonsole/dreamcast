/* Tools, scenery, graphs and scripts on a PC. logic DATA [SCRIPTS.BIN [LOGIC.BIN]]: tries all scripts in the second, or runs the third. (c) 2026 Pascal Papara, GPL v3 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/flow.h"
#include "../src/game.h"
#include "../src/script.h"
static char said[256], logged[256], token[64]; static int woken, pulses, nlog;
static void message(const char *s, float t) { (void)t; snprintf(said, sizeof said, "%s", s); }
static void message2(const char *a, const char *b, float t) { (void)b; message(a, t); }
static void on_token(const char *n, const char *v) { snprintf(token, sizeof token, "%s=%s", n, v); script_event("token", n, v); }
static void wake(int m) { (void)m; woken++; } static void more(int n) { pulses += n; } static void note(const char *s) { nlog++; snprintf(logged, sizeof logged, "%s", s); if (getenv("LOG")) fprintf(stderr, "%s\n", s); }
static void *load(const char *d, const char *n, uint32_t *size) { char p[512]; snprintf(p, sizeof p, "%s%s%s", d, *n ? "/" : "", n); FILE *f = fopen(p, "rb"); assert(f); fseek(f, 0, SEEK_END); *size = (uint32_t)ftell(f); rewind(f); void *b = malloc(*size); assert(fread(b, 1, *size, f) == *size); fclose(f); return b; }
static void run(float s) { for (; s > 0; s -= .05f) { flow_frame(.05f); script_frame(.05f); } }
int main(int argc, char **argv) {
    const ScriptOut so = { message2, wake, note }; const FlowOut fo = { message, on_token, wake, more }; uint32_t n; void *b; assert(argc > 1);
    void *isl = load(argv[1], "ISLAND0.BIN", &n); assert(!island_use(isl, n));
    if (argc > 3) {                                      /* any graph, for two minutes, with everything it can hear */
        b = load(argv[3], "", &n); assert(!flow_use(b, n, &fo)); flow_start(); for (int i = 0; i < 120; i++) { flow_mast(i % 5, i % 6, 5); flow_kill(); flow_set_token("x", i & 1 ? "true" : "0"); run(1); } printf("graph: %u nodes, last message \"%.60s\", last token %s\n", ((uint32_t *)b)[1], said, token); flow_free(); free(b); free(isl); return 0;
    }
    if (argc > 2) {                                      /* how many of these scripts run */
        b = load(argv[2], "", &n); const uint32_t count = ((uint32_t *)b)[1]; int ran = 0; assert(!script_start(b, n, &so));
        for (uint32_t i = 0; i < count; i++) { const char *p = (char *)b + 8 + 104 * i; if (!strncmp(p, "atoll/", 6)) { ran++; continue; } if (script_run(p)) printf("  %s\n", logged); else ran++; }
        printf("scripts: %d of %u run, %d KB\n", ran, count, script_kbytes()); run(2); script_stop(); free(b); free(isl); return 0;
    }
    b = load(argv[1], "TOOLS.BIN", &n); assert(tools_use(b, n - 1) < 0 && !tools_use(b, n) && ntool >= 3 && tools[1].shots == 8 && tools[2].damage == 65 && !tools[2].automatic); free(b);
    const float radius[3] = { 1, 2, 3 }; props_place(radius, 3); assert(nprop > 10); for (int i = 0; i < nprop; i++) { assert(props[i].y > 0); for (int k = 0; k < i; k++) { const float x = props[i].x - props[k].x, z = props[i].z - props[k].z, r = props[i].r + props[k].r; assert(x * x + z * z > r * r); } }
    game_start(0); Pad p = { 0 }; p.next = 1; game_frame(&p, .03f); assert(g.tool == 1 && g.events & E_TOOL); p.next = 0; for (int i = 0; i < 30; i++) game_frame(&p, .03f);
    p.fire = 1; for (int i = 0; i < 100; i++) game_frame(&p, .03f); assert(g.clip[1] == 5); p.fire = 0; game_frame(&p, .03f); p.fire = 1; game_frame(&p, .03f); assert(g.clip[1] == 4);      /* one shot for one pull */

    uint32_t sn; void *sb = load(argv[1], "SCRIPTS.BIN", &sn); assert(script_start(sb, sn / 2, &so) < 0); assert(!script_start(sb, sn, &so) && !nlog); b = load(argv[1], "LOGIC.BIN", &n);
    for (uint32_t k = 0; k < n; k += 7) assert(flow_use(b, k, &fo) < 0);
    assert(!flow_use(b, n, &fo)); flow_start(); run(1); assert(!*said && !woken);
    flow_mast(0, 1, 5); run(1); assert(!*said); flow_mast(1, 2, 5); run(1); assert(strstr(said, "Two masts") && !woken); run(4); assert(woken == 1);
    flow_mast(1, 2, 5); run(5); assert(woken == 1);       /* only once */
    flow_mast(3, 4, 5); run(.2f); assert(!strcmp(token, "atoll.last=1") && !strcmp(flow_token("atoll.last"), "1") && strstr(said, "Last mast")); run(7); assert(woken == 2);
    for (int i = 0; i < 8; i++) flow_kill(); run(.2f); assert(!pulses); flow_kill(); run(.2f); assert(pulses == 1 && strstr(said, "pulse cell")); for (int i = 0; i < 10; i++) flow_kill(); run(.2f); assert(pulses == 2);
    script_event("tool", "Riveter", NULL); assert(strstr(said, "strong up close")); assert(!nlog); flow_free(); free(b);

    /* a script that never ends, one that wants everything, one that looks for the way out, and an entity */
    static const char *const text[][2] = { { "atoll/compat.lua", NULL }, { "a.lua", "while true do pcall(function() while true do end end) end" }, { "b.lua", "local t = {} while true do t[#t + 1] = string.rep('x', 10000) .. #t end" }, { "c.lua", "assert(not io and not os and not debug and not require and not loadstring)" },
        { "lamp.lua", "Lamp = { Properties = { deep = { n = 1 } }, Server = {}, Client = {} } function Lamp:OnInit() self.n = 0; self.Properties.deep.n = 5; self:Activate(1); self:SetTimer(1, 500); AI.Whatever(1); Script.ReloadScript('Scripts/other.lua') end function Lamp.Server:OnUpdate(dt) self.n = self.n + 1 if self.n == 20 then System.Log('twenty ' .. self:GetState()) end end function Lamp:OnTimer() self:GotoState('Lit') end Lamp.Lit = { OnBeginState = function(self) Atoll.message('lit ' .. Lamp.Properties.deep.n) end }" } };
    static uint8_t file[65536]; memset(file, 0, sizeof file); memcpy(file, "SCR1", 4); ((uint32_t *)file)[1] = 5; uint32_t at = 8 + 5 * 104; const uint8_t *cs = sb; const uint32_t *c0 = (const uint32_t *)(cs + 8 + 96);
    for (int i = 0; i < 5; i++) { uint8_t *r = file + 8 + 104 * i; strcpy((char *)r, text[i][0]); const uint32_t l = i ? (uint32_t)strlen(text[i][1]) : c0[1]; memcpy(file + at, i ? (const void *)text[i][1] : cs + c0[0], l); memcpy(r + 96, &at, 4); memcpy(r + 100, &l, 4); at += l + 1; }
    assert(!script_start(file, at, &so)); assert(script_run("a.lua") && strstr(logged, "too long")); assert(script_run("b.lua") && strstr(logged, "memory")); assert(!script_run("c.lua")); assert(!script_run("lamp.lua")); assert(!script_spawn("Lamp") && script_spawn("Nothing"));
    run(.45f); assert(!strstr(said, "lit")); run(.2f); assert(!strcmp(said, "lit 1")); run(1); assert(!strcmp(logged, "twenty Lit")); script_stop(); assert(script_kbytes() == 0); free(sb); free(isl); puts("logic: good"); return 0;
}
