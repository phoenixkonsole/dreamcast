/* dos.library on the C library's files */
#include "aros_int.h"
#include <dos/dosasl.h>
#include <proto/locale.h>
#include <proto/arossupport.h>

typedef struct { FILE *f; int con, own, unget, last; } FH;
typedef struct { char path[256]; void *dir; } LK;
static FH *fh(BPTR b) { return (FH *)b; }
static struct Process *pr(void) { return (struct Process *)FindTask(NULL); }
struct TagItem *aros_tags(Tag t, va_list a, struct TagItem *out, int max);

LONG IoErr(void) { return pr()->pr_Result2; }
LONG SetIoErr(LONG e) { LONG o = pr()->pr_Result2; pr()->pr_Result2 = e; return o; }
static BPTR std(int out)
{
    struct Process *p = pr();
    BPTR *b = out ? &p->pr_COS : &p->pr_CIS;
    if (!*b) { FH *h = krn_malloc(sizeof *h); if (h) { h->f = krn_std(out); h->con = 1; } *b = (BPTR)h; }
    return *b;
}
BPTR Input(void) { return std(0); }
BPTR Output(void) { return std(1); }
BPTR SelectInput(BPTR f) { BPTR o = std(0); pr()->pr_CIS = f; return o; }
BPTR SelectOutput(BPTR f) { BPTR o = std(1); pr()->pr_COS = f; return o; }

BPTR Open(CONST_STRPTR n, LONG mode)
{
    FH *h;
    int dir = 0, there;
    if (!strcmp(n, "*") || !strncasecmp(n, "CONSOLE:", 8) || !strncasecmp(n, "CON:", 4)) {
        h = AllocVec(sizeof *h, MEMF_CLEAR);
        if (h) { h->f = krn_std(mode != MODE_OLDFILE); h->con = 1; h->own = 0; }
        return (BPTR)h;
    }
    there = krn_exists(n, &dir, NULL, NULL);
    if (there && dir) { SetIoErr(ERROR_OBJECT_WRONG_TYPE); return BNULL; }
    if (!there && mode == MODE_OLDFILE) { SetIoErr(ERROR_OBJECT_NOT_FOUND); return BNULL; }
    h = AllocVec(sizeof *h, MEMF_CLEAR);
    if (!h) { SetIoErr(ERROR_NO_FREE_STORE); return BNULL; }
    h->f = qrx_fopen(n, mode == MODE_NEWFILE ? "wb+" : mode == MODE_OLDFILE ? "rb" : there ? "rb+" : "wb+");
    h->own = 1;
    if (!h->f) { FreeVec(h); SetIoErr(mode == MODE_NEWFILE ? ERROR_WRITE_PROTECTED : ERROR_OBJECT_IN_USE); return BNULL; }
    SetIoErr(0);
    return (BPTR)h;
}
LONG Close(BPTR b) { FH *h = fh(b); int ok = 1; if (!h) return DOSFALSE; if (h->own) { ok = qrx_fclose(h->f) == 0; FreeVec(h); } return ok ? DOSTRUE : DOSFALSE; }
static void turn(FH *h, int w) { if (h->own && h->last && h->last != w) fseek(h->f, 0, SEEK_CUR); h->last = w; }
LONG Read(BPTR b, APTR p, LONG n) { FH *h = fh(b); if (h->con) return qcon_read(krn_con(), p, n); turn(h, 1); n = fread(p, 1, n, h->f); return ferror(h->f) ? -1 : n; }
LONG Write(BPTR b, CONST_APTR p, LONG n) { FH *h = fh(b); LONG k; if (h->con) { fflush(h->f); return qcon_write(krn_con(), p, n); } turn(h, 2); k = fwrite(p, 1, n, h->f); if (k != n) { SetIoErr(ERROR_DISK_FULL); return -1; } return k; }
LONG Seek(BPTR b, LONG pos, LONG mode)
{
    FH *h = fh(b);
    LONG o;
    if (h->con) { SetIoErr(ERROR_ACTION_NOT_KNOWN); return -1; }
    o = ftell(h->f);
    h->last = 0;
    if (fseek(h->f, pos, mode == OFFSET_BEGINNING ? SEEK_SET : mode == OFFSET_END ? SEEK_END : SEEK_CUR)) { SetIoErr(ERROR_SEEK_ERROR); return -1; }
    return o;
}
LONG SetFileSize(BPTR b, LONG o, LONG m) { SetIoErr(ERROR_ACTION_NOT_KNOWN); return -1; }
LONG IsInteractive(BPTR b) { return b && fh(b)->con ? DOSTRUE : DOSFALSE; }
LONG WaitForChar(BPTR b, LONG us) { QConsole *c = krn_con(); for (; us > 0 && !qcon_ready(c); us -= 10000) qrx_sleep(10); return qcon_ready(c) ? DOSTRUE : DOSFALSE; }
LONG SetMode(BPTR b, LONG raw) { qcon_raw(krn_con(), raw); return DOSTRUE; }
LONG Flush(BPTR b) { if (b) fflush(fh(b)->f); return DOSTRUE; }
LONG FGetC(BPTR b) { FH *h = fh(b); int c; if (h->unget) { c = h->unget - 1; h->unget = 0; return c; } turn(h, 1); c = fgetc(h->f); return c == EOF ? -1 : c; }
LONG UnGetC(BPTR b, LONG c) { fh(b)->unget = c + 1; return DOSTRUE; }
LONG FPutC(BPTR b, LONG c) { FH *h = fh(b); turn(h, 2); return fputc(c, h->f) == EOF ? -1 : c; }
STRPTR FGets(BPTR b, STRPTR s, ULONG n)
{
    ULONG i = 0;
    LONG c = 0;
    while (i + 1 < n && (c = FGetC(b)) >= 0) { s[i++] = c; if (c == '\n') break; }
    s[i] = 0;
    SetIoErr(0);
    return i ? s : NULL;
}
LONG FPuts(BPTR b, CONST_STRPTR s) { FH *h = fh(b); turn(h, 2); return fputs(s, h->f) == EOF ? -1 : 0; }
LONG FRead(BPTR b, APTR p, ULONG s, ULONG n) { turn(fh(b), 1); return fread(p, s, n, fh(b)->f); }
LONG FWrite(BPTR b, CONST_APTR p, ULONG s, ULONG n) { turn(fh(b), 2); return fwrite(p, s, n, fh(b)->f); }
LONG PutStr(CONST_STRPTR s) { return FPuts(Output(), s); }
LONG WriteChars(CONST_STRPTR s, ULONG n) { return FWrite(Output(), s, 1, n); }
LONG VFPrintf(BPTR b, CONST_STRPTR f, IPTR *a)
{
    char t[256], *p = t;
    int n = aros_vformat(t, sizeof t, f, a);
    if (n >= (int)sizeof t && (p = krn_malloc(n + 1))) aros_vformat(p, n + 1, f, a);
    if (!p) return -1;
    turn(fh(b), 2);
    fputs(p, fh(b)->f);
    if (p != t) krn_free(p);
    return n;
}
LONG VPrintf(CONST_STRPTR f, IPTR *a) { return VFPrintf(Output(), f, a); }
/* the arguments of Printf() are all of 32 bits, so that many can be taken without looking */
static void words(va_list a, IPTR *w) { int i; for (i = 0; i < 16; i++) w[i] = va_arg(a, IPTR); }
LONG Printf(CONST_STRPTR f, ...) { IPTR w[16]; va_list a; va_start(a, f); words(a, w); va_end(a); return VPrintf(f, w); }
LONG FPrintf(BPTR b, CONST_STRPTR f, ...) { IPTR w[16]; va_list a; va_start(a, f); words(a, w); va_end(a); return VFPrintf(b, f, w); }

