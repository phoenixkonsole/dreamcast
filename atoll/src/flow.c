/* Atoll Nord: a graph of nodes. What comes out of one goes into a queue and from there into the next, so circles do no harm.
   (c) 2026 Pascal Papara, GPL v3 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "flow.h"
#include "flow_names.h"
typedef struct { uint16_t kind, nin; uint32_t first; } NodeRec; typedef struct { uint16_t port, text; float number; } InputRec; typedef struct { uint16_t from, out, to, in; } EdgeRec;
typedef struct { float v; const char *s; } Value;       /* s NULL: only a number */
typedef struct { uint16_t node, port; Value v; } Signal;
#define NQUEUE 1024
#define NTOKEN 64
#define PER_FRAME 4096
static const NodeRec *nodes; static InputRec *inputs; static const EdgeRec *edges; static const char *texts; static uint32_t nnode, ninput, nedge; static uint32_t *first;
typedef struct { float t, a; int n, on; Value v; } State; static State *states; static Signal queue[NQUEUE]; static uint32_t qin, qout; static FlowOut to; static const char **given; static uint32_t seed = 77;
static struct { char name[48], value[24]; } tokens[NTOKEN]; static int ntoken;
static float rnd(void) { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) * (1 / 16777216.0f); }

void flow_free(void) { free(inputs); free(first); free(states); free(given); inputs = NULL; first = NULL; states = NULL; given = NULL; nnode = 0; }
int flow_use(const void *file, uint32_t size, const FlowOut *out) {
    const uint32_t *h = file; flow_free(); if (size < 20 || memcmp(file, "FLW1", 4)) return -1;
    const uint32_t n = h[1], i = h[2], e = h[3], t = h[4]; if (n > 60000 || i > 60000 || e > 60000 || !t || t > 65535 || size < 20 + 8 * n + 8 * i + 8 * e + t) return -1;
    nodes = (const NodeRec *)(h + 5); const InputRec *in = (const InputRec *)(nodes + n); edges = (const EdgeRec *)(in + i); texts = (const char *)(edges + e); if (texts[t - 1]) return -1;
    for (uint32_t k = 0; k < n; k++) if (nodes[k].kind >= NKIND || nodes[k].first > i || nodes[k].nin > i - nodes[k].first) return -1;
    for (uint32_t k = 0; k < i; k++) if (in[k].port >= NPORT || in[k].text >= t) return -1;
    for (uint32_t k = 0; k < e; k++) if (edges[k].from >= n || edges[k].to >= n || edges[k].out >= NPORT || edges[k].in >= NPORT || (k && edges[k].from < edges[k - 1].from)) return -1;
    inputs = malloc((i + 1) * sizeof *inputs); given = calloc(i + 1, sizeof *given); first = calloc(n + 2, sizeof *first); states = calloc(n + 1, sizeof *states); if (!inputs || !given || !first || !states) { flow_free(); return -1; }
    memcpy(inputs, in, i * sizeof *inputs); for (uint32_t k = 0; k < e; k++) first[edges[k].from + 1]++;
    for (uint32_t k = 0; k < n; k++) first[k + 1] += first[k];
    nnode = n; ninput = i; nedge = e; to = *out; return 0;
}
static int find(uint32_t n, int port) { for (uint32_t k = nodes[n].first; k < nodes[n].first + nodes[n].nin; k++) if (inputs[k].port == port) return (int)k; return -1; }
static float number(uint32_t n, int port, float other) { const int k = find(n, port); return k < 0 ? other : inputs[k].number; }
static const char *string(uint32_t n, int port) { const int k = find(n, port); return k < 0 ? "" : given[k] ? given[k] : texts + inputs[k].text; }
static void emit(uint32_t n, int port, Value v) {
    for (uint32_t e = first[n]; e < first[n + 1]; e++) if (edges[e].out == port) { if (qin - qout >= NQUEUE) return; queue[qin++ % NQUEUE] = (Signal){ edges[e].to, edges[e].in, v }; }
}
static void emit_number(uint32_t n, int port, float v) { emit(n, port, (Value){ v, NULL }); }
static float of(const char *s) { return !strcmp(s, "true") || !strcmp(s, "True") ? 1 : (float)atof(s); }
static int alike(const char *a, const char *b) {         /* "1" and "true" are the same to a token */
    if (!strcmp(a, b)) return 1;
    char *x, *y; const float p = strtof(a, &x), q = strtof(b, &y); const int na = x != a && !*x, nb = y != b && !*y; if (na && nb) return p == q;
    return (na || nb) && (na ? p : q) == (!strcmp(na ? b : a, "true") || !strcmp(na ? b : a, "True") ? 1.f : -1e9f);
}
const char *flow_token(const char *name) { for (int i = 0; i < ntoken; i++) if (!strcmp(tokens[i].name, name)) return tokens[i].value; return ""; }
void flow_set_token(const char *name, const char *value) {
    if (!*name) return;
    int i = 0; while (i < ntoken && strncmp(tokens[i].name, name, sizeof tokens[i].name - 1)) i++;
    if (i == ntoken) { if (ntoken == NTOKEN) return; ntoken++; snprintf(tokens[i].name, sizeof tokens[i].name, "%s", name); }
    snprintf(tokens[i].value, sizeof tokens[i].value, "%s", value); const char *const v = tokens[i].value;
    for (uint32_t n = 0; n < nnode; n++) if (nodes[n].kind == K_MISSION_GAMETOKEN && !strcmp(string(n, P_GAMETOKEN_TOKEN_), name)) emit(n, P_OUT_, (Value){ of(v), v });
    if (to.token) to.token(tokens[i].name, v);
}
static void arrive(uint32_t n, int port, Value v) {
    State *s = &states[n]; const int known = find(n, port); if (known >= 0) { inputs[known].number = v.v; given[known] = v.s; }     /* what comes along a wire replaces what was written there */
    switch (nodes[n].kind) {
    case K_LOGIC_ANY: emit(n, P_OUT_, v); break;
    case K_LOGIC_ALL: { if (port < P_IN1_ || port > P_IN6_) break; s->n |= 1 << (port - P_IN1_); int all = 0; for (uint32_t e = 0; e < nedge; e++) if (edges[e].to == n && edges[e].in >= P_IN1_ && edges[e].in <= P_IN6_) all |= 1 << (edges[e].in - P_IN1_); if ((s->n & all) == all) { s->n = 0; emit(n, P_OUT_, v); } break; }
    case K_LOGIC_ONCE: if (port == P_RESET_) s->on = 0; else if (!s->on) { s->on = 1; emit(n, P_OUT_, v); } break;
    case K_LOGIC_GATE: if (port == P_OPEN_) s->on = 1; else if (port == P_CLOSE_) s->on = 0; else if (port == P_IN_) emit(n, s->on ? P_OUT_ : P_CLOSED_, v); break;
    case K_LOGIC_NOT: emit_number(n, P_OUT_, v.v == 0); break;
    case K_LOGIC_RANDOMSELECT: {
        if (port != P_IN_) break;
        int want = (int)(number(n, P_OUTMIN_, 1) + rnd() * (number(n, P_OUTMAX_, 1) - number(n, P_OUTMIN_, 1) + .999f)), use[6], m = 0; for (int i = 0; i < 6; i++) for (uint32_t e = first[n]; e < first[n + 1]; e++) if (edges[e].out == P_OUT1_ + i) { use[m++] = i; break; }
        for (; want > 0 && m > 0; want--) { const int i = (int)(rnd() * (float)m) % m; emit(n, P_OUT1_ + use[i], v); use[i] = use[--m]; } break; }
    case K_TIME_DELAY: if (port == P_IN_) { s->t = number(n, P_DELAY_, 1) + 1e-4f; s->on = 1; s->v = v; } break;
    case K_TIME_RANDOMDELAY: if (port == P_IN_) { const float a = number(n, P_MINDELAY_, 1), b = number(n, P_MAXDELAY_, 2); s->t = a + (b - a) * rnd() + 1e-4f; s->on = 1; s->v = v; } break;
    case K_MISSION_SETGAMETOKEN: if (port == P_TRIGGER_) { const char *c = string(n, P_VALUE_); char b[24]; const int k = find(n, P_VALUE_); if (k >= 0 && !given[k] && !*c) { snprintf(b, sizeof b, "%g", (double)inputs[k].number); c = b; } flow_set_token(string(n, P_GAMETOKEN_TOKEN_), c); emit_number(n, P_OUTVALUE_, of(c)); } break;
    case K_MISSION_CHECKGAMETOKEN: if (port == P_TRIGGER_) { const char *c = flow_token(string(n, P_GAMETOKEN_TOKEN_)); emit_number(n, alike(*c ? c : "0", string(n, P_CHECKVALUE_)) ? P_TRUE_ : P_FALSE_, 1); } break;
    case K_MATH_EQUAL: { const int yes = fabsf(number(n, P_A_, 0) - number(n, P_B_, 0)) < 1e-5f; emit_number(n, yes ? P_TRUE_ : P_FALSE_, (float)yes); break; }
    case K_MATH_LESS: { const int yes = number(n, P_A_, 0) < number(n, P_B_, 0); emit_number(n, yes ? P_TRUE_ : P_FALSE_, (float)yes); break; }
    case K_MATH_ADD: emit_number(n, P_OUT_, number(n, P_A_, 0) + number(n, P_B_, 0)); break;
    case K_MATH_SETNUMBER: if (port == P_SET_) emit_number(n, P_OUT_, number(n, P_IN_, 0)); break;
    case K_MATH_TOBOOLEAN: emit_number(n, P_OUT_, port == P_TRUE_); break;
    case K_MATH_COUNTER: if (port == P_RESET_) s->n = 0; else if (port == P_IN_) { const int max = (int)number(n, P_MAX_, 0); s->n++; if (max > 0 && s->n >= max) s->n = 0; } else break; emit_number(n, P_COUNT_, (float)s->n); break;
    case K_INTERPOL_FLOAT: if (port == P_START_) { s->on = 1; s->t = 0; } else if (port == P_STOP_) s->on = 0; break;
    case K_HUD_OVERLAYMSG: if (port == P_SHOW_ && to.message) { const char *c = string(n, P_MESSAGE_); if (*c) to.message(c, number(n, P_TIMEOUT_, 4)); } break;
    case K_ATOLL_WAKE: if (port == P_TRIGGER_ && to.wake) to.wake((int)number(n, P_MAST_, 0) - 1); break;
    case K_ATOLL_PULSES: if (port == P_TRIGGER_ && to.pulses) to.pulses((int)number(n, P_VALUE_, 1)); break;
    }
}
void flow_start(void) {
    if (!nnode) return;
    memset(states, 0, nnode * sizeof *states); memset(given, 0, (ninput + 1) * sizeof *given); memcpy(inputs, nodes + nnode, ninput * sizeof *inputs); qin = qout = 0; ntoken = 0; seed = 77;
    for (uint32_t n = 0; n < nnode; n++) { if (nodes[n].kind == K_LOGIC_GATE) states[n].on = number(n, P_CLOSED_, 0) == 0; if (nodes[n].kind == K_START && number(n, P_INGAME_, 1) != 0) emit_number(n, P_OUTPUT_, 1); }
}
void flow_frame(float dt) {
    for (uint32_t n = 0; n < nnode; n++) {
        State *s = &states[n]; switch (nodes[n].kind) {
        case K_TIME_DELAY: case K_TIME_RANDOMDELAY: if (s->on && (s->t -= dt) <= 0) { s->on = 0; emit(n, P_OUT_, s->v); } break;
        case K_TIME_TIMER: { if (number(n, P_PAUSED_, 0) != 0) break; s->t += dt; const float p = number(n, P_PERIOD_, 1); if (p > 0 && s->t >= p) { s->t = 0; const int a = (int)number(n, P_MIN_, 0), b = (int)number(n, P_MAX_, 1), v = a + s->n; s->n = v >= b ? 0 : s->n + 1; emit_number(n, P_OUT_, (float)v); } break; }
        case K_INTERPOL_FLOAT: if (s->on) { const float l = number(n, P_TIME_, 1), k = l > 0 ? fminf(1, (s->t += dt) / l) : 1, a = number(n, P_STARTVALUE_, 0), b = number(n, P_ENDVALUE_, 1); emit_number(n, P_VALUE_, a + (b - a) * k); if (k >= 1) { s->on = 0; emit_number(n, P_DONE_, 1); } } break;
        }
    }
    for (int k = 0; qout != qin && k < PER_FRAME; k++) { const Signal q = queue[qout++ % NQUEUE]; arrive(q.node, q.port, q.v); }
}
void flow_mast(int which, int freed, int total) { for (uint32_t n = 0; n < nnode; n++) if (nodes[n].kind == K_ATOLL_MAST) { emit_number(n, P_MAST_, (float)which + 1); emit_number(n, P_TOTAL_, (float)total); emit_number(n, P_FREED_, (float)freed); } }
void flow_kill(void) { for (uint32_t n = 0; n < nnode; n++) if (nodes[n].kind == K_ATOLL_KILL) emit_number(n, P_OUT_, 1); }
