#ifdef _arch_dreamcast
#include <kos.h>
#undef LIST_HEAD
#undef HZ
#endif
// Files, classes, time and messages for the Serious Engine. Takes the place of
// Engine/Base/Unix and Engine/Base/SDL.
#include <Engine/Engine.h>
#include <Engine/Base/DynamicLoader.h>
#include <Engine/Base/FileSystem.h>
#include <Engine/Base/SDL/SDLEvents.h>

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef _arch_dreamcast
#include <kos/thread.h>
#include <arch/arch.h>
#define SAM_DATA "/cd/"
#endif

// ------------------------------------------------------------------ classes

struct SamClass { const char *name; void *symbol; };
extern const SamClass samClasses[];  // sorted by name, see tools/gen_classes.py
extern const int samClassCount;

namespace {

// All classes are part of the program, so there is one loader for everything.
class StaticLoader : public CDynamicLoader {
public:
    StaticLoader() : failed(FALSE) {}
    virtual void *FindSymbol(const char *name) {
        int low = 0, high = samClassCount - 1;
        while (low <= high) {
            const int middle = (low + high) / 2;
            const int order = strcmp(name, samClasses[middle].name);
            if (order == 0) return samClasses[middle].symbol;
            if (order < 0) high = middle - 1; else low = middle + 1;
        }
        failed = TRUE;
        return NULL;
    }
    virtual const char *GetError(void) { return failed ? "not part of the program" : NULL; }
private:
    BOOL failed;
};

}

CDynamicLoader *CDynamicLoader::GetInstance(const char *) { return new StaticLoader; }
CTFileName CDynamicLoader::ConvertLibNameToPlatform(const char *name) { return CTString(name); }

// -------------------------------------------------------------------- files

CFileSystem *_pFileSystem = NULL;

namespace {

class SamFileSystem : public CFileSystem {
public:
    virtual void GetExecutablePath(char *buffer, ULONG size) { snprintf(buffer, size, "%sBin/sam", Root()); }
    // no hard disk: nothing the engine writes to the user directory is kept
    virtual void GetUserDirectory(char *buffer, ULONG size) {
#ifdef _arch_dreamcast
        snprintf(buffer, size, "/ram/");
#else
        snprintf(buffer, size, "%sUser/", Root());
#endif
    }
    virtual CDynamicArray<CTString> *FindFiles(const char *directory, const char *wildcard) {
        CDynamicArray<CTString> *found = new CDynamicArray<CTString>;
        DIR *d = opendir(directory);
        if (d == NULL) return found;
        while (struct dirent *entry = readdir(d)) {
            CTString name(entry->d_name);
            if (name.Matches(wildcard)) *found->New() = name;
        }
        closedir(d);
        return found;
    }
private:
    static const char *Root() {
#ifdef _arch_dreamcast
        return SAM_DATA;
#else
        static char root[MAX_PATH];
        if (!root[0]) {
            const char *data = getenv("SAM_DATA");
            snprintf(root, sizeof(root), "%s/", data != NULL ? data : ".");
        }
        return root;
#endif
    }
};

}

CFileSystem *CFileSystem::GetInstance(const char *, const char *) { return new SamFileSystem; }
const char *CFileSystem::GetDirSeparator(void) { return "/"; }
BOOL CFileSystem::IsDummyFile(const char *name) { return !strcmp(name, ".") || !strcmp(name, ".."); }
BOOL CFileSystem::Exists(const char *name) {
    struct stat s;
    return stat(name, &s) == 0;
}
BOOL CFileSystem::IsDirectory(const char *name) {
    struct stat s;
    return stat(name, &s) == 0 && S_ISDIR(s.st_mode);
}

// --------------------------------------------------------- time and messages

void CTimer::Sleep(DWORD milliseconds) {
#ifdef _arch_dreamcast
    thd_sleep(milliseconds);
#else
    usleep(milliseconds * 1000);
#endif
}