/* ------------------------------------------------------------------ locks */
BPTR Lock(CONST_STRPTR n, LONG mode)
{
    LK *l;
    if (!krn_exists(n, NULL, NULL, NULL)) { SetIoErr(ERROR_OBJECT_NOT_FOUND); return BNULL; }
    l = AllocVec(sizeof *l, MEMF_CLEAR);
    if (l) qrx_path(n, l->path, sizeof l->path);
    return (BPTR)l;
}
void UnLock(BPTR b) { LK *l = (LK *)b; if (l) { if (l->dir) krn_closedir(l->dir); FreeVec(l); } }
BPTR DupLock(BPTR b) { return Lock(b ? ((LK *)b)->path : "/cd", SHARED_LOCK); }
BPTR ParentDir(BPTR b)
{
    char p[256], *q;
    strcpy(p, b ? ((LK *)b)->path : "/cd");
    q = strrchr(p, '/');
    if (!q || q == p) { SetIoErr(0); return BNULL; }
    *q = 0;
    return Lock(p, SHARED_LOCK);
}
BPTR OpenFromLock(BPTR b) { BPTR f = Open(((LK *)b)->path, MODE_OLDFILE); if (f) UnLock(b); return f; }
LONG SameLock(BPTR a, BPTR b) { return !strcmp(((LK *)a)->path, ((LK *)b)->path) ? LOCK_SAME : LOCK_DIFFERENT; }
static void stamp(long long t, struct DateStamp *d)
{
    t -= 252460800;                                     /* 1978 */
    if (t < 0) t = 0;
    d->ds_Days = t / 86400; d->ds_Minute = t % 86400 / 60; d->ds_Tick = t % 60 * TICKS_PER_SECOND;
}
static void fill(struct FileInfoBlock *f, const char *name, int dir, long size, long long t)
{
    snprintf(f->fib_FileName, sizeof f->fib_FileName, "%s", name);
    f->fib_DirEntryType = f->fib_EntryType = dir ? ST_USERDIR : ST_FILE;
    f->fib_Size = size; f->fib_NumBlocks = (size + 2047) / 2048; f->fib_Protection = 0; f->fib_Comment[0] = 0;
    stamp(t, &f->fib_Date);
}
LONG Examine(BPTR b, struct FileInfoBlock *f)
{
    LK *l = (LK *)b;
    int dir;
    long size;
    long long t;
    const char *n;
    if (!l || !krn_exists(l->path, &dir, &size, &t)) { SetIoErr(ERROR_OBJECT_NOT_FOUND); return DOSFALSE; }
    n = strrchr(l->path, '/');
    fill(f, !strcmp(l->path, "/cd") ? "SYS" : !strcmp(l->path, "/ram") ? "Ram Disk" : n && n[1] ? n + 1 : l->path, dir, size, t);
    if (l->dir) { krn_closedir(l->dir); l->dir = NULL; }
    return DOSTRUE;
}
LONG ExNext(BPTR b, struct FileInfoBlock *f)
{
    LK *l = (LK *)b;
    int dir;
    long size;
    long long t;
    const char *n;
    if (!l->dir) l->dir = krn_opendir(l->path);
    n = l->dir ? krn_readdir(l->dir, &dir, &size, &t) : NULL;
    if (!n) { if (l->dir) krn_closedir(l->dir); l->dir = NULL; SetIoErr(ERROR_NO_MORE_ENTRIES); return DOSFALSE; }
    fill(f, n, dir, size, t);
    return DOSTRUE;
}
LONG ExamineFH(BPTR b, struct FileInfoBlock *f)
{
    long o = ftell(fh(b)->f), n;
    fseek(fh(b)->f, 0, SEEK_END); n = ftell(fh(b)->f); fseek(fh(b)->f, o, SEEK_SET);
    fill(f, "", 0, n, 0);
    return DOSTRUE;
}
LONG Info(BPTR b, struct InfoData *d)
{
    uint32_t a, t;
    memset(d, 0, sizeof *d);
    d->id_BytesPerBlock = 512; d->id_DiskType = ID_DOS_DISK; d->id_DiskState = ID_VALIDATED;
    if (b && !strncmp(((LK *)b)->path, "/ram", 4)) { qrx_meminfo(&a, &t, NULL); d->id_NumBlocks = t / 512; d->id_NumBlocksUsed = (t - a) / 512; }
    else { d->id_NumBlocks = d->id_NumBlocksUsed = 1; d->id_DiskState = ID_WRITE_PROTECTED; }
    return DOSTRUE;
}
LONG NameFromLock(BPTR b, STRPTR s, LONG n)
{
    const char *p = b ? ((LK *)b)->path : "/cd";
    if (!strncmp(p, "/cd", 3) && (!p[3] || p[3] == '/')) snprintf(s, n, "SYS:%s", p[3] ? p + 4 : "");
    else if (!strncmp(p, "/ram", 4) && (!p[4] || p[4] == '/')) snprintf(s, n, "RAM:%s", p[4] ? p + 5 : "");
    else snprintf(s, n, "%s", p);
    return DOSTRUE;
}
BPTR CurrentDir(BPTR b)
{
    struct Process *p = pr();
    BPTR o = p->pr_CurrentDir;
    if (!o) { char t[256]; o = Lock(qrx_getcwd(t, sizeof t), SHARED_LOCK); }
    if (b) qrx_chdir(((LK *)b)->path);
    p->pr_CurrentDir = b;
    return o;
}
BPTR CreateDir(CONST_STRPTR n) { if (qrx_mkdir(n, 0777)) { SetIoErr(ERROR_WRITE_PROTECTED); return BNULL; } return Lock(n, SHARED_LOCK); }
LONG DeleteFile(CONST_STRPTR n) { if (qrx_unlink(n)) { SetIoErr(krn_exists(n, NULL, NULL, NULL) ? ERROR_WRITE_PROTECTED : ERROR_OBJECT_NOT_FOUND); return DOSFALSE; } return DOSTRUE; }
LONG Rename(CONST_STRPTR a, CONST_STRPTR b) { if (qrx_rename(a, b)) { SetIoErr(ERROR_WRITE_PROTECTED); return DOSFALSE; } return DOSTRUE; }
LONG SetProtection(CONST_STRPTR n, ULONG p) { return DOSTRUE; }
LONG SetComment(CONST_STRPTR n, CONST_STRPTR c) { return DOSTRUE; }

