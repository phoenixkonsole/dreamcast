/* The calls of dos that QRX OS One for Dreamcast has. */
#ifndef PROTO_DOS_H
#define PROTO_DOS_H
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosasl.h>
#include <dos/exall.h>
#include <dos/filehandler.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/datetime.h>
#include <dos/rdargs.h>
#include <dos/var.h>
#include <utility/tagitem.h>
#include <stdarg.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef __NOLIBBASE__
extern struct DosLibrary *DOSBase;
#endif
BPTR OpenFromLock(BPTR lock);
LONG MatchFirst(CONST_STRPTR pat, struct AnchorPath *ap);
LONG MatchNext(struct AnchorPath *ap);
void MatchEnd(struct AnchorPath *ap);
LONG StrToDate(struct DateTime *d);
LONG ChangeMode(ULONG type, BPTR obj, ULONG mode);
LONG SetFileDate(CONST_STRPTR name, const struct DateStamp *d);
struct DosList *LockDosList(ULONG flags);
void UnLockDosList(ULONG flags);
struct DosList *FindDosEntry(struct DosList *l, CONST_STRPTR name, ULONG flags);
struct DosList *NextDosEntry(struct DosList *l, ULONG flags);
BPTR Open(CONST_STRPTR name, LONG mode);
LONG Close(BPTR f);
LONG Read(BPTR f, APTR buf, LONG n);
LONG Write(BPTR f, CONST_APTR buf, LONG n);
LONG Seek(BPTR f, LONG pos, LONG mode);
LONG SetFileSize(BPTR f, LONG off, LONG mode);
BPTR Input(void);
BPTR Output(void);
BPTR SelectInput(BPTR f);
BPTR SelectOutput(BPTR f);
LONG IsInteractive(BPTR f);
LONG WaitForChar(BPTR f, LONG us);
LONG SetMode(BPTR f, LONG raw);
LONG Flush(BPTR f);
LONG FGetC(BPTR f);
LONG FPutC(BPTR f, LONG c);
LONG UnGetC(BPTR f, LONG c);
STRPTR FGets(BPTR f, STRPTR buf, ULONG n);
LONG FPuts(BPTR f, CONST_STRPTR s);
LONG FRead(BPTR f, APTR buf, ULONG size, ULONG n);
LONG FWrite(BPTR f, CONST_APTR buf, ULONG size, ULONG n);
LONG PutStr(CONST_STRPTR s);
LONG WriteChars(CONST_STRPTR s, ULONG n);
LONG Printf(CONST_STRPTR fmt, ...);
LONG FPrintf(BPTR f, CONST_STRPTR fmt, ...);
LONG VPrintf(CONST_STRPTR fmt, IPTR *args);
LONG VFPrintf(BPTR f, CONST_STRPTR fmt, IPTR *args);
BPTR Lock(CONST_STRPTR name, LONG mode);
void UnLock(BPTR l);
BPTR DupLock(BPTR l);
BPTR ParentDir(BPTR l);
LONG SameLock(BPTR a, BPTR b);
LONG Examine(BPTR l, struct FileInfoBlock *fib);
LONG ExNext(BPTR l, struct FileInfoBlock *fib);
LONG ExamineFH(BPTR f, struct FileInfoBlock *fib);
LONG Info(BPTR l, struct InfoData *d);
LONG NameFromLock(BPTR l, STRPTR buf, LONG n);
BPTR CurrentDir(BPTR l);
BPTR CreateDir(CONST_STRPTR name);
LONG DeleteFile(CONST_STRPTR name);
LONG Rename(CONST_STRPTR a, CONST_STRPTR b);
LONG SetProtection(CONST_STRPTR name, ULONG prot);
LONG SetComment(CONST_STRPTR name, CONST_STRPTR c);
LONG IoErr(void);
LONG SetIoErr(LONG e);
LONG Fault(LONG code, CONST_STRPTR head, STRPTR buf, LONG n);
LONG PrintFault(LONG code, CONST_STRPTR head);
struct RDArgs *ReadArgs(CONST_STRPTR tmpl, IPTR *array, struct RDArgs *rda);
void FreeArgs(struct RDArgs *rda);
STRPTR GetArgStr(void);
void Delay(ULONG ticks);
struct DateStamp *DateStamp(struct DateStamp *d);
LONG DateToStr(struct DateTime *d);
LONG CompareDates(const struct DateStamp *a, const struct DateStamp *b);
ULONG CheckSignal(LONG mask);
void Exit(LONG code);
STRPTR FilePart(CONST_STRPTR p);
STRPTR PathPart(CONST_STRPTR p);
LONG AddPart(STRPTR dir, CONST_STRPTR file, ULONG n);
APTR AllocDosObject(ULONG type, const struct TagItem *tags);
APTR AllocDosObjectTags(ULONG type, Tag t, ...);
void FreeDosObject(ULONG type, APTR p);
LONG StrToLong(CONST_STRPTR s, LONG *v);
LONG ParsePattern(CONST_STRPTR s, STRPTR d, LONG n);
LONG ParsePatternNoCase(CONST_STRPTR s, STRPTR d, LONG n);
LONG MatchPattern(CONST_STRPTR pat, CONST_STRPTR s);
LONG MatchPatternNoCase(CONST_STRPTR pat, CONST_STRPTR s);
LONG GetVar(CONST_STRPTR name, STRPTR buf, LONG n, LONG flags);
LONG SetVar(CONST_STRPTR name, CONST_STRPTR v, LONG n, LONG flags);
LONG DeleteVar(CONST_STRPTR name, ULONG flags);
LONG SystemTagList(CONST_STRPTR cmd, const struct TagItem *tags);
LONG SystemTags(CONST_STRPTR cmd, Tag t, ...);
LONG Execute(CONST_STRPTR cmd, BPTR in, BPTR out);
struct Process *CreateNewProc(const struct TagItem *tags);
struct Process *CreateNewProcTags(Tag t, ...);
#ifdef __cplusplus
}
#endif
#endif
