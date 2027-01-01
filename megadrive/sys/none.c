/* stands in for the additions that are not there yet */
#include "md.h"
__attribute__((weak)) int cd_init(void) { return -1; }
__attribute__((weak)) void cd_reset(void) { }
__attribute__((weak)) void cd_line(int c) { }
__attribute__((weak)) u32 cd_main_read(u32 a) { return 0xFF; }
__attribute__((weak)) void cd_main_write(u32 a, u32 v, int s) { }
__attribute__((weak)) void mars_show(void) { }
__attribute__((weak)) int mars_init(void) { return -1; }
__attribute__((weak)) void mars_reset(void) { }
__attribute__((weak)) void mars_line(int l) { }
__attribute__((weak)) void mars_vblank(int on) { }
__attribute__((weak)) u32 mars_main_read(u32 a, int s) { return 0xFFFF; }
__attribute__((weak)) int mars_main_write(u32 a, u32 v, int s) { return 0; }
#include "mars.h"
__attribute__((weak)) s16 pwm_buf[PWM_MOST * 2]; __attribute__((weak)) int pwm_count, pwm_rate;
__attribute__((weak)) void mars_vectors(void) { }