/* ------------------------------------------------------------------ names, errors, time */
STRPTR FilePart(CONST_STRPTR p) { const char *a = strrchr(p, '/'), *b = strrchr(p, ':'); if (b > a) a = b; return (STRPTR)(a ? a + 1 : p); }
STRPTR PathPart(CONST_STRPTR p) { const char *a = strrchr(p, '/'), *b = strrchr(p, ':'); return (STRPTR)(a ? a : b ? b + 1 : p); }
LONG AddPart(STRPTR d, CONST_STRPTR f, ULONG n)
{
    ULONG l = strlen(d);
    int s = l && d[l - 1] != '/' && d[l - 1] != ':';
    if (strchr(f, ':')) l = s = 0;
    if (l + s + strlen(f) + 1 > n) { SetIoErr(ERROR_LINE_TOO_LONG); return DOSFALSE; }
    if (s) d[l++] = '/';
    strcpy(d + l, f);
    return DOSTRUE;
}
static const struct { int code; const char *t; } errs[] = {
    { ERROR_NO_FREE_STORE, "not enough memory available" }, { ERROR_BAD_TEMPLATE, "bad template" }, { ERROR_BAD_NUMBER, "bad number" },
    { ERROR_REQUIRED_ARG_MISSING, "required argument missing" }, { ERROR_KEY_NEEDS_ARG, "value after keyword missing" }, { ERROR_TOO_MANY_ARGS, "wrong number of arguments" },
    { ERROR_LINE_TOO_LONG, "argument line invalid or too long" }, { ERROR_OBJECT_IN_USE, "object is in use" }, { ERROR_OBJECT_EXISTS, "object already exists" },
    { ERROR_DIR_NOT_FOUND, "directory not found" }, { ERROR_OBJECT_NOT_FOUND, "object not found" }, { ERROR_ACTION_NOT_KNOWN, "packet request type unknown" },
    { ERROR_OBJECT_WRONG_TYPE, "object is not of required type" }, { ERROR_WRITE_PROTECTED, "disk is write-protected" }, { ERROR_SEEK_ERROR, "seek failure" },
    { ERROR_DISK_FULL, "disk is full" }, { ERROR_NO_MORE_ENTRIES, "no more entries in directory" }, { ERROR_BREAK, "***Break" }, { 0, NULL } };
