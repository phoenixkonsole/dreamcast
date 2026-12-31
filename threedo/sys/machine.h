/* The machine as a whole: time, interrupts and who runs when. Takes the place of Opera's opera_3do.c. */
#ifndef MACHINE_H
#define MACHINE_H
#include <stdint.h>
/* Cycles of the ARM in 20.12. cpu_run() runs until cpu_left is used up or cpu_break() was called. */
extern int32_t cpu_left;
extern uint32_t machine_line, machine_fields;
void cpu_run(void);
void machine_sync(void);                       /* brings timers and the clock up to where the ARM is now */
void machine_break(void);
void machine_poll(uint64_t until);     /* the program asks whether something is over that lasts until then */                      /* ends the current run of the ARM early: something wants looking at */
void machine_code_written(uint32_t at, uint32_t bytes); /* memory was filled from outside */
extern void (*machine_line_hook)(uint32_t line);
uint32_t machine_state_size(void), machine_state_save(void *to);  /* between two fields */
int machine_state_load(const void *from, uint32_t n);
#endif
