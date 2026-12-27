/* Atoll Nord: runs the graphs of a mission. The general nodes are here, those that touch the world in demo.c. What comes out of a node waits in a
   queue, so circles do no harm. (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "story.h"
#define NQUEUE 4096
#define PER_FRAME 3000
typedef struct { uint16_t node, port; Val v; } Sig; typedef struct { float t; Val v; int16_t n; uint8_t on, extra; } St;
static const StoryNode *nodes; static StoryInput *inputs; static const StoryInput *given; static const StoryEdge *edges; static uint32_t nnode, ninput, nedge, ntoken; static uint32_t *first; static St *st; static Sig *queue; static uint32_t qin, qout;
static float *tokens; static const float *tokens0; static uint16_t *asks; static uint32_t nask, seed; static uint8_t *wired; static float beat; int story_steps, story_lost;
static float rnd(void) { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) * (1 / 16777216.0f); }
void story_free(void) { free(inputs); free(first); free(st); free(queue); free(tokens); free(asks); free(wired); inputs = NULL; first = NULL; st = NULL; queue = NULL; tokens = NULL; asks = NULL; wired = NULL; nnode = 0; }
int story_use(const StoryNode *n, uint32_t nn, const StoryInput *in, uint32_t ni, const StoryEdge *e, uint32_t ne, const float *tk, uint32_t nt) {
    story_free(); if (nn > 60000 || ni > 200000 || ne > 60000 || nt > 60000) return -1;
    for (uint32_t k = 0; k < nn; k++) if (n[k].kind >= S_KINDS || n[k].first > ni || n[k].nin > ni - n[k].first) return -1;
    for (uint32_t k = 0; k < ni; k++) if (in[k].port >= I_PORTS) return -1;
    for (uint32_t k = 0; k < ne; k++) if (e[k].from >= nn || e[k].to >= nn || e[k].out >= I_PORTS || e[k].in >= I_PORTS || (k && e[k].from < e[k - 1].from)) return -1;
    /* what comes along a wire needs a place in the inputs, too: one more for each wire whose end has none */
    inputs = calloc(ni + ne + 1, sizeof *inputs); first = calloc(nn + 2, sizeof *first); st = calloc(nn + 1, sizeof *st); queue = calloc(NQUEUE, sizeof *queue); tokens = malloc((nt + 1) * sizeof *tokens); wired = calloc(nn + 1, 1);
    uint32_t asking = 0; for (uint32_t k = 0; k < nn; k++) asking += n[k].kind == S_MISSION_GAMETOKEN || n[k].kind == S_TIME_DELAY || n[k].kind == S_TIME_RANDOMDELAY || n[k].kind == S_TIME_TIMER || n[k].kind == S_INTERPOL_FLOAT;
    asks = malloc((asking + 1) * sizeof *asks); if (!inputs || !first || !st || !queue || !tokens || !asks || !wired) { story_free(); return -1; }
    nask = 0; for (uint32_t k = 0; k < nn; k++) if (n[k].kind == S_MISSION_GAMETOKEN || n[k].kind == S_TIME_DELAY || n[k].kind == S_TIME_RANDOMDELAY || n[k].kind == S_TIME_TIMER || n[k].kind == S_INTERPOL_FLOAT) asks[nask++] = (uint16_t)k;
    for (uint32_t k = 0; k < ne; k++) first[e[k].from + 1]++; for (uint32_t k = 0; k < nn; k++) first[k + 1] += first[k];
    for (uint32_t k = 0; k < ne; k++) if (n[e[k].to].kind == S_LOGIC_ALL && e[k].in >= I_IN1 && e[k].in <= I_IN6) wired[e[k].to] |= (uint8_t)(1 << (e[k].in - I_IN1));
    nodes = n; given = in; edges = e; nnode = nn; ninput = ni; nedge = ne; tokens0 = tk; ntoken = nt; return 0;
}
static StoryInput *extra; static uint32_t nextra;        /* behind the written ones: node in .what, value */
static StoryInput *find(uint32_t n, int port) {
    for (uint32_t k = nodes[n].first; k < nodes[n].first + nodes[n].nin; k++) if (inputs[k].port == port) return &inputs[k];
    if (st[n].extra) for (uint32_t k = 0; k < nextra; k++) if (extra[k].what == n && extra[k].port == port) return &extra[k];
    return NULL;
}
float story_number(int n, int port, float other) { const StoryInput *k = find((uint32_t)n, port); return k ? k->what == 2 && k < extra ? (float)k->u.text : k->u.v[0] : other; }
const float *story_vector(int n, int port) { static const float none[3]; const StoryInput *k = find((uint32_t)n, port); return k ? k->u.v : none; }
int story_who(int n, int port) { const int w = (int)story_number(n, port, 0); if (w) return w; return nodes[n].thing >= 0 ? nodes[n].thing + 1 : 0; }
int story_node(int n, StoryNode *out) { if (n < 0 || (uint32_t)n >= nnode) return -1; *out = nodes[n]; return 0; }
static void emit(uint32_t n, int port, Val v) { for (uint32_t e = first[n]; e < first[n + 1]; e++) if (edges[e].out == port) { if (qin - qout >= NQUEUE) { story_lost++; return; } queue[qin++ % NQUEUE] = (Sig){ edges[e].to, edges[e].in, v }; } }
void story_out(int n, int port, float v) { emit((uint32_t)n, port, (Val){ { v, 0, 0 } }); }
static void out(uint32_t n, int port, float v) { emit(n, port, (Val){ { v, 0, 0 } }); }
void story_kind(int kind, int thing, int port, float v) { for (uint32_t n = 0; n < nnode; n++) if (nodes[n].kind == kind && (thing < 0 || nodes[n].thing == thing)) out(n, port, v); }
void story_event(int thing, int port, float v) { for (uint32_t n = 0; n < nnode; n++) if (nodes[n].thing == thing && nodes[n].kind >= S_ENTITY_AREATRIGGER) out(n, port, v); }
static void set_token(uint32_t t, float v) { if (t >= ntoken) return; tokens[t] = v; for (uint32_t k = 0; k < nask; k++) { const uint32_t n = asks[k]; if (nodes[n].kind == S_MISSION_GAMETOKEN && (uint32_t)story_number((int)n, I_TOKEN, 65535) == t) out(n, I_OUT, v); } }
static void places(uint32_t n, int force) {
    St *s = &st[n]; const int who = story_who((int)n, I_ENTITYID); float p[3] = { 0 }, a[3] = { 0 }; if (!who) return;
    world_place(who, p, a); const float dx = p[0] - s->v.v[0], dy = p[1] - s->v.v[1], dz = p[2] - s->v.v[2]; if (!force && dx * dx + dy * dy + dz * dz < .25f) return;
    s->v = (Val){ { p[0], p[1], p[2] } }; emit(n, I_POS, s->v); emit(n, I_FWDDIR, (Val){ { a[0], a[1], a[2] } }); emit(n, I_ROTATE, (Val){ { a[0], a[1], a[2] } });
}
static void arrive(uint32_t n, int port, Val v) {
    St *s = &st[n]; StoryInput *in = find(n, port); if (in) { in->what = in < extra ? 1 : in->what; memcpy(in->u.v, v.v, sizeof v.v); } else { s->extra = 1; extra[nextra].port = (uint16_t)port; extra[nextra].what = (uint16_t)n; memcpy(extra[nextra++].u.v, v.v, sizeof v.v); }
    const int i = (int)n; const float x = v.v[0]; story_steps++;
    switch (nodes[n].kind) {
    case S_LOGIC_ANY: emit(n, I_OUT, v); break;
    case S_LOGIC_ALL: if (port < I_IN1 || port > I_IN6) break; s->n |= (int16_t)(1 << (port - I_IN1)); if ((s->n & wired[n]) == wired[n]) { s->n = 0; emit(n, I_OUT, v); } break;
    case S_LOGIC_ONCE: if (port == I_RESET) s->on = 0; else if (!s->on) { s->on = 1; emit(n, I_OUT, v); } break;
    case S_LOGIC_GATE: if (port == I_OPEN) s->on = 1; else if (port == I_CLOSE) s->on = 0; else if (port == I_IN) emit(n, s->on ? I_OUT : I_CLOSED, v); break;
    case S_LOGIC_BLOCKER: if (port == I_IN && story_number(i, I_BLOCK, 0) == 0) emit(n, I_OUT, v); break;
    case S_LOGIC_INDEXER: if (port >= I_PORT0 && port <= I_PORT6) out(n, I_OUT, (float)(port - I_PORT0)); break;
    case S_LOGIC_MULTIPLEXER: { const int k = (int)story_number(i, I_INDEX, 1); if (k < 0 || k > 6) break; const StoryInput *q = find(n, I_PORT0 + k); if (q && (port == I_INDEX || port == I_PORT0 + k)) emit(n, I_OUT, (Val){ { q->u.v[0], q->u.v[1], q->u.v[2] } }); break; }
    case S_LOGIC_DEMULTIPLEXER: { const int k = (int)story_number(i, I_INDEX, 0); if (port == I_INPUT && k >= 0 && k <= 6) emit(n, I_PORT0 + k, v); break; }
    case S_LOGIC_RANDOMSELECT: {
        if (port != I_IN) break;
        const float a = story_number(i, I_OUTMIN, 1), b = story_number(i, I_OUTMAX, 1); int want = (int)(a + rnd() * (b - a + .999f)), use[6], m = 0; for (int q = 0; q < 6; q++) for (uint32_t e = first[n]; e < first[n + 1]; e++) if (edges[e].out == I_OUT1 + q) { use[m++] = q; break; }
        for (; want > 0 && m > 0; want--) { const int q = (int)(rnd() * (float)m) % m; emit(n, I_OUT1 + use[q], v); use[q] = use[--m]; } break; }
    case S_TIME_DELAY: if (port == I_IN) { s->t = story_number(i, I_DELAY, 1) + 1e-4f; s->on = 1; s->v = v; } break;
    case S_TIME_RANDOMDELAY: if (port == I_IN) { const float a = story_number(i, I_MINDELAY, 1), b = story_number(i, I_MAXDELAY, 2); s->t = a + (b > a ? b - a : 0) * rnd() + 1e-4f; s->on = 1; s->v = v; } break;
    case S_MISSION_SETGAMETOKEN: if (port == I_TRIGGER) { const float q = story_number(i, I_VALUE, 0); set_token((uint32_t)story_number(i, I_TOKEN, 65535), q); out(n, I_OUTVALUE, q); } break;
    case S_MISSION_CHECKGAMETOKEN: if (port == I_TRIGGER) { const uint32_t t = (uint32_t)story_number(i, I_TOKEN, 65535); const float q = t < ntoken ? tokens[t] : 0; out(n, fabsf(q - story_number(i, I_CHECKVALUE, 0)) < 1e-4f ? I_TRUE : I_FALSE, 1); } break;
    case S_MATH_EQUAL: { const int yes = fabsf(story_number(i, I_A, 0) - story_number(i, I_B, 0)) < 1e-5f; out(n, yes ? I_TRUE : I_FALSE, (float)yes); break; }
    case S_MATH_LESS: { const int yes = story_number(i, I_A, 0) < story_number(i, I_B, 0); out(n, yes ? I_TRUE : I_FALSE, (float)yes); break; }
    case S_MATH_ADD: out(n, I_OUT, story_number(i, I_A, 0) + story_number(i, I_B, 0)); break;
    case S_MATH_MUL: out(n, I_OUT, story_number(i, I_A, 0) * story_number(i, I_B, 0)); break;
    case S_MATH_DIV: { const float b = story_number(i, I_B, 0); if (b != 0) out(n, I_OUT, story_number(i, I_A, 0) / b); break; }
    case S_MATH_RANDOM: if (port == I_GENERATE) { const float a = story_number(i, I_MIN, 0), b = story_number(i, I_MAX, 1), r = a + (b - a) * rnd(); out(n, I_OUT, r); out(n, I_OUTROUNDED, floorf(r + .5f)); } break;
    case S_MATH_SETNUMBER: if (port == I_SET) out(n, I_OUT, story_number(i, I_IN, 0)); break;
    case S_MATH_TOBOOLEAN: out(n, I_OUT, port == I_TRUE); break;
    case S_MATH_COUNTER: if (port == I_RESET) s->n = 0; else if (port == I_IN) { const int max = (int)story_number(i, I_MAX, 0); s->n++; if (max > 0 && s->n >= max) s->n = 0; } else break; out(n, I_COUNT, (float)s->n); break;
    case S_STRING_COMPARE: if (story_number(i, I_A, 0) == story_number(i, I_B, 0)) out(n, I_TRUE, 1); else out(n, I_FALSE, 1); break;
    case S_INTERPOL_FLOAT: if (port == I_START) { s->on = 1; s->t = 0; } else if (port == I_STOP) s->on = 0; break;
    case S_VEC3_SUBVEC3: { const float *a = story_vector(i, I_A), *b = story_vector(i, I_B); emit(n, I_OUT, (Val){ { a[0] - b[0], a[1] - b[1], a[2] - b[2] } }); break; }
    case S_VEC3_MAGNITUDEVEC3: out(n, I_LENGTH, sqrtf(v.v[0] * v.v[0] + v.v[1] * v.v[1] + v.v[2] * v.v[2])); break;
    case S_VEC3_FROMVEC3: out(n, I_X, v.v[0]); out(n, I_Y, -v.v[2]); out(n, I_Z, v.v[1]); break;      /* they count upwards with z */
    case S_ENTITY_ENTITYPOS: if (port == I_ENTITYID) places(n, 1); break;
    case S_ENTITY_GETPOS: if (port == I_GET) places(n, 1); break;
    case S_ENTITY_ENTITIESINRANGE: if (port == I_TRIGGER) { float a[3] = { 0 }, b[3] = { 0 }; const int p = (int)story_number(i, I_ENTITY1, 0), q = (int)story_number(i, I_ENTITY2, 0); if (p && q) { world_place(p, a, NULL); world_place(q, b, NULL); const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2], r = story_number(i, I_RANGE, 1); out(n, dx * dx + dy * dy + dz * dz < r * r ? I_TRUE : I_FALSE, 1); } else out(n, I_FALSE, 1); } break;
    default: if (nodes[n].kind) world_arrive(i, nodes[n].kind, nodes[n].thing, port, v.v); (void)x;
    }
}
int story_parts(void *to) {
    if (!nnode) return 0;
    for (uint32_t k = 0; k < NQUEUE; k++) if ((k - qout) % NQUEUE >= qin - qout) memset(&queue[k], 0, sizeof *queue);
    const struct { void *at; uint32_t bytes; const void *was; } p[] = { { inputs, ninput * sizeof *inputs, given }, { inputs + ninput, nedge * sizeof *inputs, NULL }, { st, nnode * sizeof *st, NULL }, { queue, NQUEUE * sizeof *queue, NULL }, { tokens, ntoken * sizeof *tokens, tokens0 }, { &nextra, 4, NULL }, { &qin, 4, NULL }, { &qout, 4, NULL }, { &seed, 4, NULL }, { &beat, 4, NULL } };
    memcpy(to, p, sizeof p); return (int)(sizeof p / sizeof *p);
}
uint32_t story_size(void) { return nnode * 31 + ninput * 17 + nedge * 7 + ntoken; }
void story_start(void) {
    if (!nnode) return;
    memset(st, 0, nnode * sizeof *st); memcpy(inputs, given, ninput * sizeof *inputs); memcpy(tokens, tokens0, ntoken * sizeof *tokens); extra = inputs + ninput; nextra = 0; memset(extra, 0, nedge * sizeof *extra); memset(queue, 0, NQUEUE * sizeof *queue); qin = qout = 0; seed = 99; beat = 0; story_steps = story_lost = 0;
    for (uint32_t n = 0; n < nnode; n++) switch (nodes[n].kind) {
        case S_LOGIC_GATE: st[n].on = story_number((int)n, I_CLOSED, 0) == 0; break;
        case S_GAME_LOCALPLAYER: out(n, I_ENTITYID, WHO_PLAYER); break;
        case S_ENTITY_ENTITYID: out(n, I_ID, (float)(nodes[n].thing + 1)); break;
        case S_ENTITY_ENTITYPOS: places(n, 1); break;
    }
    for (int k = 0; qout != qin && k < 100000; k++) { const Sig q = queue[qout++ % NQUEUE]; arrive(q.node, q.port, q.v); }      /* who is who has to be known before anything starts */
    for (uint32_t n = 0; n < nnode; n++) if (nodes[n].kind == S_START) out(n, I_OUTPUT, 1);
}
void story_frame(float dt) {
    for (uint32_t k = 0; k < nask; k++) {
        const uint32_t n = asks[k]; const int i = (int)n; St *s = &st[n]; switch (nodes[n].kind) {
        case S_TIME_DELAY: case S_TIME_RANDOMDELAY: if (s->on && (s->t -= dt) <= 0) { s->on = 0; emit(n, I_OUT, s->v); } break;
        case S_TIME_TIMER: { if (story_number(i, I_PAUSED, 0) != 0) break; s->t += dt; const float p = story_number(i, I_PERIOD, 1); if (p > 0 && s->t >= p) { s->t = 0; const int a = (int)story_number(i, I_MIN, 0), b = (int)story_number(i, I_MAX, 1), v = a + s->n; s->n = (int16_t)(v >= b ? 0 : s->n + 1); out(n, I_OUT, (float)v); } break; }
        case S_INTERPOL_FLOAT: if (s->on) { const float l = story_number(i, I_TIME, 1), a = story_number(i, I_STARTVALUE, 0), b = story_number(i, I_ENDVALUE, 1); const float t = l > 0 ? fminf(1, (s->t += dt) / l) : 1; out(n, I_VALUE, a + (b - a) * t); if (t >= 1) { s->on = 0; out(n, I_DONE, 1); } } break;
        }
    }
    beat += dt; if (beat > .7f) { beat = 0; for (uint32_t n = 0; n < nnode; n++) if (nodes[n].kind == S_ENTITY_ENTITYPOS) places(n, 0); }
    for (int k = 0; qout != qin && k < PER_FRAME; k++) { const Sig q = queue[qout++ % NQUEUE]; arrive(q.node, q.port, q.v); }
}
