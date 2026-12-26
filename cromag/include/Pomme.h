/* The Mac calls that Cro-Mag Rally still makes, done by sys/pomme.c and sys/sound.c. MIT licence. */
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef int8_t SignedByte, SInt8; typedef int16_t SInt16, OSErr, ScriptCode, ShortFixed; typedef int32_t SInt32, Fixed, Fract, OSStatus;
typedef uint8_t Byte, UInt8, Boolean; typedef uint16_t UInt16; typedef uint32_t UInt32, OSType, ResType, FourCharCode;
typedef struct { UInt32 lo, hi; } UnsignedWide;
typedef char *Ptr, **Handle, *StringPtr; typedef long Size; typedef Handle AliasHandle;
typedef char Str15[16], Str31[32], Str32[33], Str63[64], Str255[256];
typedef struct { SInt16 v, h; } Point; typedef struct { SInt16 top, left, bottom, right; } Rect;
typedef struct { short vRefNum; long parID; char cName[64]; } FSSpec;
typedef struct { UInt8 nonRelRev, stage, minorAndBugRev, majorRev; } NumVersion;
typedef void *WindowPtr, *GWorldPtr;
typedef struct { uint16_t red, green, blue; } RGBColor;

typedef struct { unsigned short cmd; short param1; union { long param2; Ptr ptr; }; } SndCommand;
typedef struct { Boolean scChannelBusy, scChannelPaused; } SCStatus, *SCStatusPtr;
typedef struct SndChannel *SndChannelPtr; typedef Handle SndListHandle;
typedef void (*SndCallBackProcPtr)(SndChannelPtr, SndCommand *); typedef void (*FilePlayCompletionUPP)(SndChannelPtr);

/* doubles are slow here */
#define sin sinf
#define cos cosf
#define tan tanf
#define asin asinf
#define acos acosf
#define atan atanf
#define atan2 atan2f
#define sqrt sqrtf
#define fabs fabsf
#define pow powf
#define exp expf
#define log logf
#define floor floorf
#define ceil ceilf
#define fmod fmodf
#define round roundf

#define nil NULL
#define POMME_NORETURN _Noreturn
#define __fres(x) (1.0f / (x))
#define __fabs(x) fabsf(x)
static inline float __frsqrte(float f) { __asm__("fsrra %0" : "+f"(f)); return f; }

enum { noErr = 0, ioErr = -36, eofErr = -39, fnfErr = -43, unimpErr = -4, badFileFormat = -208, memFullErr = -108, resNotFound = -192 };
enum { fsRdPerm = 1, fsWrPerm = 2, fsRdWrPerm = 3, fsFromStart = 1, fsFromLEOF = 2, fsFromMark = 3 };
enum { kFullVolume = 0x100 };
enum { smSystemScript = -1, everyEvent = 0xffff };
enum { quietCmd = 3, flushCmd = 4, callBackCmd = 13, volumeCmd = 46, bufferCmd = 81, rateMultiplierCmd = 86,
       pommeSetLoopCmd = 0x7001, pommePausePlaybackCmd, pommeResumePlaybackCmd,
       sampledSynth = 5, initMono = 0x80, initStereo = 0xc0, initNoInterp = 4, initChanLeft = 2, initChanRight = 3 };

OSErr FSMakeFSSpec(short, long, const char *path, FSSpec *);
short FSpOpenResFile(const FSSpec *, char); OSErr FSpOpenDF(const FSSpec *, char, short *);
OSErr FSRead(short, long *, Ptr); OSErr FSClose(short); OSErr GetEOF(short, long *); OSErr SetFPos(short, short, long);
OSErr ResError(void); void CloseResFile(short); Handle GetResource(ResType, short); void ReleaseResource(Handle);
#define UseResFile(f) ((void)(f))
#define DetachResource(h) ((void)(h))
#define HLock(h) ((void)(h))
#define HLockHi(h) ((void)(h))
#define HUnlock(h) ((void)(h))
#define HideCursor() ((void)0)
#define InitCursor() ((void)0)
#define FlushEvents(a, b) ((void)0)
#define SysBeep(a) ((void)0)
#define BlockMove(s, d, n) ((void)memmove(d, s, n))
#define kOnSystemDisk 0
#define kPreferencesFolderType 0
#define kDontCreateFolder 0
#define FindFolder(a, b, c, v, d) (*(v) = 0, *(d) = 0, noErr)
#define DirCreate(a, b, c, d) noErr
Handle NewHandle(Size), NewHandleClear(Size); Size GetHandleSize(Handle); void SetHandleSize(Handle, Size); void DisposeHandle(Handle);
_Noreturn void ExitToShell(void);
void Microseconds(UnsignedWide *); UInt32 TickCount(void); void GetDateTime(unsigned long *);

OSErr SndNewChannel(SndChannelPtr *, short, long, SndCallBackProcPtr); OSErr SndDisposeChannel(SndChannelPtr, Boolean);
OSErr SndChannelStatus(SndChannelPtr, short, SCStatusPtr); OSErr SndDoImmediate(SndChannelPtr, const SndCommand *);
OSErr SndStartFilePlay(SndChannelPtr, short, short, long, Ptr, void *, FilePlayCompletionUPP, Boolean); OSErr SndStopFilePlay(SndChannelPtr, Boolean);
#define SndDoCommand(c, m, w) SndDoImmediate(c, m)
SndListHandle Pomme_SndLoadFileAsResource(short);
#define GetSoundHeaderOffset(h, o) ((void)(*(o) = 0))
#define Pomme_DecompressSoundResource(h, o) ((void)0)

/* the data stays big-endian, as on the Mac */
static inline uint16_t UnpackU16BE(const void *p) { const uint8_t *b = p; return b[0] << 8 | b[1]; }
static inline uint32_t UnpackU32BE(const void *p) { uint32_t v; memcpy(&v, p, 4); return __builtin_bswap32(v); }
static inline int16_t UnpackI16BE(const void *p) { return UnpackU16BE(p); }
static inline int32_t UnpackI32BE(const void *p) { return UnpackU32BE(p); }
static inline uint32_t UnpackU32BEInPlace(void *p) { uint32_t v = UnpackU32BE(p); memcpy(p, &v, 4); return v; }
static inline int32_t UnpackI32BEInPlace(void *p) { return UnpackU32BEInPlace(p); }
int ByteswapInts(int size, int count, void *);
#define UnpackIntsBE ByteswapInts
int UnpackStructs(const char *format, int size, int count, void *);

/* what a player keeps, on a memory card */
OSErr DC_Load(const char *name, const char *magic, void *to, long size);
OSErr DC_Save(const char *name, const char *magic, const void *from, long size);
