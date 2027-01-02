/* What PCSX asks its frontend for: messages, its plugins by name, opening and closing them.
 * Part of the PlayStation emulator. SPDX-License-Identifier: GPL-2.0-or-later */
#include <kos.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <libpcsxcore/psxcommon.h>
#include <libpcsxcore/plugins.h>
#include <libpcsxcore/cdrom-async.h>
#include <libpcsxcore/psxcounters.h>
#include <libpcsxcore/spu.h>
#include "playstation.h"

void SysPrintf(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }
void SysMessage(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); }

/* gpulib and sound.c are in the program; their functions are only needed as addresses here, PCSX knows the types */
#define GPU(x) x(GPUinit) x(GPUshutdown) x(GPUopen) x(GPUclose) x(GPUreadData) x(GPUreadDataMem) x(GPUreadStatus) x(GPUwriteData) x(GPUwriteDataMem) \
	x(GPUwriteStatus) x(GPUdmaChain) x(GPUfreeze) x(GPUvBlank) x(GPUgetScreenInfo)
#define SPU(x) x(SPUinit) x(SPUshutdown) x(SPUopen) x(SPUclose) x(SPUwriteRegister) x(SPUreadRegister) x(SPUwriteDMAMem) x(SPUreadDMAMem) \
	x(SPUplayADPCMchannel) x(SPUfreeze) x(SPUregisterCallback) x(SPUregisterScheduleCb) x(SPUasync) x(SPUplayCDDAchannel) x(SPUsetCDvol)
#define EXTERN(n) extern char in_##n[] __asm__("_" #n);
#define ENTRY(n) { #n, in_##n },
GPU(EXTERN) SPU(EXTERN)
static void nothing(void) { }
static const struct { const char *name; void *at; } table[] = { GPU(ENTRY) SPU(ENTRY) { "SPUconfigure", nothing } };
static const char *error;
void *SysLoadLibrary(const char *n) { return (void *)table; }
void *SysLoadSym(void *lib, const char *n) {
	for (unsigned i = 0; i < sizeof table / sizeof *table; i++) if (!strcmp(table[i].name, n)) return table[i].at;
	error = "not there"; return NULL;
}
const char *SysLibError(void) { const char *e = error; error = NULL; return e; }
void SysCloseLibrary(void *lib) { }

int OpenPlugins(int cards) {
	extern void plugin_call_rearmed_cbs(void), gpu_clean(void);
	if (cdra_open() < 0 || SPU_open() < 0) return -1;
	SPU_registerCallback(SPUirq); SPU_registerScheduleCb(SPUschedule);
	plugin_call_rearmed_cbs(); gpu_clean();
	GPU_writeStatus(0);                                             /* as after switching on */
	return GPU_open(NULL, "PS", NULL) < 0 ? -1 : 0;
}
void ClosePlugins(void) { GPU_close(); SPU_close(); cdra_close(); }
void ResetPlugins(void) { ClosePlugins(); ReleasePlugins(); LoadPlugins(); OpenPlugins(1); }

mode_t umask(mode_t m) { return 0; }
int chmod(const char *p, mode_t m) { return 0; }
void lightrec_code_inv(void *p, uint32_t n) { icache_sync_range((uintptr_t)p, n); }
