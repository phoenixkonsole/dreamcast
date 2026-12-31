/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Bloom!
 *
 * Copyright (C) 2024 Paul Cercueil <paul@crapouillou.net>
 */

#ifndef __BLOOM_EMU_H
#define __BLOOM_EMU_H

#include <sys/cdefs.h>
__BEGIN_DECLS

#include "bloom-config.h"

#undef likely
#define likely(x) __predict_true(!!(x))
#undef unlikely
#define unlikely(x) __predict_false(!!(x))

#define SCREEN_WIDTH	((WITH_480P ? 640 : 320) << WITH_FSAA)
#define SCREEN_HEIGHT	(WITH_480P ? 480 : 240)

struct maple_device;

extern _Bool started;
extern unsigned int screen_bpp;

_Bool runMenu(void);

void plugin_call_rearmed_cbs(void);

_Bool emu_check_cd(const char *path);

void ide_init(void);
void ide_shutdown(void);

void sdcard_init(void);
void sdcard_shutdown(void);

void mcd_fs_init(void);
void mcd_fs_shutdown(void);
void mcd_fs_hotplug_vmu(struct maple_device *dev);

void input_init(void);
void input_shutdown(void);

_Bool load_bios(int fd);

/* Copy 32 bytes from src to dst. Both must be aligned to 32 bytes. */
void copy32(void *dst, const void *src);

__END_DECLS
#define FAST_BOOT_AT 0xBFC06B48   /* in OpenBIOS, behind the setup of the kernel */
#define BIOS_HALT 0x1FC05B20         /* there OpenBIOS stays after an exception that nobody handles */
int playstation_boot(void);
void playstation_ended(void);                 /* the program has crashed or has jumped into nowhere */
void playstation_clock(unsigned scale);       /* 1024: as fast as the PlayStation */
uint32_t idle_loop(uint32_t *gpr, uint32_t pc, uint32_t left, uint32_t cycles_per_op);
#define SLICE 8192                /* cycles until the emulator looks again whether the program only waits */

#endif /* __BLOOM_EMU_H */