LONG Fault(LONG c, CONST_STRPTR h, STRPTR b, LONG n)
{
    int i;
    if (!c) { if (n) b[0] = 0; return 0; }
    for (i = 0; errs[i].t && errs[i].code != c; i++) ;
    return errs[i].t ? snprintf(b, n, "%s%s%s", h ? h : "", h ? ": " : "", errs[i].t) : snprintf(b, n, "%s%sError code %d", h ? h : "", h ? ": " : "", (int)c);
}
LONG PrintFault(LONG c, CONST_STRPTR h) { char b[256]; if (c) { Fault(c, h, b, sizeof b); PutStr(b); PutStr("\n"); } return DOSTRUE; }
void Delay(ULONG t) { while (t && !qrx_broken()) { ULONG n = t > 10 ? 10 : t; qrx_sleep(n * 20); t -= n; } }
struct DateStamp *DateStamp(struct DateStamp *d) { long long s; int us; krn_time(&s, &us); stamp(s, d); d->ds_Tick += us / 20000; return d; }
LONG CompareDates(const struct DateStamp *a, const struct DateStamp *b) { return a->ds_Days != b->ds_Days ? b->ds_Days - a->ds_Days : a->ds_Minute != b->ds_Minute ? b->ds_Minute - a->ds_Minute : b->ds_Tick - a->ds_Tick; }
LONG DateToStr(struct DateTime *d)
{
    static const char *const mon[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    static const char *const day[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    struct ClockData c;
    ULONG s = d->dat_Stamp.ds_Days * 86400 + d->dat_Stamp.ds_Minute * 60 + d->dat_Stamp.ds_Tick / TICKS_PER_SECOND;
    Amiga2Date(s, &c);
    if (d->dat_StrDay) strcpy(d->dat_StrDay, day[c.wday % 7]);
    if (d->dat_StrTime) sprintf(d->dat_StrTime, "%02d:%02d:%02d", c.hour, c.min, c.sec);
    if (d->dat_StrDate) {
        if (d->dat_Format == FORMAT_INT) sprintf(d->dat_StrDate, "%02d-%02d-%02d", c.year % 100, c.month, c.mday);
        else if (d->dat_Format == FORMAT_USA) sprintf(d->dat_StrDate, "%02d-%02d-%02d", c.month, c.mday, c.year % 100);
        else if (d->dat_Format == FORMAT_CDN) sprintf(d->dat_StrDate, "%02d-%02d-%02d", c.mday, c.month, c.year % 100);
        else sprintf(d->dat_StrDate, "%02d-%s-%02d", c.mday, mon[c.month - 1], c.year % 100);
    }
    return DOSTRUE;
}
ULONG CheckSignal(LONG m) { return SetSignal(0, m) & m; }
void Exit(LONG c) { qrx_exit(c); }
APTR AllocDosObject(ULONG t, const struct TagItem *tags)
{
    int n = t == DOS_FIB ? sizeof(struct FileInfoBlock) : t == DOS_RDARGS ? sizeof(struct RDArgs) : 512;
    return AllocVec(n, MEMF_CLEAR);
}
APTR AllocDosObjectTags(ULONG t, Tag g, ...) { return AllocDosObject(t, NULL); }
void FreeDosObject(ULONG t, APTR p) { FreeVec(p); }
LONG StrToLong(CONST_STRPTR s, LONG *v) { char *e; long x; if (!strlen(s)) return -1; x = strtol(s, &e, 10); if (e == s) return -1; *v = x; return e - s; }

/* ------------------------------------------------------------------ patterns: # ? ( | ) ~ [ ] % ' */
static int match(const char *p, const char *s, int nc, const char *pe);
static const char *unit(const char *p, const char *pe)  /* the end of the item at p */
{
    int d = 0;
    if (p >= pe) return p;
    if (*p == '#' || *p == '~') return unit(p + 1, pe);
    if (*p == '\'') return p + 2 <= pe ? p + 2 : pe;
    if (*p == '[') { while (p < pe && *p != ']') p++; return p < pe ? p + 1 : pe; }
    if (*p == '(') { for (; p < pe; p++) { if (*p == '\'') p++; else if (*p == '(') d++; else if (*p == ')' && !--d) return p + 1; } return pe; }
    return p + 1;
}
static int same(int a, int b, int nc) { return nc ? ToUpper(a) == ToUpper(b) : a == b; }
/* does item+rest match s: tried for every length the item can take */
static int item(const char *p, const char *e, const char *s, int n, int nc)     /* exactly n characters */
{
    if (*p == '(') {
        const char *a = p + 1, *q = a;
        char t[256];
        if (n > 255) return 0;
        memcpy(t, s, n); t[n] = 0;
        for (;;) {
            if (q >= e - 1 || *q == '|') { if (match(a, t, nc, q)) return 1; if (q >= e - 1) return 0; a = ++q; continue; }
            q = unit(q, e - 1);
        }
    }
    if (*p == '~') { char t[256]; if (n > 255) return 0; memcpy(t, s, n); t[n] = 0; return !match(p + 1, t, nc, e); }
    if (*p == '%') return n == 0;
    if (n != 1) return 0;
    if (*p == '?') return 1;
    if (*p == '\'') return same((UBYTE)p[1], (UBYTE)*s, nc);
    if (*p == '[') {
        int neg = 0, hit = 0, c = nc ? ToUpper((UBYTE)*s) : (UBYTE)*s;
        p++;
        if (*p == '~') { neg = 1; p++; }
        for (; p < e - 1; p++) {
            int a = nc ? ToUpper((UBYTE)*p) : (UBYTE)*p, b = a;
            if (p + 2 < e - 1 && p[1] == '-') { b = nc ? ToUpper((UBYTE)p[2]) : (UBYTE)p[2]; p += 2; }
            if (c >= a && c <= b) hit = 1;
        }
        return hit != neg;
    }
    return same((UBYTE)*p, (UBYTE)*s, nc);
}
static int match(const char *p, const char *s, int nc, const char *pe)
{
    const char *e;
    int n, l = strlen(s);
    if (p >= pe) return !*s;
    e = unit(p, pe);
    if (*p == '#') {
        if (match(e, s, nc, pe)) return 1;
        for (n = 1; n <= l; n++) if (item(p + 1, e, s, n, nc) && match(p, s + n, nc, pe)) return 1;
        return 0;
    }
    if (*p != '(' && *p != '~' && *p != '%') return *s && item(p, e, s, 1, nc) && match(e, s + 1, nc, pe);
    for (n = 0; n <= l; n++) if (item(p, e, s, n, nc) && match(e, s + n, nc, pe)) return 1;
    return 0;
}
LONG ParsePattern(CONST_STRPTR s, STRPTR d, LONG n) { if ((LONG)strlen(s) >= n) { SetIoErr(ERROR_LINE_TOO_LONG); return -1; } strcpy(d, s); return strpbrk(s, "#?()|~[]%'*") != NULL; }
LONG ParsePatternNoCase(CONST_STRPTR s, STRPTR d, LONG n) { return ParsePattern(s, d, n); }
LONG MatchPattern(CONST_STRPTR p, CONST_STRPTR s) { return match(p, s, 0, p + strlen(p)) ? DOSTRUE : DOSFALSE; }
LONG MatchPatternNoCase(CONST_STRPTR p, CONST_STRPTR s) { return match(p, s, 1, p + strlen(p)) ? DOSTRUE : DOSFALSE; }

/* ------------------------------------------------------------------ MatchFirst: wildcards in the last part of the path */
struct AChain2 { struct AChain c; void *dir; char path[200], pat[110]; };
static void chain_free(struct AnchorPath *ap)
{ struct AChain2 *k = (struct AChain2 *)ap->ap_Last; if (!k) return; ap->ap_Last = k->c.an_Parent; if (!ap->ap_Last) ap->ap_Base = NULL; if (k->dir) krn_closedir(k->dir); if (k->c.an_Lock) UnLock(k->c.an_Lock); FreeVec(k); }
static struct AChain2 *chain_new(struct AnchorPath *ap, const char *path, const char *pat)
{
    struct AChain2 *k = AllocVec(sizeof *k, MEMF_CLEAR);
    if (!k) return NULL;
    snprintf(k->path, sizeof k->path, "%s", path); snprintf(k->pat, sizeof k->pat, "%s", pat);
    k->c.an_Lock = Lock(*path ? path : "", SHARED_LOCK);
    k->c.an_Parent = ap->ap_Last; if (ap->ap_Last) ap->ap_Last->an_Child = &k->c;
    ap->ap_Last = &k->c; if (!ap->ap_Base) ap->ap_Base = &k->c;
    return k;
}
static void found(struct AnchorPath *ap, struct AChain2 *k)
{
    k->c.an_Info = ap->ap_Info;
    if (ap->ap_Strlen) { snprintf(ap->ap_Buf, ap->ap_Strlen, "%s", k->path); AddPart(ap->ap_Buf, ap->ap_Info.fib_FileName, ap->ap_Strlen); }
}
static LONG next(struct AnchorPath *ap)
{
    struct AChain2 *k;
    const char *n;
    int dir;
    long size;
    long long t;
    if (CheckSignal(ap->ap_BreakBits)) { ap->ap_FoundBreak = ap->ap_BreakBits; SetIoErr(ERROR_BREAK); return ERROR_BREAK; }
    ap->ap_Flags &= ~APF_DIDDIR;
    while ((k = (struct AChain2 *)ap->ap_Last)) {
        if (!k->dir) k->dir = krn_opendir(*k->path ? k->path : ".");
        while (k->dir && (n = krn_readdir(k->dir, &dir, &size, &t)))
            if (MatchPatternNoCase(k->pat, n)) { fill(&ap->ap_Info, n, dir, size, t); found(ap, k); return 0; }
        if (!k->c.an_Parent) break;
        chain_free(ap);
        k = (struct AChain2 *)ap->ap_Last;
        ap->ap_Info = k->c.an_Info; found(ap, k);
        ap->ap_Flags |= APF_DIDDIR;
        return 0;
    }
    SetIoErr(ERROR_NO_MORE_ENTRIES);
    return ERROR_NO_MORE_ENTRIES;
}
LONG MatchFirst(CONST_STRPTR pat, struct AnchorPath *ap)
{
    char dir[200], *q;
    struct AChain2 *k;
    int d;
    long size;
    long long t;
    ap->ap_Base = ap->ap_Last = NULL; ap->ap_FoundBreak = 0;
    snprintf(dir, sizeof dir, "%s", pat);
    q = PathPart(dir); if (q > dir && q[-1] == ':') ; else if (*q == '/') ;
    *q = 0;
    k = chain_new(ap, dir, strpbrk(FilePart(pat), "#?()|~[]%'") ? FilePart(pat) : "");
    if (!k) { SetIoErr(ERROR_NO_FREE_STORE); return ERROR_NO_FREE_STORE; }
    if (*k->pat) { LONG e; ap->ap_Flags |= APF_ITSWILD; e = next(ap); if (e == ERROR_NO_MORE_ENTRIES) { SetIoErr(e); } return e; }
    if (!krn_exists(pat, &d, &size, &t)) { MatchEnd(ap); SetIoErr(ERROR_OBJECT_NOT_FOUND); return ERROR_OBJECT_NOT_FOUND; }
    fill(&ap->ap_Info, FilePart(pat), d, size, t);
    found(ap, k);
    if (!*FilePart(pat) && ap->ap_Strlen) snprintf(ap->ap_Buf, ap->ap_Strlen, "%s", pat);
    return 0;
}
LONG MatchNext(struct AnchorPath *ap)
{
    if ((ap->ap_Flags & APF_DODIR) && ap->ap_Info.fib_DirEntryType >= 0 && ap->ap_Last) {
        char p[200];
        ap->ap_Flags &= ~APF_DODIR;
        snprintf(p, sizeof p, "%s", ((struct AChain2 *)ap->ap_Last)->path);
        AddPart(p, ap->ap_Info.fib_FileName, sizeof p);
        if (!chain_new(ap, p, "#?")) { SetIoErr(ERROR_NO_FREE_STORE); return ERROR_NO_FREE_STORE; }
        return next(ap);
    }
    if (ap->ap_Last && !*((struct AChain2 *)ap->ap_Last)->pat) { SetIoErr(ERROR_NO_MORE_ENTRIES); return ERROR_NO_MORE_ENTRIES; }
    return next(ap);
}
void MatchEnd(struct AnchorPath *ap) { while (ap->ap_Last) chain_free(ap); }
LONG ChangeMode(ULONG type, BPTR o, ULONG mode) { return DOSTRUE; }
LONG SetFileDate(CONST_STRPTR n, const struct DateStamp *d) { if (krn_exists(n, NULL, NULL, NULL)) return DOSTRUE; SetIoErr(ERROR_OBJECT_NOT_FOUND); return DOSFALSE; }
struct DosList *LockDosList(ULONG f) { return NULL; }
void UnLockDosList(ULONG f) { }
struct DosList *FindDosEntry(struct DosList *l, CONST_STRPTR n, ULONG f) { return NULL; }
struct DosList *NextDosEntry(struct DosList *l, ULONG f) { return NULL; }
LONG StrToDate(struct DateTime *d)
{
    static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    struct ClockData c = { 0 };
    int a, b, e = 0;
    char m[4] = "";
    if (d->dat_StrTime && *d->dat_StrTime) {
        if (sscanf(d->dat_StrTime, "%d:%d:%d", &a, &b, &e) < 2 || a < 0 || a > 23 || b < 0 || b > 59) return DOSFALSE;
        d->dat_Stamp.ds_Minute = a * 60 + b; d->dat_Stamp.ds_Tick = e * TICKS_PER_SECOND;
    }
    if (d->dat_StrDate && *d->dat_StrDate) {
        int i;
        if (sscanf(d->dat_StrDate, "%d-%3[A-Za-z]-%d", &a, m, &e) == 3) { for (i = 0; i < 12 && Strnicmp(mon + i * 3, m, 3); i++) ; if (i == 12) return DOSFALSE; c.mday = a; c.month = i + 1; c.year = e; }
        else if (sscanf(d->dat_StrDate, "%d-%d-%d", &a, &b, &e) == 3) {
            if (d->dat_Format == FORMAT_INT) { c.year = a; c.month = b; c.mday = e; } else if (d->dat_Format == FORMAT_USA) { c.month = a; c.mday = b; c.year = e; } else { c.mday = a; c.month = b; c.year = e; }
        } else return DOSFALSE;
        if (c.year < 100) c.year += c.year < 78 ? 2000 : 1900;
        if (c.month < 1 || c.month > 12 || c.mday < 1 || c.mday > 31) return DOSFALSE;
        d->dat_Stamp.ds_Days = Date2Amiga(&c) / 86400;
    }
    return DOSTRUE;
}
/* locale.library and arossupport */
struct Catalog *OpenCatalogA(const struct Locale *l, CONST_STRPTR n, const struct TagItem *t) { return NULL; }
struct Catalog *OpenCatalog(const struct Locale *l, CONST_STRPTR n, Tag t, ...) { return NULL; }
void CloseCatalog(struct Catalog *c) { }
CONST_STRPTR GetCatalogStr(const struct Catalog *c, ULONG n, CONST_STRPTR s) { return s; }
ULONG ConvToUpper(const struct Locale *l, ULONG c) { return ToUpper(c); }
ULONG ConvToLower(const struct Locale *l, ULONG c) { return ToLower(c); }
ULONG IsPrint(const struct Locale *l, ULONG c) { return (c >= 32 && c < 127) || c >= 160; }
ULONG IsLower(const struct Locale *l, ULONG c) { return ToUpper(c) != c; }
ULONG IsUpper(const struct Locale *l, ULONG c) { return ToLower(c) != c; }
ULONG IsAlpha(const struct Locale *l, ULONG c) { return IsLower(l, c) || IsUpper(l, c); }
ULONG IsDigit(const struct Locale *l, ULONG c) { return c >= '0' && c <= '9'; }
ULONG IsSpace(const struct Locale *l, ULONG c) { return c == 32 || (c >= 9 && c <= 13) || c == 160; }
LONG StrnCmp(const struct Locale *l, CONST_STRPTR a, CONST_STRPTR b, LONG n, ULONG t) { return t == SC_ASCII ? strncmp(a, b, n < 0 ? 0x7FFFFFFF : n) : Strnicmp(a, b, n < 0 ? 0x7FFFFFFF : n); }
struct Locale *OpenLocale(CONST_STRPTR n)
{
    static struct Locale l;
    l.loc_LocaleName = l.loc_LanguageName = "english"; l.loc_PrefLanguages[0] = "english";
    l.loc_DateTimeFormat = "%A %B %e %Y %q:%M%p"; l.loc_DateFormat = l.loc_ShortDateFormat = "%d-%b-%y"; l.loc_TimeFormat = l.loc_ShortTimeFormat = "%H:%M:%S";
    l.loc_DecimalPoint = "."; l.loc_GroupSeparator = ",";
    return &l;
}
void CloseLocale(struct Locale *l) { }
int bug(const char *f, ...) { char t[200]; va_list a; va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a); t[strcspn(t, "\n")] = 0; qrx_log("%s", t); return 0; }
int kprintf(const char *f, ...) { char t[200]; va_list a; va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a); t[strcspn(t, "\n")] = 0; qrx_log("%s", t); return 0; }

