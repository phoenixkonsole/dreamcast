// Tests only: Flycast asks the processor what it can do for every block it translates (cpuid, very slow in this VM). Ask once.
#define _GNU_SOURCE
#include <link.h>
#include <string.h>
#include <sys/mman.h>
#define AT 0x2aaad0
#define SIZE 0x8c
static unsigned char *fn, keep[14], jump[14]={0xff,0x25,0,0,0,0}, cache[SIZE]; static int have;
static void hook(void *self){ if(!have){ memcpy(fn,keep,14); ((void(*)(void*))fn)(self); memcpy(cache,self,SIZE); have=1; memcpy(fn,jump,14);} else memcpy(self,cache,SIZE); }
static int cb(struct dl_phdr_info *i,size_t n,void *d){ if((!i->dlpi_name||!*i->dlpi_name||strstr(i->dlpi_name,"bin/flycast"))&&!fn) fn=(unsigned char*)i->dlpi_addr+AT; return 0; }
__attribute__((constructor)) static void go(void){
  dl_iterate_phdr(cb,0); static const unsigned char want[2]={0x55,0x48};
  if(!fn) return; if(memcmp(fn,want,1)&&fn[0]!=0xf3) return;
  void *h=hook; memcpy(jump+6,&h,8); memcpy(keep,fn,14);
  mprotect((void*)((long)fn&~4095),8192,7); memcpy(fn,jump,14);
}
