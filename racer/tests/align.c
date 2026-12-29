/* make ALIGN=1 TEST=60 MODE=0: tells of every access to an address that does not fit its type. The SH-4 stops the program
   there, the emulator Flycast does not. Flycast needs Dreamcast.RamMod32MB=yes, the program is larger this way.
   The compiler puts in the calls (-fsanitize=alignment), the linker sends what goes to KallistiOS through __wrap_.
   (c) 2026 Pascal Papara. MIT licence, see ../LICENSE. */
#include <stdint.h>
#include <stdio.h>
#include <dc/cdrom.h>
#include <dc/matrix.h>
#include <dc/pvr.h>
#include <dc/spu.h>
#include <dc/sq.h>

typedef struct { const char *file; uint32_t line,column; const uint16_t *type; uint8_t shift,kind; } Place;   // what GCC hands over

void __ubsan_handle_type_mismatch_v1(Place *p,uintptr_t at)
{ // once for each place in the source
  if(p->column==~0u)return;
  printf("[ALIGN] %s:%u:%u %s, %08x needs %u\n",p->file,(unsigned)p->line,(unsigned)p->column,(const char *)(p->type+2),(unsigned)at,1u<<p->shift);
  p->column=~0u;
}
static void look(const char *what,uintptr_t at,unsigned need,void *from)
{
  static void *told[32]; static int n; int i;
  if(!(at&(need-1)))return;
  for(i=0;i<n;i++)if(told[i]==from)return;
  if(n<32)told[n++]=from;
  printf("[ALIGN] %s: %08x needs %u, from %p\n",what,(unsigned)at,need,from);
}
#define LOOK(what,at,need) look(what,(uintptr_t)(at),need,__builtin_return_address(0))
#define WRAP(type,name,args) type __real_##name args; type __wrap_##name args; type __wrap_##name args

WRAP(void,mat_load,(const matrix_t *m)){ LOOK("mat_load",m,8); __real_mat_load(m); }
WRAP(void,mat_store,(matrix_t *m)){ LOOK("mat_store",m,8); __real_mat_store(m); }
WRAP(void,mat_apply,(const matrix_t *m)){ LOOK("mat_apply",m,8); __real_mat_apply(m); }
WRAP(void,pvr_txr_load,(const void *a,pvr_ptr_t b,uint32_t n)){ LOOK("pvr_txr_load from",a,4); LOOK("pvr_txr_load to",b,32); __real_pvr_txr_load(a,b,n); }
WRAP(void *,sq_cpy,(void *b,const void *a,size_t n)){ LOOK("sq_cpy from",a,4); LOOK("sq_cpy to",b,32); return __real_sq_cpy(b,a,n); }
WRAP(void,spu_memload_sq,(uintptr_t b,void *a,size_t n)){ LOOK("spu_memload_sq from",a,4); LOOK("spu_memload_sq to",b,32); __real_spu_memload_sq(b,a,n); }
WRAP(int,cdrom_read_sectors_ex,(void *b,uint32_t s,size_t n,bool dma)){ if(dma)LOOK("cdrom_read_sectors_ex",b,32); return __real_cdrom_read_sectors_ex(b,s,n,dma); }

static __attribute__((constructor)) void alive(void)
{ // this line has to come, or nothing was looked at
  static char bytes[8] __attribute__((aligned(4))); volatile int seen; int *volatile p=(int *)(bytes+1);
  seen=*p; (void)seen;
}
