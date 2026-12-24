/* exec.library, utility.library, timer.device: tasks, signals, ports, lists, memory */
#include "aros_int.h"
#include <exec/errors.h>
#include <exec/execbase.h>

struct ATask { struct Process pr; int idle; void *proc; struct ATask *next; };
static struct ATask *tasks;
static struct ExecBase execbase;
struct ExecBase *SysBase = &execbase;
extern struct IntuitionBase *IntuitionBase;
extern struct GfxBase *GfxBase;
static struct Library dosbase, utilbase, cgxbase, timerbase, gtbase, dfbase, laybase, kmbase;
struct DosLibrary *DOSBase = (struct DosLibrary *)&dosbase;
struct UtilityBase *UtilityBase = (struct UtilityBase *)&utilbase;
struct Library *CyberGfxBase = &cgxbase, *GadToolsBase = &gtbase, *DiskfontBase = &dfbase, *LayersBase = &laybase, *KeymapBase = &kmbase;
struct Device *TimerBase = (struct Device *)&timerbase;
static struct List pubports;

/* ------------------------------------------------------------------ tasks and signals */
static void proc_gone(void *proc)
{
    struct ATask **pp, *t;
    int s;
    aros_intui_gone(proc);
    s = krn_lock();
    for (pp = &tasks; (t = *pp); ) if (t->proc == proc) { *pp = t->next; krn_free(t); } else pp = &t->next;
    krn_unlock(s);
}
static void proc_break(void *proc)
{
    struct ATask *t;
    int s = krn_lock();
    for (t = tasks; t; t = t->next) if (t->proc == proc) { t->pr.pr_Task.tc_SigRecvd |= SIGBREAKF_CTRL_C; krn_wake(t); }
    krn_unlock(s);
}
struct ATask *aros_task(void)
{
    struct ATask *t = krn_tls();
    int s;
    if (t) return t;
    t = krn_malloc(sizeof *t);
    if (!t) return NULL;
    t->proc = krn_proc();
    t->pr.pr_Task.tc_Node.ln_Type = NT_PROCESS;
    t->pr.pr_Task.tc_Node.ln_Name = (char *)krn_name();
    t->pr.pr_Task.tc_State = TS_RUN;
    t->pr.pr_Task.tc_SigAlloc = 0xFFFF;
    t->pr.pr_MsgPort.mp_Node.ln_Type = NT_MSGPORT;
    t->pr.pr_MsgPort.mp_SigBit = SIGB_DOS;
    t->pr.pr_MsgPort.mp_SigTask = t;
    NEWLIST(&t->pr.pr_MsgPort.mp_MsgList);
    t->pr.pr_CLI = (BPTR)1;                             /* started from a console: argc and ReadArgs() are filled */
    s = krn_lock(); t->next = tasks; tasks = t; krn_unlock(s);
    krn_set_tls(t);
    krn_on_exit(proc_gone);
    krn_on_break(proc_break);
    return t;
}
struct Task *FindTask(CONST_STRPTR name)
{
    struct ATask *t;
    if (!name) return &aros_task()->pr.pr_Task;
    for (t = tasks; t; t = t->next) if (t->pr.pr_Task.tc_Node.ln_Name && !strcmp(t->pr.pr_Task.tc_Node.ln_Name, name)) return &t->pr.pr_Task;
    return NULL;
}
BYTE SetTaskPri(struct Task *t, LONG pri) { BYTE o = t->tc_Node.ln_Pri; t->tc_Node.ln_Pri = pri; return o; }
ULONG SetSignal(ULONG set, ULONG mask)
{
    struct Task *t = FindTask(NULL);
    int s = krn_lock();
    ULONG o = t->tc_SigRecvd;
    t->tc_SigRecvd = (o & ~mask) | (set & mask);
    krn_unlock(s);
    return o;
}
void Signal(struct Task *t, ULONG set) { int s = krn_lock(); t->tc_SigRecvd |= set; if (t->tc_SigRecvd & t->tc_SigWait) krn_wake(t); krn_unlock(s); }
ULONG Wait(ULONG set)
{
    struct Task *t = FindTask(NULL);
    ULONG r;
    for (;;) {
        int s = krn_lock();
        r = t->tc_SigRecvd & set;
        if (r) { t->tc_SigRecvd &= ~r; t->tc_SigWait = 0; krn_unlock(s); return r; }
        t->tc_SigWait = set;
        krn_block(t, 500);
        krn_unlock(s);
        if (qrx_broken()) {                             /* CTRL-C ends programs that would wait for ever */
            if (set & SIGBREAKF_CTRL_C) return SIGBREAKF_CTRL_C;
            if (++((struct ATask *)t)->idle > 1) qrx_exit(RETURN_FAIL);
        }
    }
}
BYTE AllocSignal(LONG n)
{
    struct Task *t = FindTask(NULL);
    if (n < 0) for (n = 31; n >= 0 && (t->tc_SigAlloc & (1u << n)); n--) ;
    else if (t->tc_SigAlloc & (1u << n)) return -1;
    if (n < 0) return -1;
    t->tc_SigAlloc |= 1u << n; t->tc_SigRecvd &= ~(1u << n);
    return n;
}
void FreeSignal(LONG n) { if (n >= 0) FindTask(NULL)->tc_SigAlloc &= ~(1u << n); }
void Forbid(void) { krn_forbid(); }
void Permit(void) { krn_permit(); }
void Disable(void) { krn_forbid(); }
void Enable(void) { krn_permit(); }