#ifdef _arch_dreamcast
extern "C" char _executable_start, _etext;
// Addresses in the program that stand on the stack: the callers and a few old
// ones. sam/tools/trace.sh turns them into names.
void Sam_Trace(void) {
    const unsigned *p = static_cast<const unsigned *>(__builtin_frame_address(0));
    printf("[SAM] trace");
    for (int found = 0; found < 40 && (reinterpret_cast<unsigned>(p) & 0xffffff) < 0xfffff0; ++p) {
        if (*p < 0x8c010000 || *p >= reinterpret_cast<unsigned>(&_etext) || (*p & 1)) continue;
        // a return address follows jsr or bsr/bsrf and their delay slot
        const unsigned short call = reinterpret_cast<const unsigned short *>(*p)[-2];
        if ((call & 0xf0ff) != 0x400b && (call & 0xf000) != 0xb000 && (call & 0xf0ff) != 0x0003) continue;
        printf(" %x", *p);
        ++found;
    }
    printf("\n");
}
static void Crash(irq_t code, irq_context_t *context, void *) {
    printf("[SAM] exception %x at %x, called from %x\n", static_cast<unsigned>(code), static_cast<unsigned>(context->pc), static_cast<unsigned>(context->pr));
    const unsigned *p = reinterpret_cast<const unsigned *>(context->r[15]);
    printf("[SAM] trace %x %x", static_cast<unsigned>(context->pc), static_cast<unsigned>(context->pr));
    for (int i = 0, found = 0; i < 2000 && found < 40; ++i) {
        const unsigned a = p[i];
        if (a < 0x8c010000 || a >= reinterpret_cast<unsigned>(&_etext) || (a & 1)) continue;
        const unsigned short call = reinterpret_cast<const unsigned short *>(a)[-2];
        if ((call & 0xf0ff) != 0x400b && (call & 0xf000) != 0xb000 && (call & 0xf0ff) != 0x0003) continue;
        printf(" %x", a);
        ++found;
    }
    printf("\n[SAM] end\n");
    arch_exit();
}
void Sam_CatchCrashes(void) {
    static const irq_t codes[] = { EXC_DATA_ADDRESS_READ, EXC_DATA_ADDRESS_WRITE, EXC_ILLEGAL_INSTR, EXC_FPU, EXC_DTLB_MISS_READ, EXC_DTLB_MISS_WRITE, EXC_INSTR_ADDRESS, EXC_SLOT_ILLEGAL_INSTR };
    for (unsigned i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i) irq_set_handler(codes[i], Crash, NULL);
}
#else
void Sam_Trace(void) {}
#endif

void Sam_Message(int kind, const char *text) {
    if (kind == 0) Sam_Trace();
    static const char *const names[] = { "error", "warning", "information" };
    printf("[SAM] %s: %s\n", names[kind], text);
    fflush(stdout);
}

SDL_EventType WM_SYSKEYDOWN, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_RBUTTONDOWN, WM_RBUTTONUP, WM_PAINT;

// The menu and the console of the PC version read messages. There are none here.
BOOL PeekMessage(MSG *, void *, UINT, UINT, UINT) { return FALSE; }
void TranslateMessage(MSG *) {}
void DispatchMessage(MSG *) {}
SHORT GetKeyState(int) { return 0; }
SHORT GetAsyncKeyState(int) { return 0; }
BOOL GetCursorPos(LPPOINT point) { point->x = point->y = 0; return TRUE; }
BOOL ScreenToClient(void *, LPPOINT) { return TRUE; }
int ShowCursor(BOOL) { return -1; }
BOOL IsIconic(void *) { return FALSE; }

#ifdef _arch_dreamcast
// no network game and no server list
extern "C" {
int gethostname( char *str, size_t slMax) { if( slMax) str[0] = 0;  return -1; }
int pthread_create( void*, const void*, void*(*)(void*), void*) { return -1; }
int pthread_detach( unsigned long) { return -1; }
}
#endif