/* ------------------------------------------------------------------ ReadArgs */
typedef struct { char names[64]; int a, k, s, n, m, f, t; } Tm;
struct RAD { struct RAD *next; char *buf; };
static int kw(const Tm *t, const char *w)               /* NAME=ALIAS */
{
    const char *p = t->names;
    int l = strlen(w);
    while (*p) { const char *e = strchr(p, '='); int n = e ? e - p : (int)strlen(p); if (n == l && !Strnicmp(p, w, n)) return 1; p += n; if (*p) p++; }
    return 0;
}
struct RDArgs *ReadArgs(CONST_STRPTR tmpl, IPTR *arr, struct RDArgs *rda)
{
    Tm tm[24];
    int nt = 0, i, nw = 0, err = 0, quoted[64], used[64] = { 0 };
    char *w[64], *buf, *d;
    IPTR *multi = NULL;
    const char *p, *line = rda && rda->RDA_Source.CS_Buffer ? (const char *)rda->RDA_Source.CS_Buffer : krn_args();
    struct RAD *rad;
    int len = rda && rda->RDA_Source.CS_Buffer ? rda->RDA_Source.CS_Length : (int)strlen(line);
    while (len && (line[len - 1] == '\n' || line[len - 1] == ' ')) len--;
    if (!rda && len == 1 && line[0] == '?') {           /* the template, then a line from the user */
        static char in[256];
        Printf("%s: ", tmpl); Flush(Output());
        if (!FGets(Input(), in, sizeof in)) in[0] = 0;
        line = in; len = strcspn(in, "\n");
    }
    for (p = tmpl; *p && nt < 24; nt++) {
        Tm *t = &tm[nt];
        memset(t, 0, sizeof *t);
        for (i = 0; *p && *p != ',' && *p != '/'; p++) if (i < 63) t->names[i++] = *p;
        while (*p == '/') {
            switch (ToUpper(p[1])) { case 'A': t->a = 1; break; case 'K': t->k = 1; break; case 'S': t->s = 1; break; case 'N': t->n = 1; break;
                                     case 'M': t->m = 1; break; case 'F': t->f = 1; break; case 'T': t->t = t->s = 1; break; }
            p += p[1] ? 2 : 1;
        }
        if (*p == ',') p++;
    }
    rad = AllocVec(sizeof *rad + len * 2 + 2 + 65 * sizeof(IPTR) + 24 * sizeof(LONG) + 64 * sizeof(LONG), MEMF_CLEAR);
    if (!rad) { SetIoErr(ERROR_NO_FREE_STORE); return NULL; }
    {
        LONG *nums = (LONG *)(rad + 1);
        int nn = 0, nm = 0, rest = -1;
        multi = (IPTR *)(nums + 88);
        buf = d = (char *)(multi + 65);
        for (p = line; p < line + len && nw < 64; ) {
            while (p < line + len && (*p == ' ' || *p == '\t')) p++;
            if (p >= line + len) break;
            w[nw] = d; quoted[nw] = 0;
            if (*p == '"') {
                quoted[nw] = 1;
                for (p++; p < line + len && *p != '"'; p++) { if (*p == '*' && p + 1 < line + len) { p++; *d++ = *p == 'N' || *p == 'n' ? '\n' : *p == 'E' || *p == 'e' ? 27 : *p; } else *d++ = *p; }
                if (p < line + len) p++;
            } else while (p < line + len && *p != ' ' && *p != '\t') { if (*p == '=' && d != w[nw]) { p++; break; } *d++ = *p++; }
            *d++ = 0; nw++;
        }
#define SET(i_, word) do { Tm *t_ = &tm[i_]; const char *v_ = (word); \
        if (t_->n) { LONG x_; char *e_; x_ = strtol(v_, &e_, 10); if (*e_ || e_ == v_) err = ERROR_BAD_NUMBER; nums[nn] = x_; \
            if (t_->m) multi[nm++] = (IPTR)&nums[nn]; else arr[i_] = (IPTR)&nums[nn]; nn++; } \
        else if (t_->m) multi[nm++] = (IPTR)v_; else arr[i_] = (IPTR)v_; tm[i_].names[63] = 1; } while (0)
        for (i = 0; i < nw && !err; i++) {              /* keywords and switches */
            int j;
            if (used[i] || quoted[i]) continue;
            for (j = 0; j < nt; j++) {
                if (!kw(&tm[j], w[i])) continue;
                used[i] = 1;
                if (tm[j].t) arr[j] = !arr[j]; else if (tm[j].s) arr[j] = DOSTRUE;
                else if (i + 1 >= nw) err = ERROR_KEY_NEEDS_ARG;
                else if (tm[j].m) while (i + 1 < nw) { int k; for (k = 0; k < nt && (quoted[i + 1] || !kw(&tm[k], w[i + 1])); k++) ; if (k < nt) break; used[++i] = 1; SET(j, w[i]); }
                else { used[i + 1] = 1; SET(j, w[i + 1]); i++; }
                break;
            }
        }
        for (i = 0; i < nt && !err; i++) {              /* the rest by position */
            int j;
            if (tm[i].k || tm[i].s || tm[i].names[63]) continue;
            if (tm[i].m) { rest = i; continue; }
            if (rest >= 0) {                            /* behind a /M: from the end */
                for (j = nw - 1; j >= 0 && used[j]; j--) ;
                if (j < 0 || !tm[i].a) continue;
            } else { for (j = 0; j < nw && used[j]; j++) ; if (j == nw) continue; }
            used[j] = 1;
            if (tm[i].f) { char *t = d; const char *q = line + len; int k; (void)q; for (k = j; k < nw; k++) { used[k] = 1; d += sprintf(d, "%s%s", k > j ? " " : "", w[k]); if (d > buf + len * 2) break; } d++; SET(i, t); }
            else SET(i, w[j]);
        }
        for (i = 0; i < nt; i++) if (tm[i].m && !tm[i].k) rest = i;
        for (i = 0; i < nw && !err; i++) if (!used[i]) { if (rest < 0) err = ERROR_TOO_MANY_ARGS; else { used[i] = 1; SET(rest, w[i]); } }
        for (i = 0; i < nt; i++) { if (tm[i].m) arr[i] = nm ? (IPTR)multi : tm[i].a ? 0 : arr[i]; if (!err && tm[i].a && !tm[i].names[63]) err = ERROR_REQUIRED_ARG_MISSING; }
    }
    if (err) { FreeVec(rad); SetIoErr(err); return NULL; }
    if (!rda) { rda = AllocVec(sizeof *rda, MEMF_CLEAR); if (!rda) { FreeVec(rad); return NULL; } rda->RDA_Flags = 0x40000000; }
    rda->RDA_DAList = (IPTR)rad;
    SetIoErr(0);
    return rda;
}
void FreeArgs(struct RDArgs *r) { if (!r) return; FreeVec((APTR)r->RDA_DAList); r->RDA_DAList = 0; if (r->RDA_Flags & 0x40000000) FreeVec(r); }
STRPTR GetArgStr(void) { return (STRPTR)krn_args(); }

