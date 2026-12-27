/* Atoll Nord: runs the graphs of tools/atoll/flow.py. (c) 2026 Pascal Papara, GPL v3 */
#ifndef ATOLL_FLOW_H
#define ATOLL_FLOW_H
#include <stdint.h>
typedef struct { void (*message)(const char *text, float time); void (*token)(const char *name, const char *value); void (*wake)(int mast); void (*pulses)(int n); } FlowOut;
int  flow_use(const void *file, uint32_t size, const FlowOut *out);     /* 0: usable; the file stays in use */
void flow_start(void);
void flow_frame(float dt);
void flow_mast(int which, int freed, int total);
void flow_kill(void);
const char *flow_token(const char *name);
void flow_set_token(const char *name, const char *value);
void flow_free(void);
#endif