/* ------------------------------------------------------------------ memory */
APTR AllocMem(IPTR n, ULONG f) { void *p = qrx_malloc(n ? n : 1); if (p && (f & MEMF_CLEAR)) memset(p, 0, n); return p; }
void FreeMem(APTR p, IPTR n) { qrx_free(p); }
APTR AllocVec(IPTR n, ULONG f) { return AllocMem(n, f); }
void FreeVec(APTR p) { qrx_free(p); }
IPTR AvailMem(ULONG f) { uint32_t a, t; qrx_meminfo(&a, &t, NULL); return f & MEMF_TOTAL ? t : a; }
ULONG TypeOfMem(CONST_APTR p) { return ((IPTR)p >> 24) == 0x8C ? MEMF_PUBLIC | MEMF_FAST : 0; }
struct pool { struct MinList l; ULONG flags; };
struct pchunk { struct MinNode n; IPTR size, pad; };
APTR CreatePool(ULONG f, IPTR a, IPTR b) { struct pool *p = AllocMem(sizeof *p, 0); if (p) { NEWLIST(&p->l); p->flags = f; } return p; }
APTR AllocPooled(APTR pool, IPTR n)
{
    struct pool *p = pool;
    struct pchunk *c = AllocMem(sizeof *c + n, p->flags);
    if (!c) return NULL;
    c->size = n;
    AddTail((struct List *)&p->l, (struct Node *)c);
    return c + 1;
}
void FreePooled(APTR pool, APTR m, IPTR n) { struct pchunk *c = (struct pchunk *)m - 1; if (m) { Remove((struct Node *)c); qrx_free(c); } }
APTR AllocVecPooled(APTR pool, IPTR n) { return AllocPooled(pool, n); }
void FreeVecPooled(APTR pool, APTR m) { FreePooled(pool, m, 0); }
void DeletePool(APTR pool) { struct Node *n; if (!pool) return; while ((n = RemHead(pool))) qrx_free(n); qrx_free(pool); }
void CopyMem(CONST_APTR s, APTR d, IPTR n) { memmove(d, s, n); }
void CopyMemQuick(CONST_APTR s, APTR d, IPTR n) { memmove(d, s, n); }
void SetMem(APTR p, UBYTE c, IPTR n) { memset(p, c, n); }
void CacheClearU(void) { }
void CacheClearE(APTR a, IPTR n, ULONG c) { }

