/*
  www.freedo.org
  The first working 3DO multiplayer emulator.

  The FreeDO licensed under modified GNU LGPL, with following notes:

  *   The owners and original authors of the FreeDO have full right to
  *   develop closed source derivative work.

  *   Any non-commercial uses of the FreeDO sources or any knowledge
  *   obtained by studying or reverse engineering of the sources, or
  *   any other material published by FreeDO have to be accompanied
  *   with full credits.

  *   Any commercial uses of FreeDO sources or any knowledge obtained
  *   by studying or reverse engineering of the sources, or any other
  *   material published by FreeDO is strictly forbidden without
  *   owners approval.

  The above notes are taking precedence over GNU LGPL in conflicting
  situations.

  Project authors:
  *  Alexander Troosh
  *  Maxim Grishin
  *  Allen Wright
  *  John Sammons
  *  Felix Lazarev
  */

#include "inline.h"
#include "opera_core.h"
#include "opera_mem.h"
#include "opera_state.h"

#include <stdint.h>
#include <string.h>
#include "../../sys/machine.h"
#include "../../sys/gpu.h"

#define SPORT_IDX_SHIFT  9
#define SPORT_ELEM_COUNT 512
#define SPORT_VRAM_PLANES 4U
#define SPORT_BUFSIZE    (SPORT_ELEM_COUNT * sizeof(uint32_t))
#define SPORT_PAGE_TO_BYTE_OFFSET(IDX) (((IDX) << SPORT_IDX_SHIFT) & VRAM_SIZE_MASK)

struct sport_s
{
  uint32_t color;
  uint32_t source;
  uint32_t destination;
};

typedef struct sport_s sport_t;

static sport_t SPORT = {0};

void
opera_sport_init()
{
  memset(&SPORT,0,sizeof(SPORT));
}

void
opera_sport_set_source(const uint32_t rawidx_)
{
  SPORT.source = SPORT_PAGE_TO_BYTE_OFFSET(rawidx_);
}

static
INLINE
void
sport_set_color(const uint32_t idx_)
{
  int i;
  uint32_t * const vram = (uint32_t * const)&VRAM[idx_];

#ifdef __sh__
  const uint32_t c = SPORT.color;
  if(!((uintptr_t)vram & 31))
    {
      for(i = 0; i < SPORT_ELEM_COUNT; i += 8)     /* a line of the cache that is written as a whole need not be read */
        {
          uint32_t *p = vram + i;
          __asm__ volatile("movca.l r0,@%1" : "=m" (*(uint32_t (*)[8])p) : "r" (p), "z" (c));
          p[1] = c; p[2] = c; p[3] = c; p[4] = c; p[5] = c; p[6] = c; p[7] = c;
        }
      return;
    }
#endif
  for(i = 0; i < SPORT_ELEM_COUNT; i++)
    vram[i] = SPORT.color;
}

static
INLINE
void
sport_set_color_with_mask(const uint32_t idx_,
                          const uint32_t mask_)
{
  int i;
  uint32_t * const vram = (uint32_t * const)&VRAM[idx_];

  for(i = 0; i < SPORT_ELEM_COUNT; i++)
    vram[i] = ((vram[i] & ~mask_) | (SPORT.color & mask_));
}

static
INLINE
void
sport_memcpy(const uint32_t didx_,
             const uint32_t sidx_)
{
#ifdef __sh__
  const uint32_t *s = (const uint32_t*)&VRAM[sidx_];
  uint32_t *d = (uint32_t*)&VRAM[didx_];
  int n;
  if(!(((uintptr_t)s | (uintptr_t)d) & 31))
    {
      for(n = SPORT_BUFSIZE / 32; n; n--, s += 8, d += 8)
        {
          __builtin_prefetch(s + 8);
          const uint32_t a = s[0], b = s[1], c = s[2], e = s[3];
          __asm__ volatile("movca.l r0,@%1" : "=m" (*(uint32_t (*)[8])d) : "r" (d), "z" (a));
          d[1] = b; d[2] = c; d[3] = e;
          { const uint32_t f = s[4], g = s[5], h = s[6], i = s[7]; d[4] = f; d[5] = g; d[6] = h; d[7] = i; }
        }
      return;
    }
#endif
  memcpy(&VRAM[didx_],&VRAM[sidx_],SPORT_BUFSIZE);
}

static
INLINE
void
sport_memcpy_highres(const uint32_t didx_,
                     const uint32_t sidx_)
{
  sport_memcpy(didx_ + (1*VRAM_SIZE),sidx_);
  sport_memcpy(didx_ + (2*VRAM_SIZE),sidx_);
  sport_memcpy(didx_ + (3*VRAM_SIZE),sidx_);
}

