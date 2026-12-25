// Start, clock and exit on the Dreamcast.
#include <cstdio>
#include <cstdlib>
#include <malloc.h>

#include <kos.h>
#include <arch/timer.h>
#include <dc/fs_iso9660.h>

#include "log.h"
#include "port.h"

KOS_INIT_FLAGS(INIT_DEFAULT | INIT_NO_DCLOAD);

extern int d3_main(int argc, char **argv);
extern unsigned pack_BytesRead;

const char *port_GameDir() { return "/cd"; }
int64_t port_TimeUS() { return timer_us_gettime64(); }
void port_SleepMS(int ms) {
  if (ms > 0)
    thd_sleep(ms);
  else
    thd_pass();
}
void port_Init() {
  dbgio_dev_select("serial");
  printf("[D3] start\n");
}
void port_Exit() {
  printf("[D3] exit\n");
  arch_menu();
  for (;;)
    ;
}

// Once per picture: every few seconds a line for the test log.
void dc_Frame() {
  static int frames, lastFrames;
  static int64_t last;
  frames++;
  const int64_t now = port_TimeUS();
  if (now - last < 5000000)
    return;
  const struct mallinfo m = mallinfo();
  extern char _end;
  const unsigned top = (unsigned)sbrk(0);
  printf("[D3] frame %d, %d.%d fps, heap %d KB used, %d KB free, texture memory %d KB free, disc %u KB\n", frames,
         (int)((frames - lastFrames) * 1000000LL / (now - last)),
         (int)((frames - lastFrames) * 10000000LL / (now - last) % 10), m.uordblks / 1024,
         (int)((0x8d000000 - 65536 - top) + m.fordblks) / 1024, (int)(pvr_mem_available() / 1024),
         pack_BytesRead / 1024);
  last = now;
  lastFrames = frames;
}

static void *Run(void *) { return (void *)(intptr_t)d3_main(0, nullptr); }

int main() {
  kthread_attr_t attr = {};
  attr.stack_size = 192 * 1024;
  attr.label = "descent3";
  if (kthread_t *t = thd_create_ex(&attr, Run, nullptr))
    thd_join(t, nullptr);
  port_Exit();
}

extern "C" int utime(const char *, const void *) { return -1; }