/* ------------------------------------------------------------------ lists */
void NewList(struct List *l) { NEWLIST(l); }
void AddHead(struct List *l, struct Node *n) { n->ln_Succ = l->lh_Head; n->ln_Pred = (struct Node *)&l->lh_Head; l->lh_Head->ln_Pred = n; l->lh_Head = n; }
void AddTail(struct List *l, struct Node *n) { n->ln_Succ = (struct Node *)&l->lh_Tail; n->ln_Pred = l->lh_TailPred; l->lh_TailPred->ln_Succ = n; l->lh_TailPred = n; }
void Insert(struct List *l, struct Node *n, struct Node *a)
{
    if (!a || a == (struct Node *)&l->lh_Head) AddHead(l, n);
    else if (!a->ln_Succ) AddTail(l, n);
    else { n->ln_Succ = a->ln_Succ; n->ln_Pred = a; a->ln_Succ->ln_Pred = n; a->ln_Succ = n; }
}
void Remove(struct Node *n) { n->ln_Pred->ln_Succ = n->ln_Succ; n->ln_Succ->ln_Pred = n->ln_Pred; }
struct Node *RemHead(struct List *l) { struct Node *n = l->lh_Head; if (!n->ln_Succ) return NULL; Remove(n); return n; }
struct Node *RemTail(struct List *l) { struct Node *n = l->lh_TailPred; if (!n->ln_Pred) return NULL; Remove(n); return n; }
void Enqueue(struct List *l, struct Node *n)
{
    struct Node *p;
    for (p = l->lh_Head; p->ln_Succ && p->ln_Pri >= n->ln_Pri; p = p->ln_Succ) ;
    n->ln_Succ = p; n->ln_Pred = p->ln_Pred; p->ln_Pred->ln_Succ = n; p->ln_Pred = n;
}
struct Node *FindName(struct List *l, CONST_STRPTR name)
{
    struct Node *n;
    for (n = l->lh_Head; n->ln_Succ; n = n->ln_Succ) if (n->ln_Name && !strcmp(n->ln_Name, name)) return n;
    return NULL;
}

/* ------------------------------------------------------------------ ports */
struct MsgPort *CreateMsgPort(void)
{
    struct MsgPort *p = AllocMem(sizeof *p, MEMF_CLEAR);
    BYTE b;
    if (!p) return NULL;
    if ((b = AllocSignal(-1)) < 0) { qrx_free(p); return NULL; }
    p->mp_Node.ln_Type = NT_MSGPORT; p->mp_Flags = PA_SIGNAL; p->mp_SigBit = b; p->mp_SigTask = FindTask(NULL);
    NEWLIST(&p->mp_MsgList);
    return p;
}
void DeleteMsgPort(struct MsgPort *p) { if (p) { FreeSignal(p->mp_SigBit); qrx_free(p); } }
void AddPort(struct MsgPort *p) { Forbid(); p->mp_Node.ln_Type = NT_MSGPORT; NEWLIST(&p->mp_MsgList); Enqueue(&pubports, &p->mp_Node); Permit(); }
void RemPort(struct MsgPort *p) { Forbid(); Remove(&p->mp_Node); Permit(); }
struct MsgPort *FindPort(CONST_STRPTR n) { return (struct MsgPort *)FindName(&pubports, n); }
struct MsgPort *CreatePort(CONST_STRPTR n, LONG pri) { struct MsgPort *p = CreateMsgPort(); if (p && n) { p->mp_Node.ln_Name = (char *)n; p->mp_Node.ln_Pri = pri; AddPort(p); } return p; }
void DeletePort(struct MsgPort *p) { if (p && p->mp_Node.ln_Name) RemPort(p); DeleteMsgPort(p); }
static void put(struct MsgPort *p, struct Message *m)
{
    int s = krn_lock();
    AddTail(&p->mp_MsgList, &m->mn_Node);
    krn_unlock(s);
    if ((p->mp_Flags & PF_ACTION) == PA_SIGNAL && p->mp_SigTask) Signal(p->mp_SigTask, 1u << p->mp_SigBit);
}
void PutMsg(struct MsgPort *p, struct Message *m) { m->mn_Node.ln_Type = NT_MESSAGE; put(p, m); }
struct Message *GetMsg(struct MsgPort *p) { int s = krn_lock(); struct Message *m = (struct Message *)RemHead(&p->mp_MsgList); krn_unlock(s); return m; }
void ReplyMsg(struct Message *m)
{
    if (m->mn_ReplyPort == (struct MsgPort *)-1) { krn_free(m); return; }                    /* intuition's */
    if (!m->mn_ReplyPort) { m->mn_Node.ln_Type = NT_FREEMSG; return; }
    m->mn_Node.ln_Type = NT_REPLYMSG;
    put(m->mn_ReplyPort, m);
}
struct Message *WaitPort(struct MsgPort *p) { while (!p->mp_MsgList.lh_Head->ln_Succ) Wait(1u << p->mp_SigBit); return (struct Message *)p->mp_MsgList.lh_Head; }

