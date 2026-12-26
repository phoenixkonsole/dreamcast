/* What the parts of the Dreamcast layer share. MIT licence. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct { int tris, pt, tr, lost, chip, lists, spent, far; } DC_Stats;
extern DC_Stats dc_stats;
void dc_gl_init(void);
void dc_gl_swap(void);
bool dc_overlay(void);                                  /* the pane that lies over all others */
void dc_fatal(const char *text) __attribute__((noreturn));
/* the archive with the data of the game */
bool dc_pak_init(void);
const char *dc_pak_path(void);
bool dc_pak_find(const char *mac_path, uint32_t *offset, uint32_t *size);
void dc_sound_init(void);
void dc_save_flush(void);