/* ------------------------------------------------------------------ variables, programs */
static struct var { struct var *next; char *v; char n[]; } *vars;
static struct var *vfind(const char *n) { struct var *v; for (v = vars; v; v = v->next) if (!Stricmp(v->n, n)) return v; return NULL; }
LONG SetVar(CONST_STRPTR n, CONST_STRPTR s, LONG len, LONG f)
{
    struct var *v;
    if (len < 0) len = strlen(s);
    Forbid();
    v = vfind(n);
    if (!v) { v = krn_malloc(sizeof *v + strlen(n) + 1); if (v) { strcpy(v->n, n); v->next = vars; vars = v; } }
    if (v) { krn_free(v->v); v->v = krn_malloc(len + 1); if (v->v) { memcpy(v->v, s, len); v->v[len] = 0; } }
    Permit();
    return v ? DOSTRUE : DOSFALSE;
}
LONG GetVar(CONST_STRPTR n, STRPTR b, LONG len, LONG f)
{
    struct var *v = vfind(n);
    if (!v || !v->v) { SetIoErr(ERROR_OBJECT_NOT_FOUND); return -1; }
    snprintf(b, len, "%s", v->v);
    SetIoErr(strlen(v->v));
    return strlen(b);
}
LONG DeleteVar(CONST_STRPTR n, ULONG f) { struct var *v = vfind(n); if (!v) return DOSFALSE; krn_free(v->v); v->v = NULL; return DOSTRUE; }
LONG SystemTagList(CONST_STRPTR cmd, const struct TagItem *t)
{
    char n[128], err[128], real[256];
    const char *a = strchr(cmd, ' ');
    QProc *p;
    snprintf(n, sizeof n, "%.*s", a ? (int)(a - cmd) : (int)strlen(cmd), cmd);
    snprintf(real, sizeof real, "%s", n);
    if (!krn_exists(real, NULL, NULL, NULL)) snprintf(real, sizeof real, "SYS:C/%s", n);
    p = qrx_launch(real, a ? a + 1 : "", krn_con(), err, sizeof err);
    if (!p) { SetIoErr(ERROR_OBJECT_NOT_FOUND); return -1; }
    if (GetTagData(SYS_Asynch, FALSE, t)) return 0;
    return qrx_wait(p);
}
LONG SystemTags(CONST_STRPTR cmd, Tag t, ...) { struct TagItem l[24]; va_list a; va_start(a, t); aros_tags(t, a, l, 24); va_end(a); return SystemTagList(cmd, l); }
LONG Execute(CONST_STRPTR cmd, BPTR in, BPTR out) { return SystemTagList(cmd, NULL) >= 0 ? DOSTRUE : DOSFALSE; }
/* another task of the program */
struct start { void (*entry)(void); struct Process *made; const char *name; };
static void *task_main(void *a)
{
    struct start *s = a;
    void (*entry)(void) = s->entry;
    struct Task *t = FindTask(NULL);
    if (s->name) t->tc_Node.ln_Name = (char *)s->name;
    s->made = (struct Process *)t;
    entry();
    return NULL;
}
struct Process *CreateNewProc(const struct TagItem *tags)
{
    struct start *s = AllocVec(sizeof *s, MEMF_CLEAR);
    struct Process *p;
    int i;
    if (!s) return NULL;
    s->entry = (void (*)(void))GetTagData(NP_Entry, 0, tags);
    s->name = (const char *)GetTagData(NP_Name, 0, tags);
    if (!s->entry || !krn_thread(task_main, s, GetTagData(NP_StackSize, 32768, tags), s->name)) { FreeVec(s); return NULL; }
    for (i = 0; i < 500 && !*(struct Process *volatile *)&s->made; i++) qrx_sleep(2);
    p = s->made;
    FreeVec(s);
    return p;
}
struct Process *CreateNewProcTags(Tag t, ...) { struct TagItem l[24]; va_list a; va_start(a, t); aros_tags(t, a, l, 24); va_end(a); return CreateNewProc(l); }
void aros_dos_init(void) { }