/* ------------------------------------------------------------------ semaphores */
void InitSemaphore(struct SignalSemaphore *s) { memset(s, 0, sizeof *s); s->ss_Link.ln_Type = NT_SIGNALSEM; NEWLIST(&s->ss_WaitQueue); s->ss_QueueCount = -1; }
ULONG AttemptSemaphore(struct SignalSemaphore *s)
{
    struct Task *t = FindTask(NULL);
    int i = krn_lock(), ok = !s->ss_Owner || s->ss_Owner == t;
    if (ok) { s->ss_Owner = t; s->ss_NestCount++; }
    krn_unlock(i);
    return ok;
}
void ObtainSemaphore(struct SignalSemaphore *s) { while (!AttemptSemaphore(s)) { int i = krn_lock(); if (s->ss_Owner) krn_block(s, 100); krn_unlock(i); } }
void ObtainSemaphoreShared(struct SignalSemaphore *s) { ObtainSemaphore(s); }
void ReleaseSemaphore(struct SignalSemaphore *s) { int i = krn_lock(); if (s->ss_NestCount > 0 && !--s->ss_NestCount) { s->ss_Owner = NULL; krn_wake(s); } krn_unlock(i); }

/* ------------------------------------------------------------------ libraries, devices */
struct Library *OpenLibrary(CONST_STRPTR n, ULONG v)
{
    static const char *const names[] = { "exec.library", "dos.library", "intuition.library", "graphics.library", "utility.library", "cybergraphics.library", "timer.device", "gadtools.library", "diskfont.library", "layers.library", "keymap.library" };
    struct Library *b[] = { (struct Library *)SysBase, &dosbase, (struct Library *)IntuitionBase, (struct Library *)GfxBase, &utilbase, &cgxbase, &timerbase, &gtbase, &dfbase, &laybase, &kmbase };
    int i;
    const char *q = strrchr(n, '/');
    if (q) n = q + 1;
    for (i = 0; i < 11; i++) if (!strcmp(n, names[i])) return v <= b[i]->lib_Version ? b[i]->lib_OpenCnt++, b[i] : NULL;
    qrx_log("%s asks for %s: not there", krn_name(), n);
    return NULL;
}
struct Library *OldOpenLibrary(CONST_STRPTR n) { return OpenLibrary(n, 0); }
void CloseLibrary(struct Library *l) { if (l && l->lib_OpenCnt) l->lib_OpenCnt--; }

