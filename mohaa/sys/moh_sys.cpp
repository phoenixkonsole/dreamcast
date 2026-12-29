// System layer of the engine (OpenMoHAA) for KallistiOS and 32-bit Linux. The
// game logic is linked into the program. After the one of the port of Return to
// Castle Wolfenstein in this project. GPL 2 or later, like the engine.
#include "../../engine/mohaa/code/qcommon/q_shared.h"
#include "../../engine/mohaa/code/qcommon/qcommon.h"
#include "moh_game.h"
#include <dirent.h>
#include <errno.h>
#include <malloc.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#ifdef __DREAMCAST__
#define matrix_t kos_matrix_t          // the engine has another one
#include <kos.h>
#undef matrix_t
#include "../../dc/sys/dc_crash.h"
#define BASE_PATH "/cd"
#define HOME_PATH "/ram"
#else
#define BASE_PATH "."
#define HOME_PATH "/tmp"
#endif

extern "C" {
void *GetGameAPI(void *parms);

void *Sys_GetGameAPI(void *parms) { return GetGameAPI(parms); }
void Sys_UnloadGame(void) {}
void *Sys_GetCGameAPI(void *) { return nullptr; }
void Sys_UnloadCGame(void) {}
void Sys_UnloadDll(void *) {}
qboolean Sys_DllExtension(const char *) { return qfalse; }

int MOH_testClock = -1;                 // the PC test counts its own time

int Sys_Milliseconds(void) {
    if (MOH_testClock >= 0) return MOH_testClock;
    static long base;
    timeval tv;
    gettimeofday(&tv, nullptr);
    if (!base) base = tv.tv_sec;
    return (tv.tv_sec - base) * 1000 + tv.tv_usec / 1000;
}
unsigned MOH_slept;                     // microseconds
void Sys_Sleep(int ms) {
    if (MOH_testClock >= 0) { MOH_testClock += ms > 0 ? ms : 1; return; }
    timeval a, b;
    gettimeofday(&a, nullptr);
    if (ms > 0) usleep(ms * 1000);
    gettimeofday(&b, nullptr);
    MOH_slept += (b.tv_sec - a.tv_sec) * 1000000 + b.tv_usec - a.tv_usec;
}
void NET_Sleep(int ms) { Sys_Sleep(ms > 5 ? 5 : ms); }

void Sys_Print(const char *msg) { fputs(msg, stdout); fflush(stdout); }
void Sys_Error(const char *fmt, ...) {
    va_list ap;
    static char text[400];
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    printf("[moh] Error: %s\n", text);
    const char *stage = MOH_stage;
    MOH_Memory("at the error");
    MOH_stage = stage;
    fflush(stdout);
#ifdef __DREAMCAST__
    DC_CrashText(text);
#endif
    exit(3);
}
void Sys_Quit(void) { printf("[moh] quit\n"); fflush(stdout); exit(0); }
void Sys_Init(void) {}
void Sys_ProcessBackgroundTasks(void) {}
void Sys_PumpMessageLoop(void) {}
void Sys_ShowConsole(int, qboolean) {}
void Sys_DebugPrint(const char *) {}
void Sys_CloseMutex(void) {}
qboolean Sys_RandomBytes(byte *, int) { return qfalse; }
char *Sys_GetClipboardData(void) { return nullptr; }
char *Sys_ConsoleInput(void) { return nullptr; }
qboolean Sys_LowPhysicalMemory(void) { return qtrue; }
cpuFeatures_t Sys_GetProcessorFeatures(void) { return cpuFeatures_t(0); }
void Sys_SetEnv(const char *, const char *) {}
dialogResult_t Sys_Dialog(dialogType_t, const char *message, const char *title) { Com_Printf("%s: %s\n", title, message); return DR_OK; }
qboolean Sys_OpenFolderInFileManager(const char *, qboolean) { return qfalse; }
void Sys_RemovePIDFile(const char *) {}
void Sys_InitPIDFile(const char *) {}
qboolean SaveRegistryInfo(qboolean, const char *, void *, long) { return qtrue; }
void S_ClearSoundBuffer(void) {}
qboolean S_IsSoundPlaying(int, const char *) { return qfalse; }
void Com_InitGameSpy(void) {}
void IN_Frame(void) {}
qboolean IsFirstRun(void) { return qfalse; }
qboolean IsNewConfig(void) { return qfalse; }
qboolean LoadRegistryInfo(qboolean, const char *, void *, long *) { return qfalse; }
void RecoverLostAutodialData(void) {}
void SetBelowNormalThreadPriority(void) {}
void SetNormalThreadPriority(void) {}
void VM_Forced_Unload_Start(void) {}
void VM_Forced_Unload_Done(void) {}
void NET_JoinMulticast6(void) {}

// -------------------------------------------------------------------- files

static char basePath[] = BASE_PATH, homePath[] = HOME_PATH, nowhere[] = "";
char *Sys_DefaultInstallPath(void) { return basePath; }
char *Sys_DefaultAppPath(void) { return basePath; }
char *Sys_DefaultHomeConfigPath(void) { return homePath; }
char *Sys_DefaultHomeDataPath(void) { return homePath; }
char *Sys_DefaultHomeStatePath(void) { return homePath; }
char *Sys_SteamPath(void) { return nowhere; }
char *Sys_GogPath(void) { return nowhere; }
char *Sys_MicrosoftStorePath(void) { return nowhere; }
char *Sys_Cwd(void) { return basePath; }
FILE *Sys_Mkfifo(const char *) { return nullptr; }

FILE *Sys_FOpen(const char *path, const char *mode) {
    struct stat st;
#ifdef __DREAMCAST__
    if (!strncmp(path, "/ram/", 5)) {       // the RAM disk has no folders
        static char flat[MAX_OSPATH];
        Q_strncpyz(flat, path, sizeof(flat));
        for (char *c = flat + 5; *c; ++c) if (*c == '/') *c = '_';
        return fopen(flat, mode);
    }
#endif
    if (mode[0] == 'r' && (stat(path, &st) || S_ISDIR(st.st_mode))) return nullptr;
    return fopen(path, mode);
}
qboolean Sys_Mkdir(const char *path) { return qboolean(!strncmp(path, "/ram", 4) || !mkdir(path, 0750) || errno == EEXIST); }

char **Sys_ListFiles(const char *dir, const char *ext, const char *filter, int *num, qboolean folders) {
    constexpr int most = 512;
    static char *found[most];
    int n = 0;
    *num = 0;
    DIR *f = opendir(dir);
    if (!f) return nullptr;
    if (!ext) ext = "";
    if (!strcmp(ext, "/")) { ext = ""; folders = qtrue; }
    int tail = strlen(ext);
    while (dirent *d = readdir(f)) {
        char path[MAX_OSPATH];
        struct stat st;
        int length = strlen(d->d_name);
        Com_sprintf(path, sizeof(path), "%s/%s", dir, d->d_name);
        if (n == most - 1 || stat(path, &st) || (S_ISDIR(st.st_mode) != 0) != (folders != 0)) continue;
        if (filter && *filter ? !Com_FilterPath(filter, d->d_name, qfalse) : (length < tail || Q_stricmp(d->d_name + length - tail, ext))) continue;
        found[n++] = CopyString(d->d_name);
    }
    closedir(f);
    if (!n) return nullptr;
    char **list = static_cast<char **>(Z_Malloc((n + 1) * sizeof(*list)));
    memcpy(list, found, n * sizeof(*list));
    list[n] = nullptr;
    *num = n;
    return list;
}
void Sys_FreeFileList(char **list) {
    if (!list) return;
    for (int i = 0; list[i]; ++i) Z_Free(list[i]);
    Z_Free(list);
}

// ------------------------------------------ network: the loopback of net_chan.c

void NET_Init(void) {}
void NET_Shutdown(void) {}
void NET_Config(qboolean) {}
void NET_Restart_f(void) {}
qboolean NET_CompareBaseAdrMask(netadr_t a, netadr_t b, int) { return qboolean(a.type == b.type && a.type == NA_LOOPBACK); }
qboolean NET_CompareBaseAdr(netadr_t a, netadr_t b) { return NET_CompareBaseAdrMask(a, b, -1); }
qboolean NET_CompareAdr(netadr_t a, netadr_t b) { return NET_CompareBaseAdrMask(a, b, -1); }
qboolean NET_IsLocalAddress(netadr_t a) { return qboolean(a.type == NA_LOOPBACK); }
const char *NET_AdrToString(netadr_t a) { return a.type == NA_LOOPBACK ? "loopback" : "none"; }
const char *NET_AdrToStringwPort(netadr_t a) { return NET_AdrToString(a); }
void Sys_SendPacket(int, const void *, netadr_t) {}
qboolean Sys_StringToAdr(const char *, netadr_t *, netadrtype_t) { return qfalse; }
qboolean Sys_IsLANAddress(netadr_t) { return qtrue; }
void Sys_ShowIP(void) {}

// ------------------------------------------------------------------- memory

extern unsigned MOH_smallPages, MOH_smallUsed;      // moh_small.cpp
extern int tiki_skelMade;      // tiki_cache.cpp
const char *MOH_stage = "start";        // for moh_crash.cpp
void MOH_Memory(const char *when) {
    MOH_stage = when;
    struct mallinfo m = mallinfo();
    printf("[mem] %-28s heap in use %8lu, reserved %8lu", when, (unsigned long)(m.uordblks + m.hblkhd), (unsigned long)(m.arena + m.hblkhd));
#ifdef __DREAMCAST__
    printf(", program %8lu, free for more %8lu", (unsigned long)((uintptr_t)end - 0x8c010000), (unsigned long)(_arch_mem_top - THD_KERNEL_STACK_SIZE - (uintptr_t)sbrk(0)));
    printf(", small pieces %u in %u", MOH_smallUsed, MOH_smallPages * 4096);
#endif
    printf(", %d skeletons made\n", tiki_skelMade);
    fflush(stdout);
}
}