static
INLINE
void
sport_flash_write(const uint32_t rawidx_,
                  const uint32_t mask_)
{
  uint32_t idx;
  uint32_t plane;

  idx = SPORT_PAGE_TO_BYTE_OFFSET(rawidx_);
  if(mask_ == 0xFFFFFFFF)
    sport_set_color(idx);
  else
    sport_set_color_with_mask(idx,mask_);

  if(!HIRESMODE)
    return;

  if(mask_ == 0xFFFFFFFF)
    {
      sport_memcpy_highres(idx,idx);
      return;
    }

  for(plane = 1; plane < SPORT_VRAM_PLANES; plane++)
    sport_set_color_with_mask((idx + (plane * VRAM_SIZE)),mask_);
}

static
INLINE
void
sport_copy_page_color(void)
{
  sport_memcpy(SPORT.destination,SPORT.source);

  if(!HIRESMODE)
    return;

  sport_memcpy_highres(SPORT.destination,SPORT.source);
}

static
INLINE
void
sport_copy_page_color_with_mask(const uint32_t mask_)
{
  int i;
  uint32_t plane;
  uint32_t *dvram;
  uint32_t const *svram;

  svram = (uint32_t const *)&VRAM[SPORT.source];
  for(plane = 0; plane < (HIRESMODE ? SPORT_VRAM_PLANES : 1U); plane++)
    {
      dvram = (uint32_t *)&VRAM[(SPORT.destination + (plane * VRAM_SIZE))];
      for(i = 0; i < SPORT_ELEM_COUNT; i++)
        dvram[i] = ((dvram[i] & ~mask_) | (svram[i] & mask_));
    }
}

static
INLINE
void
sport_copy_page(const uint32_t rawidx_,
                const uint32_t mask_)
{
  SPORT.destination = SPORT_PAGE_TO_BYTE_OFFSET(rawidx_);
  if(mask_ == 0xFFFFFFFF)
    sport_copy_page_color();
  else
    sport_copy_page_color_with_mask(mask_);
}

void
opera_sport_write_access(const uint32_t idx_,
                         const uint32_t mask_)
{
#ifdef _arch_dreamcast
  if((idx_ & 0xE000) != 0x2000 && gpu_mode && gpu_page(SPORT_PAGE_TO_BYTE_OFFSET(idx_), (idx_ & 0xE000) == 0x4000 ? -1 : (int)SPORT.source, mask_, SPORT.color) && GPU_ALONE) return;
#endif
  if((idx_ & 0xE000) != 0x2000) picture_page(SPORT_PAGE_TO_BYTE_OFFSET(idx_) >> 11, (idx_ & 0xE000) == 0x4000 ? -1 : (int)(SPORT.source >> 11), mask_ == 0xFFFFFFFF);

  switch(idx_ & 0x0000E000)
    {
    case 0x00000000:
      sport_copy_page(idx_,mask_);
      break;
    case 0x00002000:
      SPORT.color = mask_;
      break;
    case 0x00004000:
      sport_flash_write(idx_,mask_);
      break;
    default:
      /* TODO: What happens with other values? */
      sport_copy_page(idx_,mask_);
      break;
    }
}

uint32_t
opera_sport_state_size_v1(void)
{
  return opera_state_save_size(sizeof(sport_t));
}

static
uint32_t
sport_state_payload_size(void)
{
  return (sizeof(uint32_t) * 3);
}

uint32_t
opera_sport_state_size(void)
{
  return opera_state_chunk_size(sport_state_payload_size());
}

uint32_t
opera_sport_state_save(void *buf_)
{
  opera_state_writer_t writer;

  opera_state_writer_init(&writer,buf_,opera_sport_state_size());
  opera_state_write_chunk_header(&writer,"SPRT",sport_state_payload_size());
  opera_state_write_u32(&writer,SPORT.color);
  opera_state_write_u32(&writer,SPORT.source);
  opera_state_write_u32(&writer,SPORT.destination);

  return opera_state_writer_ok(&writer) ? opera_state_writer_used(&writer) : 0;
}

uint32_t
opera_sport_state_load_v1(const void     *buf_,
                          uint32_t const  size_)
{
  return opera_state_load_sized(&SPORT,"SPRT",buf_,size_,sizeof(sport_t));
}

uint32_t
opera_sport_state_load(const void     *buf_,
                       uint32_t const  size_)
{
  sport_t state;
  opera_state_reader_t reader;
  opera_state_reader_t payload;

  opera_state_reader_init(&reader,buf_,size_);
  if(!opera_state_read_chunk(&reader,"SPRT",&payload) ||
     !opera_state_read_u32(&payload,&state.color) ||
     !opera_state_read_u32(&payload,&state.source) ||
     !opera_state_read_u32(&payload,&state.destination) ||
     !opera_state_reader_finished(&payload))
    return 0;

  if(opera_state_validating())
    return opera_state_reader_used(&reader);

  SPORT = state;

  return opera_state_reader_used(&reader);
}