struct IORequest *CreateIORequest(struct MsgPort *p, ULONG n)
{
    struct IORequest *io = p ? AllocMem(n, MEMF_CLEAR) : NULL;
    if (io) { io->io_Message.mn_ReplyPort = p; io->io_Message.mn_Length = n; io->io_Message.mn_Node.ln_Type = NT_REPLYMSG; }
    return io;
}
void DeleteIORequest(APTR io) { qrx_free(io); }
struct IORequest *CreateExtIO(struct MsgPort *p, ULONG n) { return CreateIORequest(p, n); }
void DeleteExtIO(struct IORequest *io) { qrx_free(io); }
LONG OpenDevice(CONST_STRPTR n, IPTR unit, struct IORequest *io, ULONG flags)
{
    if (strcmp(n, "timer.device")) { io->io_Error = IOERR_OPENFAIL; return IOERR_OPENFAIL; }
    io->io_Device = (struct Device *)&timerbase; io->io_Unit = (struct Unit *)unit; io->io_Error = 0;
    return 0;
}
void CloseDevice(struct IORequest *io) { io->io_Device = NULL; }
/* The timer: one thread per program that asks, with a list by time */
static struct timerequest *tlist;
static int trunning;
static unsigned long long due(struct timerequest *t) { return (unsigned long long)(ULONG)t->tr_time.tv_secs * 1000000 + (ULONG)t->tr_time.tv_micro; }
static void *timer_thread(void *a)
{
    for (;;) {
        int s = krn_lock();
        struct timerequest *t = tlist;
        unsigned long long now = krn_us();
        if (t && due(t) <= now) {
            tlist = (struct timerequest *)t->tr_node.io_Message.mn_Node.ln_Succ;
            krn_unlock(s);
            t->tr_node.io_Error = 0;
            ReplyMsg(&t->tr_node.io_Message);
            continue;
        }
        krn_block(&tlist, t && due(t) - now < 200000 ? (int)((due(t) - now) / 1000) + 1 : 200);
        krn_unlock(s);
    }
    return NULL;
}
void krn_service(void *(*fn)(void *));
void SendIO(struct IORequest *io)
{
    struct timerequest *t = (struct timerequest *)io;
    if (io->io_Device != (struct Device *)&timerbase) { io->io_Error = IOERR_NOCMD; ReplyMsg(&io->io_Message); return; }
    if (io->io_Command == TR_GETSYSTIME) { struct timeval tv; GetSysTime(&tv); t->tr_time.tv_secs = tv.tv_secs; t->tr_time.tv_micro = tv.tv_micro; io->io_Error = 0; ReplyMsg(&io->io_Message); return; }
    if (io->io_Command == TR_ADDREQUEST) {
        unsigned long long d = due(t);
        struct Node **pp, *n = &io->io_Message.mn_Node;
        int s;
        if ((IPTR)io->io_Unit == UNIT_WAITUNTIL) {
            struct timeval now;
            GetSysTime(&now);
            d -= (unsigned long long)(ULONG)now.tv_secs * 1000000 + (ULONG)now.tv_micro;
            if ((long long)d < 0) d = 0;
        }
        d += krn_us();
        t->tr_time.tv_secs = d / 1000000; t->tr_time.tv_micro = d % 1000000;
        n->ln_Type = NT_MESSAGE;
        s = krn_lock();
        for (pp = (struct Node **)&tlist; *pp && due((struct timerequest *)*pp) <= d; pp = &(*pp)->ln_Succ) ;
        n->ln_Succ = *pp; *pp = n;
        if (!trunning) { trunning = 1; krn_unlock(s); krn_service(timer_thread); return; }
        krn_wake(&tlist);
        krn_unlock(s);
        return;
    }
    io->io_Error = IOERR_NOCMD;
    ReplyMsg(&io->io_Message);
}
struct IORequest *CheckIO(struct IORequest *io) { return io->io_Message.mn_Node.ln_Type == NT_MESSAGE ? NULL : io; }
LONG WaitIO(struct IORequest *io)
{
    struct MsgPort *p = io->io_Message.mn_ReplyPort;
    while (!CheckIO(io)) Wait(1u << p->mp_SigBit);
    if (io->io_Message.mn_Node.ln_Type == NT_REPLYMSG) {
        struct Node *n;
        int s = krn_lock();
        for (n = p->mp_MsgList.lh_Head; n->ln_Succ; n = n->ln_Succ) if (n == &io->io_Message.mn_Node) { Remove(n); break; }
        krn_unlock(s);
    }
    return io->io_Error;
}
LONG DoIO(struct IORequest *io) { SendIO(io); return WaitIO(io); }
LONG AbortIO(struct IORequest *io)
{
    struct Node **pp, *n = &io->io_Message.mn_Node;
    int s = krn_lock(), hit = 0;
    for (pp = (struct Node **)&tlist; *pp; pp = &(*pp)->ln_Succ) if (*pp == n) { *pp = n->ln_Succ; hit = 1; break; }
    krn_unlock(s);
    if (hit) { io->io_Error = IOERR_ABORTED; ReplyMsg(&io->io_Message); }
    return hit ? 0 : -1;
}
void GetSysTime(struct timeval *tv) { long long s; int us; krn_time(&s, &us); tv->tv_sec = s - 252460800; tv->tv_micro = us; }
void GetUpTime(struct timeval *tv) { unsigned long long u = krn_us(); tv->tv_sec = u / 1000000; tv->tv_micro = u % 1000000; }
void AddTime(struct timeval *a, struct timeval *b) { a->tv_secs += b->tv_secs; a->tv_micro += b->tv_micro; if ((ULONG)a->tv_micro >= 1000000) { a->tv_micro -= 1000000; a->tv_secs++; } }
void SubTime(struct timeval *a, struct timeval *b) { a->tv_secs -= b->tv_secs; if ((ULONG)a->tv_micro < (ULONG)b->tv_micro) { a->tv_micro += 1000000; a->tv_secs--; } a->tv_micro -= b->tv_micro; }
LONG CmpTime(struct timeval *a, struct timeval *b)
{ return a->tv_secs != b->tv_secs ? (ULONG)a->tv_secs < (ULONG)b->tv_secs ? 1 : -1 : (ULONG)a->tv_micro < (ULONG)b->tv_micro ? 1 : a->tv_micro == b->tv_micro ? 0 : -1; }
ULONG ReadEClock(struct EClockVal *v) { unsigned long long u = krn_us(); v->ev_hi = u >> 32; v->ev_lo = u; return 1000000; }

