/* The calls of exec that QRX OS One for Dreamcast has. */
#ifndef PROTO_EXEC_H
#define PROTO_EXEC_H
#include <exec/types.h>
#include <exec/tasks.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <exec/io.h>
#include <exec/libraries.h>
#include <exec/semaphores.h>
#include <exec/lists.h>
#include <exec/interrupts.h>
#include <stdarg.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef __NOLIBBASE__
extern struct ExecBase *SysBase;
#endif
APTR AllocMem(IPTR size, ULONG flags);
void FreeMem(APTR p, IPTR size);
APTR AllocVec(IPTR size, ULONG flags);
void FreeVec(APTR p);
IPTR AvailMem(ULONG flags);
ULONG TypeOfMem(CONST_APTR p);
APTR CreatePool(ULONG flags, IPTR puddle, IPTR threshold);
void DeletePool(APTR pool);
APTR AllocPooled(APTR pool, IPTR size);
void FreePooled(APTR pool, APTR p, IPTR size);
APTR AllocVecPooled(APTR pool, IPTR size);
void FreeVecPooled(APTR pool, APTR p);
void CopyMem(CONST_APTR s, APTR d, IPTR n);
void CopyMemQuick(CONST_APTR s, APTR d, IPTR n);
void SetMem(APTR p, UBYTE fill, IPTR n);
struct Library *OpenLibrary(CONST_STRPTR name, ULONG version);
struct Library *OldOpenLibrary(CONST_STRPTR name);
void CloseLibrary(struct Library *l);
struct Task *FindTask(CONST_STRPTR name);
BYTE SetTaskPri(struct Task *t, LONG pri);
ULONG SetSignal(ULONG set, ULONG mask);
void Signal(struct Task *t, ULONG set);
ULONG Wait(ULONG set);
BYTE AllocSignal(LONG n);
void FreeSignal(LONG n);
struct MsgPort *CreateMsgPort(void);
void DeleteMsgPort(struct MsgPort *p);
void AddPort(struct MsgPort *p);
void RemPort(struct MsgPort *p);
struct MsgPort *FindPort(CONST_STRPTR name);
void PutMsg(struct MsgPort *p, struct Message *m);
struct Message *GetMsg(struct MsgPort *p);
void ReplyMsg(struct Message *m);
struct Message *WaitPort(struct MsgPort *p);
void Forbid(void);
void Permit(void);
void Disable(void);
void Enable(void);
void AddHead(struct List *l, struct Node *n);
void AddTail(struct List *l, struct Node *n);
void Insert(struct List *l, struct Node *n, struct Node *after);
void Remove(struct Node *n);
struct Node *RemHead(struct List *l);
struct Node *RemTail(struct List *l);
void Enqueue(struct List *l, struct Node *n);
struct Node *FindName(struct List *l, CONST_STRPTR name);
struct IORequest *CreateIORequest(struct MsgPort *p, ULONG size);
void DeleteIORequest(APTR io);
LONG OpenDevice(CONST_STRPTR name, IPTR unit, struct IORequest *io, ULONG flags);
void CloseDevice(struct IORequest *io);
LONG DoIO(struct IORequest *io);
void SendIO(struct IORequest *io);
struct IORequest *CheckIO(struct IORequest *io);
LONG WaitIO(struct IORequest *io);
LONG AbortIO(struct IORequest *io);
void InitSemaphore(struct SignalSemaphore *s);
void ObtainSemaphore(struct SignalSemaphore *s);
void ObtainSemaphoreShared(struct SignalSemaphore *s);
ULONG AttemptSemaphore(struct SignalSemaphore *s);
void ReleaseSemaphore(struct SignalSemaphore *s);
APTR RawDoFmt(CONST_STRPTR fmt, APTR data, void (*put)(), APTR putdata);
void CacheClearU(void);
void CacheClearE(APTR a, IPTR n, ULONG caps);
#ifdef __cplusplus
}
#endif
#endif
