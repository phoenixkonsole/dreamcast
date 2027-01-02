/* What the parts of the emulator know of each other. Part of the PlayStation emulator, GPL v2 or later. */
#pragma once
#include <stdint.h>
#define FAST_BOOT_AT 0xBFC06B48   /* in OpenBIOS, behind the setup of the kernel */
#define BIOS_HALT 0x1FC05B20         /* there OpenBIOS stays after an exception that nobody handles */
int playstation_boot(void);
void playstation_ended(void);                 /* the program has crashed or has jumped into nowhere */
void playstation_clock(unsigned scale);       /* 1024: as fast as the PlayStation */
uint32_t idle_loop(uint32_t *gpr, uint32_t pc, uint32_t left, uint32_t cycles_per_op);
#define SLICE 8192                /* cycles until the emulator looks again whether the program only waits */
void wild_init(void);                         /* wild.c: after the memory is mapped with the MMU */