/* ------------------------------------------------------------------ formatting */
/* one conversion of FMT, from *f after the '%'; the value is an IPTR */
static int one(char *out, int n, const char **f, IPTR v, int *used)
{
    char spec[32] = "%", *d = spec + 1;
    const char *s = *f;
    while (*s && strchr("-+ #0123456789.", *s) && d < spec + 24) *d++ = *s++;
    while (*s == 'l' || *s == 'h' || *s == 'i') if (*s == 'i' && !strchr("uxXd", s[1])) break; else s++;
    *f = *s ? s + 1 : s;
    *used = 1;
    switch (*s) {
    case '%': *used = 0; if (n > 1) { out[0] = '%'; out[1] = 0; } return 1;
    case 'b': *d++ = 's'; *d = 0; return snprintf(out, n, spec, v ? (char *)v : "");          /* BSTRs are C strings here */
    case 's': *d++ = 's'; *d = 0; return snprintf(out, n, spec, v ? (char *)v : "(null)");
    case 'c': *d++ = 'c'; *d = 0; return snprintf(out, n, spec, (int)v);
    case 'd': case 'i': case 'D': *d++ = 'd'; *d = 0; return snprintf(out, n, spec, (int)v);
    case 'p': return snprintf(out, n, "0x%x", (unsigned)v);
    case 'u': case 'U': *d++ = 'u'; *d = 0; return snprintf(out, n, spec, (unsigned)v);
    case 'x': case 'X': case 'o': *d++ = *s; *d = 0; return snprintf(out, n, spec, (unsigned)v);
    }
    return 0;
}
int aros_vformat(char *out, int n, const char *f, IPTR *args)
{
    int k = 0, used;
    while (*f) {
        if (*f != '%') { if (k < n - 1) out[k] = *f; k++; f++; continue; }
        f++;
        { int left = k < n ? n - k : 0; char none[2]; k += one(left ? out + k : none, left ? left : 1, &f, *args, &used); args += used; }
    }
    if (n) out[k < n ? k : n - 1] = 0;
    return k;
}
/* The stream of the AmigaOS call: %d takes 16 bits, %ld 32 */
APTR RawDoFmt(CONST_STRPTR f, APTR data, void (*put_)(), APTR pd)
{
    UBYTE *a = data, *o = pd;
    char b[256];
#define OUT(c) do { char c_ = (c); if ((IPTR)put_ <= 1) *o++ = c_; else ((void (*)(UBYTE, APTR))put_)(c_, pd); } while (0)
    while (*f) {
        const char *s;
        IPTR v = 0;
        int used, i, k;
        if (*f != '%') { OUT(*f++); continue; }
        for (s = ++f; *s && strchr("-0123456789.", *s); s++) ;
        if (*s == 's' || *s == 'b' || *s == 'l') { a = (UBYTE *)(((IPTR)a + 3) & ~3); v = *(IPTR *)a; a += 4; }
        else if (*s != '%') { v = *s == 'd' ? (IPTR)(LONG)*(WORD *)a : *(UWORD *)a; a += 2; }
        k = one(b, sizeof b, &f, v, &used);
        for (i = 0; i < k && b[i]; i++) OUT(b[i]);
    }
    OUT(0);
    return a;
}

