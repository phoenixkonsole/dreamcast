/*  Copyright 2005 Guillaume Duhamel
    Copyright 2005-2006 Theo Berkau

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Yabause is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Yabause; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/

/*! \file memory.c
    \brief Memory access functions.
*/

#ifdef PSP  // see FIXME in T1MemoryInit()
# include <stdint.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <ctype.h>

#include "memory.h"
#include "cs0.h"
#include "cs1.h"
#include "cs2.h"
#include "debug.h"
#include "error.h"
#include "sh2core.h"
#include "scsp.h"
#include "scu.h"
#include "smpc.h"
#include "vdp1.h"
#include "vdp2.h"
#include "yabause.h"

#ifdef HAVE_LIBGL
#define USE_OPENGL
#endif

#ifdef USE_OPENGL
#endif


#ifdef SH2_TRACE
#endif

//////////////////////////////////////////////////////////////////////////////

u8 *SH1Rom;
u8 *SH1Dram;
u8 *SH1MpegRom;

u8 *HighWram;
u8 *LowWram;
u8 *BiosRom;
u8 *BupRam;

/* This flag is set to 1 on every write to backup RAM.  Ports can freely
 * check or clear this flag to determine when backup RAM has been written,
 * e.g. for implementing autosave of backup RAM. */
u8 BupRamWritten;

//////////////////////////////////////////////////////////////////////////////

u8 * T1MemoryInit(u32 size)
{
#ifdef PSP  // FIXME: could be ported to all arches, but requires stdint.h
            //        for uintptr_t
   u8 * base;
   u8 * mem;

   if ((base = calloc((size * sizeof(u8)) + sizeof(u8 *) + 64, 1)) == NULL)
      return NULL;

   mem = base + sizeof(u8 *);
   mem = mem + (64 - ((uintptr_t) mem & 63));
   *(u8 **)(mem - sizeof(u8 *)) = base; // Save base pointer below memory block

   return mem;
#else
   return calloc(size, sizeof(u8));
#endif
}

//////////////////////////////////////////////////////////////////////////////

void T1MemoryDeInit(u8 * mem)
{
#ifdef PSP
   if (mem)
      free(*(u8 **)(mem - sizeof(u8 *)));
#else
   free(mem);
#endif
}

//////////////////////////////////////////////////////////////////////////////

T3Memory * T3MemoryInit(u32 size)
{
   T3Memory * mem;

   if ((mem = (T3Memory *) calloc(1, sizeof(T3Memory))) == NULL)
      return NULL;

   if ((mem->base_mem = (u8 *) calloc(size, sizeof(u8))) == NULL)
   {
      free(mem);
      return NULL;
   }

   mem->mem = mem->base_mem + size;

   return mem;
}

//////////////////////////////////////////////////////////////////////////////

void T3MemoryDeInit(T3Memory * mem)
{
   free(mem->base_mem);
   free(mem);
}

//////////////////////////////////////////////////////////////////////////////

Dummy * DummyInit(UNUSED u32 s)
{
   return NULL;
}

//////////////////////////////////////////////////////////////////////////////

