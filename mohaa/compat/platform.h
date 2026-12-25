// What q_platform.h of the engine wants to know about the Dreamcast. Read
// before every file; on the PC the engine finds out by itself.
#pragma once
#ifdef __DREAMCAST__
#define OS_STRING "dreamcast"
#define ARCH_STRING "sh4"
#define ID_INLINE inline
#define PATH_SEP '/'
#define DLL_EXT ".so"
#define EXE_EXT ""
#define Q3_LITTLE_ENDIAN
#endif

#ifndef __cplusplus
void Com_InitGameSpy(void);
#endif
