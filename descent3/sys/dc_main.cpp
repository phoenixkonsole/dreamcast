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
extern void dc_SaveInit();
extern void dc_SaveFrame(bool now);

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
  dc_SaveInit();
}
void port_Exit() {
  dc_SaveFrame(true);
  printf("[D3] exit\n");
  arch_menu();
  for (;;)
    ;
}

int port_FreeMemory() {
  return 0x8d000000 - 65536 - (unsigned)sbrk(0) + mallinfo().fordblks;
}

extern int test_Start(char **argv, int max);
extern void test_Frame();

extern int gr_Waiting, gr_Lost;

// Once per picture: every few seconds a line for the test log.
void dc_Frame() {
  dc_SaveFrame(false);
  test_Frame();
  static int frames, lastFrames;
  static int64_t last;
  frames++;
  const int64_t now = port_TimeUS();
  if (now - last < 5000000)
    return;
  printf("[D3] frame %d, %d.%d fps, heap %d KB used, %d KB free, texture memory %d KB free, disc %u KB, "
         "%d KB of polygons wait, %d lost\n", frames,
         (int)((frames - lastFrames) * 1000000LL / (now - last)),
         (int)((frames - lastFrames) * 10000000LL / (now - last) % 10), mallinfo().uordblks / 1024,
         port_FreeMemory() / 1024, (int)(pvr_mem_available() / 1024),
         pack_BytesRead / 1024, gr_Waiting / 1024, gr_Lost);
  last = now;
  lastFrames = frames;
}

static void *Run(void *) {
  static char *argv[16];
  const int argc = test_Start(argv, 15);
  if (!argc)
    dbgio_disable(); // the serial port is slow
  return (void *)(intptr_t)d3_main(argc, argv);
}

int main() {
  kthread_attr_t attr = {};
  attr.stack_size = 192 * 1024;
  attr.label = "descent3";
  if (kthread_t *t = thd_create_ex(&attr, Run, nullptr))
    thd_join(t, nullptr);
  port_Exit();
}

extern "C" int utime(const char *, const void *) { return -1; }