void DummyDeInit(UNUSED Dummy * d)
{
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL UnhandledMemoryReadByte(USED_IF_DEBUG u32 addr)
{
   LOG("Unhandled byte read %08X\n", (unsigned int)addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL UnhandledMemoryReadWord(USED_IF_DEBUG u32 addr)
{
   LOG("Unhandled word read %08X\n", (unsigned int)addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL UnhandledMemoryReadLong(USED_IF_DEBUG u32 addr)
{
   LOG("Unhandled long read %08X\n", (unsigned int)addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL UnhandledMemoryWriteByte(USED_IF_DEBUG u32 addr, UNUSED u8 val)
{
   LOG("Unhandled byte write %08X\n", (unsigned int)addr);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL UnhandledMemoryWriteWord(USED_IF_DEBUG u32 addr, UNUSED u16 val)
{
   LOG("Unhandled word write %08X\n", (unsigned int)addr);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL UnhandledMemoryWriteLong(USED_IF_DEBUG u32 addr, UNUSED u32 val)
{
   LOG("Unhandled long write %08X\n", (unsigned int)addr);
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL HighWramMemoryReadByte(u32 addr)
{
   return T2ReadByte(HighWram, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL HighWramMemoryReadWord(u32 addr)
{
   return T2ReadWord(HighWram, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL HighWramMemoryReadLong(u32 addr)
{
   return T2ReadLong(HighWram, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL HighWramMemoryWriteByte(u32 addr, u8 val)
{
   T2WriteByte(HighWram, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL HighWramMemoryWriteWord(u32 addr, u16 val)
{
   T2WriteWord(HighWram, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL HighWramMemoryWriteLong(u32 addr, u32 val)
{
   T2WriteLong(HighWram, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL LowWramMemoryReadByte(u32 addr)
{
   return T2ReadByte(LowWram, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL LowWramMemoryReadWord(u32 addr)
{
   return T2ReadWord(LowWram, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL LowWramMemoryReadLong(u32 addr)
{
   return T2ReadLong(LowWram, addr & 0xFFFFF);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL LowWramMemoryWriteByte(u32 addr, u8 val)
{
   T2WriteByte(LowWram, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL LowWramMemoryWriteWord(u32 addr, u16 val)
{
   T2WriteWord(LowWram, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL LowWramMemoryWriteLong(u32 addr, u32 val)
{
   T2WriteLong(LowWram, addr & 0xFFFFF, val);
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL BiosRomMemoryReadByte(u32 addr)
{
   return T2ReadByte(BiosRom, addr & 0x7FFFF);
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL BiosRomMemoryReadWord(u32 addr)
{
   return T2ReadWord(BiosRom, addr & 0x7FFFF);
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL BiosRomMemoryReadLong(u32 addr)
{
   return T2ReadLong(BiosRom, addr & 0x7FFFF);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL BiosRomMemoryWriteByte(UNUSED u32 addr, UNUSED u8 val)
{
   // read-only
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL BiosRomMemoryWriteWord(UNUSED u32 addr, UNUSED u16 val)
{
   // read-only
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL BiosRomMemoryWriteLong(UNUSED u32 addr, UNUSED u32 val)
{
   // read-only
}

//////////////////////////////////////////////////////////////////////////////

u8 FASTCALL BupRamMemoryReadByte(u32 addr)
{
   return T1ReadByte(BupRam, addr & 0xFFFF);
}

//////////////////////////////////////////////////////////////////////////////

u16 FASTCALL BupRamMemoryReadWord(USED_IF_DEBUG u32 addr)
{
   LOG("bup\t: BackupRam read word - %08X\n", addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

u32 FASTCALL BupRamMemoryReadLong(USED_IF_DEBUG u32 addr)
{
   LOG("bup\t: BackupRam read long - %08X\n", addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL BupRamMemoryWriteByte(u32 addr, u8 val)
{
   T1WriteByte(BupRam, (addr & 0xFFFF) | 0x1, val);
   BupRamWritten = 1;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL BupRamMemoryWriteWord(USED_IF_DEBUG u32 addr, UNUSED u16 val)
{
   LOG("bup\t: BackupRam write word - %08X\n", addr);
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL BupRamMemoryWriteLong(USED_IF_DEBUG u32 addr, UNUSED u32 val)
{
   LOG("bup\t: BackupRam write long - %08X\n", addr);
}

//////////////////////////////////////////////////////////////////////////////
//sh2 specific functions

static u8 FASTCALL Sh2UnhandledMemoryReadByte(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr)
{
   LOG("Unhandled byte read %08X\n", (unsigned int)addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL Sh2UnhandledMemoryReadWord(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr)
{
   LOG("Unhandled word read %08X\n", (unsigned int)addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL Sh2UnhandledMemoryReadLong(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr)
{
   LOG("Unhandled long read %08X\n", (unsigned int)addr);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2UnhandledMemoryWriteByte(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr, UNUSED u8 val)
{
   LOG("Unhandled byte write %08X\n", (unsigned int)addr);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2UnhandledMemoryWriteWord(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr, UNUSED u16 val)
{
   LOG("Unhandled word write %08X\n", (unsigned int)addr);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2UnhandledMemoryWriteLong(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr, UNUSED u32 val)
{
   LOG("Unhandled long write %08X\n", (unsigned int)addr);
}

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL Sh2HighWramMemoryReadByte(SH2_struct *sh, u32 addr)
{
   return HighWramMemoryReadByte(addr);
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL Sh2HighWramMemoryReadWord(SH2_struct *sh, u32 addr)
{
   return HighWramMemoryReadWord(addr);
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL Sh2HighWramMemoryReadLong(SH2_struct *sh, u32 addr)
{
   return HighWramMemoryReadLong(addr);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2HighWramMemoryWriteByte(SH2_struct *sh, u32 addr, u8 val)
{
   HighWramMemoryWriteByte(addr, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2HighWramMemoryWriteWord(SH2_struct *sh, u32 addr, u16 val)
{
   HighWramMemoryWriteWord(addr, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2HighWramMemoryWriteLong(SH2_struct *sh, u32 addr, u32 val)
{
   HighWramMemoryWriteLong(addr, val);
}

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL Sh2LowWramMemoryReadByte(SH2_struct *sh, u32 addr)
{
   return LowWramMemoryReadByte(addr);
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL Sh2LowWramMemoryReadWord(SH2_struct *sh, u32 addr)
{
   return LowWramMemoryReadWord(addr);
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL Sh2LowWramMemoryReadLong(SH2_struct *sh, u32 addr)
{
   return LowWramMemoryReadLong(addr);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2LowWramMemoryWriteByte(SH2_struct *sh, u32 addr, u8 val)
{
   LowWramMemoryWriteByte(addr, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2LowWramMemoryWriteWord(SH2_struct *sh, u32 addr, u16 val)
{
   LowWramMemoryWriteWord(addr, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2LowWramMemoryWriteLong(SH2_struct *sh, u32 addr, u32 val)
{
   LowWramMemoryWriteLong(addr, val);
}

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL Sh2BiosRomMemoryReadByte(SH2_struct *sh, u32 addr)
{
   return BiosRomMemoryReadByte(addr);
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL Sh2BiosRomMemoryReadWord(SH2_struct *sh, u32 addr)
{
   return BiosRomMemoryReadWord(addr);
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL Sh2BiosRomMemoryReadLong(SH2_struct *sh, u32 addr)
{
   return BiosRomMemoryReadLong(addr);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2BiosRomMemoryWriteByte(UNUSED SH2_struct *sh, UNUSED u32 addr, UNUSED u8 val)
{
   // read-only
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2BiosRomMemoryWriteWord(UNUSED SH2_struct *sh, UNUSED u32 addr, UNUSED u16 val)
{
   // read-only
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2BiosRomMemoryWriteLong(UNUSED SH2_struct *sh, UNUSED u32 addr, UNUSED u32 val)
{
   // read-only
}

//////////////////////////////////////////////////////////////////////////////

static u8 FASTCALL Sh2BupRamMemoryReadByte(SH2_struct *sh, u32 addr)
{
   return BupRamMemoryReadByte(addr);
}

//////////////////////////////////////////////////////////////////////////////

static u16 FASTCALL Sh2BupRamMemoryReadWord(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr)
{
   return BupRamMemoryReadWord(addr);;
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL Sh2BupRamMemoryReadLong(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr)
{
   return BupRamMemoryReadLong(addr);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2BupRamMemoryWriteByte(SH2_struct *sh, u32 addr, u8 val)
{
   BupRamMemoryWriteByte(addr, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2BupRamMemoryWriteWord(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr, UNUSED u16 val)
{
   BupRamMemoryWriteWord(addr, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Sh2BupRamMemoryWriteLong(UNUSED SH2_struct *sh, USED_IF_DEBUG u32 addr, UNUSED u32 val)
{
   BupRamMemoryWriteLong(addr, val);
}

//////////////////////////////////////////////////////////////////////////////

static void FillMemoryArea(SH2_struct *sh, unsigned short start, unsigned short end,
                           readbytefunc r8func, readwordfunc r16func,
                           readlongfunc r32func, writebytefunc w8func,
                           writewordfunc w16func, writelongfunc w32func)
{
   int i;

   for (i=start; i < (end+1); i++)
   {
      sh->ReadByteList[i] = r8func;
      sh->ReadWordList[i] = r16func;
      sh->ReadLongList[i] = r32func;
      sh->WriteByteList[i] = w8func;
      sh->WriteWordList[i] = w16func;
      sh->WriteLongList[i] = w32func;
   }
}

//////////////////////////////////////////////////////////////////////////////

void MappedMemoryInit(SH2_struct *msh2, SH2_struct *ssh2, SH2_struct *sh1)
{
   SH2_struct *sh2[2] = { msh2, ssh2 };
   int i;

   // MSH2/SSH2
   for (i = 0; i < 2; i++)
   {
      // Initialize everything to unhandled to begin with
      FillMemoryArea(sh2[i], 0x000, 0xFFF, &Sh2UnhandledMemoryReadByte,
                                           &Sh2UnhandledMemoryReadWord,
                                           &Sh2UnhandledMemoryReadLong,
                                           &Sh2UnhandledMemoryWriteByte,
                                           &Sh2UnhandledMemoryWriteWord,
                                           &Sh2UnhandledMemoryWriteLong);
      // Fill the rest
      FillMemoryArea(sh2[i], 0x000, 0x00F, &Sh2BiosRomMemoryReadByte,
                                           &Sh2BiosRomMemoryReadWord,
                                           &Sh2BiosRomMemoryReadLong,
                                           &Sh2BiosRomMemoryWriteByte,
                                           &Sh2BiosRomMemoryWriteWord,
                                           &Sh2BiosRomMemoryWriteLong);
      FillMemoryArea(sh2[i], 0x010, 0x017, &SmpcReadByte,
                                           &SmpcReadWord,
                                           &SmpcReadLong,
                                           &SmpcWriteByte,
                                           &SmpcWriteWord,
                                           &SmpcWriteLong);
      FillMemoryArea(sh2[i], 0x018, 0x01F, &Sh2BupRamMemoryReadByte,
                                           &Sh2BupRamMemoryReadWord,
                                           &Sh2BupRamMemoryReadLong,
                                           &Sh2BupRamMemoryWriteByte,
                                           &Sh2BupRamMemoryWriteWord,
                                           &Sh2BupRamMemoryWriteLong);
      FillMemoryArea(sh2[i], 0x020, 0x02F, &Sh2LowWramMemoryReadByte,
                                           &Sh2LowWramMemoryReadWord,
                                           &Sh2LowWramMemoryReadLong,
                                           &Sh2LowWramMemoryWriteByte,
                                           &Sh2LowWramMemoryWriteWord,
                                           &Sh2LowWramMemoryWriteLong);
      FillMemoryArea(sh2[i], 0x100, 0x17F, &Sh2UnhandledMemoryReadByte,
                                           &Sh2UnhandledMemoryReadWord,
                                           &Sh2UnhandledMemoryReadLong,
                                           &Sh2UnhandledMemoryWriteByte,
                                           &SSH2InputCaptureWriteWord,
                                           &Sh2UnhandledMemoryWriteLong);
      FillMemoryArea(sh2[i], 0x180, 0x1FF, &Sh2UnhandledMemoryReadByte,
                                           &Sh2UnhandledMemoryReadWord,
                                           &Sh2UnhandledMemoryReadLong,
                                           &Sh2UnhandledMemoryWriteByte,
                                           &MSH2InputCaptureWriteWord,
                                           &Sh2UnhandledMemoryWriteLong);
      FillMemoryArea(sh2[i], 0x200, 0x3FF, CartridgeArea->Cs0ReadByte,
                                           CartridgeArea->Cs0ReadWord,
                                           CartridgeArea->Cs0ReadLong,
                                           CartridgeArea->Cs0WriteByte,
                                           CartridgeArea->Cs0WriteWord,
                                           CartridgeArea->Cs0WriteLong);
      FillMemoryArea(sh2[i], 0x400, 0x4FF, &Cs1ReadByte,
                                           &Cs1ReadWord,
                                           &Cs1ReadLong,
                                           &Cs1WriteByte,
                                           &Cs1WriteWord,
                                           &Cs1WriteLong);
             {
         FillMemoryArea(sh2[i], 0x580, 0x58F, 
            &Cs2ReadByte,
            &Cs2ReadWord,
            &Cs2ReadLong,
            &Cs2WriteByte,
            &Cs2WriteWord,
            &Cs2WriteLong);
      }
      FillMemoryArea(sh2[i], 0x5A0, 0x5AF, &Sh2SoundRamReadByte,
                                           &Sh2SoundRamReadWord,
                                           &Sh2SoundRamReadLong,
                                           &Sh2SoundRamWriteByte,
                                           &Sh2SoundRamWriteWord,
                                           &Sh2SoundRamWriteLong);
      FillMemoryArea(sh2[i], 0x5B0, 0x5BF, &Sh2ScspReadByte,
                                           &Sh2ScspReadWord,
                                           &Sh2ScspReadLong,
                                           &Sh2ScspWriteByte,
                                           &Sh2ScspWriteWord,
                                           &Sh2ScspWriteLong);
      FillMemoryArea(sh2[i], 0x5C0, 0x5C7, &Sh2Vdp1RamReadByte,
                                           &Sh2Vdp1RamReadWord,
                                           &Sh2Vdp1RamReadLong,
                                           &Sh2Vdp1RamWriteByte,
                                           &Sh2Vdp1RamWriteWord,
                                           &Sh2Vdp1RamWriteLong);
      FillMemoryArea(sh2[i], 0x5C8, 0x5CF, &Sh2Vdp1FrameBufferReadByte,
                                           &Sh2Vdp1FrameBufferReadWord,
                                           &Sh2Vdp1FrameBufferReadLong,
                                           &Sh2Vdp1FrameBufferWriteByte,
                                           &Sh2Vdp1FrameBufferWriteWord,
                                           &Sh2Vdp1FrameBufferWriteLong);
      FillMemoryArea(sh2[i], 0x5D0, 0x5D7, &Sh2Vdp1ReadByte,
                                           &Sh2Vdp1ReadWord,
                                           &Sh2Vdp1ReadLong,
                                           &Sh2Vdp1WriteByte,
                                           &Sh2Vdp1WriteWord,
                                           &Sh2Vdp1WriteLong);
      FillMemoryArea(sh2[i], 0x5E0, 0x5EF, &Sh2Vdp2RamReadByte,
                                           &Sh2Vdp2RamReadWord,
                                           &Sh2Vdp2RamReadLong,
                                           &Sh2Vdp2RamWriteByte,
                                           &Sh2Vdp2RamWriteWord,
                                           &Sh2Vdp2RamWriteLong);
      FillMemoryArea(sh2[i], 0x5F0, 0x5F7, &Sh2Vdp2ColorRamReadByte,
                                           &Sh2Vdp2ColorRamReadWord,
                                           &Sh2Vdp2ColorRamReadLong,
                                           &Sh2Vdp2ColorRamWriteByte,
                                           &Sh2Vdp2ColorRamWriteWord,
                                           &Sh2Vdp2ColorRamWriteLong);
      FillMemoryArea(sh2[i], 0x5F8, 0x5FB, &Sh2Vdp2ReadByte,
                                           &Sh2Vdp2ReadWord,
                                           &Sh2Vdp2ReadLong,
                                           &Sh2Vdp2WriteByte,
                                           &Sh2Vdp2WriteWord,
                                           &Sh2Vdp2WriteLong);
      FillMemoryArea(sh2[i], 0x5FE, 0x5FE, &Sh2ScuReadByte,
                                           &Sh2ScuReadWord,
                                           &Sh2ScuReadLong,
                                           &Sh2ScuWriteByte,
                                           &Sh2ScuWriteWord,
                                           &Sh2ScuWriteLong);
      FillMemoryArea(sh2[i], 0x600, 0x7FF, &Sh2HighWramMemoryReadByte,
                                           &Sh2HighWramMemoryReadWord,
                                           &Sh2HighWramMemoryReadLong,
                                           &Sh2HighWramMemoryWriteByte,
                                           &Sh2HighWramMemoryWriteWord,
                                           &Sh2HighWramMemoryWriteLong);
   }

}

//////////////////////////////////////////////////////////////////////////////


u8 FASTCALL MappedMemoryReadByteNocache(SH2_struct *sh, u32 addr)
{
   switch (addr >> 29)
   {
      case 0x0:
      case 0x1:
      case 0x5:
      {
         // Cache/Non-Cached
         return sh->ReadByteList[(addr >> 16) & 0xFFF](sh, addr);
      }
/*
      case 0x2:
      {
         // Purge Area
         break;
      }
*/
      case 0x4:
      case 0x6:
         // Data Array
         return DataArrayReadByte(sh, addr);
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            return OnchipReadByte(sh, addr);
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // ???
         }
         else
         {
            // Garbage data
         }
         break;
      }
      default:
      {
         return Sh2UnhandledMemoryReadByte(sh, addr);
      }
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////


u16 FASTCALL MappedMemoryReadWordNocache(SH2_struct *sh, u32 addr)
{
   switch (addr >> 29)
   {
      case 0x0:
      case 0x1:
      case 0x5:
      {
         // Cache/Non-Cached
         return sh->ReadWordList[(addr >> 16) & 0xFFF](sh, addr);
      }
/*
      case 0x2:
      {
         // Purge Area
         break;
      }
*/
      case 0x4:
      case 0x6:
         // Data Array
         return DataArrayReadWord(sh, addr);
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            return OnchipReadWord(sh, addr);
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // ???
         }
         else
         {
            // Garbage data
         }
         break;
      }
      default:
      {
         return Sh2UnhandledMemoryReadWord(sh, addr);
      }
   }

   return 0;
}

//////////////////////////////////////////////////////////////////////////////


u32 FASTCALL MappedMemoryReadLongNocache(SH2_struct *sh, u32 addr)
{
   switch (addr >> 29)
   {
      case 0x0:
      case 0x1:
      case 0x5:
      {
         // Cache/Non-Cached
         return sh->ReadLongList[(addr >> 16) & 0xFFF](sh, addr);
      }
/*
      case 0x2:
      {
         // Purge Area
         break;
      }
*/
      case 0x3:
      {
         // Address Array
         return AddressArrayReadLong(sh, addr);
      }
      case 0x4:
      case 0x6:
         // Data Array
         return DataArrayReadLong(sh, addr);
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            return OnchipReadLong(sh, addr);
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // ???
         }
         else
         {
            // Garbage data
         }
         break;
      }
      default:
      {
         return Sh2UnhandledMemoryReadLong(sh, addr);
      }
   }
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void FASTCALL MappedMemoryWriteByteNocache(SH2_struct *sh, u32 addr, u8 val)
{
#ifdef SH2_TRACE
   sh2_trace_writeb(addr, val);
#endif
   switch (addr >> 29)
   {
      case 0x0:
      case 0x1:
      case 0x5:
      {
         // Cache/Non-Cached
         sh->WriteByteList[(addr >> 16) & 0xFFF](sh, addr, val);
         return;
      }
/*
      case 0x2:
      {
         // Purge Area
         return;
      }
*/
      case 0x4:
      case 0x6:
         // Data Array
         DataArrayWriteByte(sh, addr, val);
         return;
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            OnchipWriteByte(sh, addr, val);
            return; 
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // ???
         }
         else
         {
            // Garbage data
         }
         return;
      }
      default:
      {
         Sh2UnhandledMemoryWriteByte(sh, addr, val);
         return;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////


void FASTCALL MappedMemoryWriteWordNocache(SH2_struct *sh, u32 addr, u16 val)
{
#ifdef SH2_TRACE
   sh2_trace_writew(addr, val);
#endif
   switch (addr >> 29)
   {
      case 0x0:
      case 0x1:
      case 0x5:
      {
         // Cache/Non-Cached
         sh->WriteWordList[(addr >> 16) & 0xFFF](sh, addr, val);
         return;
      }
/*
      case 0x2:
      {
         // Purge Area
         return;
      }
*/
      case 0x4:
      case 0x6:
         // Data Array
         DataArrayWriteWord(sh, addr, val);
         return;
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            OnchipWriteWord(sh, addr, val);
            return;
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // ???
         }
         else
         {
            // Garbage data
         }
         return;
      }
      default:
      {
         Sh2UnhandledMemoryWriteWord(sh, addr, val);
         return;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////


void FASTCALL MappedMemoryWriteLongNocache(SH2_struct *sh, u32 addr, u32 val)
{
#ifdef SH2_TRACE
   sh2_trace_writel(addr, val);
#endif
   switch (addr >> 29)
   {
      case 0x0:
      case 0x1:
      case 0x5:
      {
         // Cache/Non-Cached
         sh->WriteLongList[(addr >> 16) & 0xFFF](sh, addr, val);
         return;
      }
      case 0x2:
      {
         // Purge Area
         return;
      }
      case 0x3:
      {
         // Address Array
         AddressArrayWriteLong(sh, addr, val);
         return;
      }
      case 0x4:
      case 0x6:
         // Data Array
         DataArrayWriteLong(sh, addr, val);
         return;
      case 0x7:
      {
         if (addr >= 0xFFFFFE00)
         {
            // Onchip modules
            addr &= 0x1FF;
            OnchipWriteLong(sh, addr, val);
            return;
         }
         else if (addr >= 0xFFFF8000 && addr < 0xFFFFC000)
         {
            // ???
         }
         else
         {
            // Garbage data
         }
         return;
      }
      default:
      {
         Sh2UnhandledMemoryWriteLong(sh, addr, val);
         return;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

int MappedMemoryLoad(SH2_struct *sh, const char *filename, u32 addr)
{
   FILE *fp;
   long filesize;
   u8 *buffer;
   u32 i;
   size_t num_read = 0;

   if (!filename)
      return -1;

   if ((fp = fopen(filename, "rb")) == NULL)
      return -1;

   // Calculate file size
   fseek(fp, 0, SEEK_END);
   filesize = ftell(fp);

   if (filesize <= 0)
   {
      YabSetError(YAB_ERR_FILEREAD, filename);
      fclose(fp);
      return -1;//error
   }

   fseek(fp, 0, SEEK_SET);

   if ((buffer = (u8 *)malloc(filesize)) == NULL)
   {
      fclose(fp);
      return -2;
   }

   num_read = fread((void *)buffer, 1, filesize, fp);
   fclose(fp);

   for (i = 0; i < filesize; i++)
      MappedMemoryWriteByteNocache(sh, addr+i, buffer[i]);

   free(buffer);

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

int MappedMemorySave(SH2_struct *sh, const char *filename, u32 addr, u32 size)
{
   FILE *fp;
   u8 *buffer;
   u32 i;

   if (!filename)
      return -1;

   if ((fp = fopen(filename, "wb")) == NULL)
      return -1;

   if ((buffer = (u8 *)malloc(size)) == NULL)
   {
      fclose(fp);
      return -2;
   }

   for (i = 0; i < size; i++)
      buffer[i] = MappedMemoryReadByteNocache(sh, addr+i);

   fwrite((void *)buffer, 1, size, fp);
   fclose(fp);
   free(buffer);

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void FormatBackupRam(void *mem, u32 size)
{
   int i, i2;
   u32 i3;
   u8 header[32] = {
      0xFF, 'B', 0xFF, 'a', 0xFF, 'c', 0xFF, 'k',
      0xFF, 'U', 0xFF, 'p', 0xFF, 'R', 0xFF, 'a',
      0xFF, 'm', 0xFF, ' ', 0xFF, 'F', 0xFF, 'o',
      0xFF, 'r', 0xFF, 'm', 0xFF, 'a', 0xFF, 't'
   };

   // Fill in header
   for(i2 = 0; i2 < 4; i2++)
      for(i = 0; i < 32; i++)
         T1WriteByte(mem, (i2 * 32) + i, header[i]);

   // Clear the rest
   for(i3 = 0x80; i3 < size; i3+=2)
   {
      T1WriteByte(mem, i3, 0xFF);
      T1WriteByte(mem, i3+1, 0x00);
   }
}

//////////////////////////////////////////////////////////////////////////////

