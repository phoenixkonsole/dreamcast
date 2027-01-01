/* The machine as a whole: time, interrupts and who runs when. Takes the place of Opera's opera_3do.c. */
#ifndef MACHINE_H
#define MACHINE_H
#include <stdint.h>
/* Cycles of the ARM in 20.12. cpu_run() runs until cpu_left is used up or cpu_break() was called. */
extern int32_t cpu_left;
extern uint32_t machine_line, machine_fields;
extern int machine_clock;                      /* how much of its time the ARM gets, in 256ths: less when the host is too slow. Everything else keeps its pace */
void cpu_run(void);
void machine_sync(void);                       /* brings timers and the clock up to where the ARM is now */
void machine_break(void);
void machine_poll(uint64_t until);     /* the program asks whether something is over that lasts until then */                      /* ends the current run of the ARM early: something wants looking at */
void machine_code_written(uint32_t at, uint32_t bytes); /* memory was filled from outside */
void machine_disc_block(uint8_t *block, uint32_t bytes);          /* was read from the disc */
extern void (*machine_line_hook)(uint32_t line);
uint32_t machine_state_size(void), machine_state_save(void *to);  /* between two fields */
int machine_state_load(const void *from, uint32_t n);
#endif
/* Pictures left out when the Dreamcast is behind: see machine.c. */
extern int picture_late, pictures_left_out, marks_seen[3];                    /* the host sets the first: how many fields it is behind */
void picture_page(uint32_t page, int from, int whole);         /* 2 KB of the video memory were filled, or copied from another page */
int picture_left_out(uint32_t base, int x0, int y0, int x1, int y1);        /* a cel goes to this place of this buffer: leave it out? */
void picture_settle(void);                                     /* the marks out of the pictures */
int picture_shown(uint32_t base, int first, int width);                              /* 0: what this buffer holds was left out, keep the last picture */