/* ------------------------------------------------------------------ utility.library */
struct TagItem *NextTagItem(struct TagItem **l)
{
    struct TagItem *t = *l;
    while (t) {
        switch (t->ti_Tag) {
        case TAG_DONE: *l = NULL; return NULL;
        case TAG_IGNORE: t++; break;
        case TAG_MORE: t = (struct TagItem *)t->ti_Data; break;
        case TAG_SKIP: t += t->ti_Data + 1; break;
        default: *l = t + 1; return t;
        }
    }
    *l = NULL;
    return NULL;
}
struct TagItem *FindTagItem(Tag t, const struct TagItem *l) { struct TagItem *s = (struct TagItem *)l, *i; while ((i = NextTagItem(&s))) if (i->ti_Tag == t) return i; return NULL; }
IPTR GetTagData(Tag t, IPTR d, const struct TagItem *l) { struct TagItem *i = FindTagItem(t, l); return i ? i->ti_Data : d; }
BOOL TagInArray(Tag t, const Tag *a) { for (; *a != TAG_DONE; a++) if (*a == t) return TRUE; return FALSE; }
struct TagItem *CloneTagItems(const struct TagItem *l)
{
    struct TagItem *s = (struct TagItem *)l, *i, *n;
    int k = 1;
    while (NextTagItem(&s)) k++;
    n = AllocVec(k * sizeof *n, 0);
    if (!n) return NULL;
    for (k = 0, s = (struct TagItem *)l; (i = NextTagItem(&s)); ) n[k++] = *i;
    n[k].ti_Tag = TAG_DONE;
    return n;
}
void FreeTagItems(struct TagItem *l) { FreeVec(l); }
UBYTE ToUpper(ULONG c) { return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c != 0xF7 && c != 0xFF) ? c - 32 : c; }
UBYTE ToLower(ULONG c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c; }
LONG Strnicmp(CONST_STRPTR a, CONST_STRPTR b, LONG n)
{
    for (; n > 0; n--, a++, b++) { int d = ToLower((UBYTE)*a) - ToLower((UBYTE)*b); if (d) return d; if (!*a) break; }
    return 0;
}
LONG Stricmp(CONST_STRPTR a, CONST_STRPTR b) { return Strnicmp(a, b, 0x7FFFFFFF); }
IPTR CallHookPkt(struct Hook *h, APTR o, APTR m) { return ((IPTR (*)(struct Hook *, APTR, APTR))h->h_Entry)(h, o, m); }
static int ydays(int y) { return (y % 4 == 0 && y % 100) || y % 400 == 0 ? 366 : 365; }
static const UBYTE mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
void Amiga2Date(ULONG s, struct ClockData *d)
{
    ULONG day = s / 86400;
    int y = 1978, m = 0;
    d->sec = s % 60; d->min = s / 60 % 60; d->hour = s / 3600 % 24; d->wday = day % 7;
    while (day >= (ULONG)ydays(y)) day -= ydays(y++);
    for (; m < 11; m++) { ULONG n = mdays[m] + (m == 1 && ydays(y) == 366); if (day < n) break; day -= n; }
    d->mday = day + 1; d->month = m + 1; d->year = y;
}
ULONG Date2Amiga(const struct ClockData *d)
{
    ULONG day = d->mday - 1;
    int y, m;
    for (y = 1978; y < d->year; y++) day += ydays(y);
    for (m = 0; m < d->month - 1; m++) day += mdays[m] + (m == 1 && ydays(y) == 366);
    return day * 86400 + d->hour * 3600 + d->min * 60 + d->sec;
}
LONG SMult32(LONG a, LONG b) { return a * b; }
ULONG UMult32(ULONG a, ULONG b) { return a * b; }
struct TagItem *aros_tags(Tag t, va_list a, struct TagItem *out, int max)
{
    int n = 0;
    while (n < max - 1) {
        out[n].ti_Tag = t; out[n].ti_Data = 0;
        if (t == TAG_DONE) return out;
        out[n].ti_Data = va_arg(a, IPTR);
        if (t == TAG_MORE) return out;
        n++;
        t = va_arg(a, Tag);
    }
    out[n].ti_Tag = TAG_DONE;
    return out;
}

void aros_init(void)
{
    struct Library *b[] = { (struct Library *)&execbase, &dosbase, &utilbase, &cgxbase, &timerbase, &gtbase, &dfbase, &laybase, &kmbase };
    static char *const n[] = { "exec.library", "dos.library", "utility.library", "cybergraphics.library", "timer.device", "gadtools.library", "diskfont.library", "layers.library", "keymap.library" };
    int i;
    for (i = 0; i < 9; i++) { b[i]->lib_Node.ln_Type = NT_LIBRARY; b[i]->lib_Node.ln_Name = n[i]; b[i]->lib_Version = 45; }
    execbase.VBlankFrequency = 60;
    execbase.PowerSupplyFrequency = 50;
    NEWLIST(&pubports);
    aros_dos_init();
    aros_gfx_init();
    aros_intui_init();
}
