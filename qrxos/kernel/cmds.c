/* The terminal's commands. Everything else is looked for on the disc and started. */
#include "kernel.h"
#include <arpa/inet.h>
#include <dirent.h>
#include <netdb.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define P(...) qcon_printf(c, __VA_ARGS__)
static char *full(const char *cwd, const char *p, char *out)
{
    char t[300];
    if (p[0] == '/' || strchr(p, ':')) return qrx_path(p, out, 256);
    snprintf(t, sizeof t, "%s/%s", cwd, p);
    return qrx_path(t, out, 256);
}
static int split(char *s, char **v, int max)
{
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (*s == '"') { v[n++] = ++s; while (*s && *s != '"') s++; } else { v[n++] = s; while (*s && *s != ' ') s++; }
        if (*s) *s++ = 0;
    }
    return n;
}
static int cmp(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static void list(QConsole *c, const char *dir, int details)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    char *names[256];
    int n = 0, i, col = 0;
    if (!d) { P("%s: no such directory\n", dir); return; }
    while (n < 256 && (e = readdir(d))) {
        char b[300];
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat st = { 0 };
        if (details && e->d_type != DT_DIR) { char p[600]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); stat(p, &st); }
        snprintf(b, sizeof b, "%s%s\t%ld", e->d_name, e->d_type == DT_DIR ? "/" : "", (long)st.st_size);
        if ((names[n] = strdup(b))) n++;
    }
    closedir(d);
    qsort(names, n, sizeof *names, cmp);
    for (i = 0; i < n; i++) {
        char *t = strchr(names[i], '\t');
        int dirp = t[-1] == '/';
        *t = 0;
        if (details) { if (dirp) P("\033[96m%-40s\033[0m  drawer\n", names[i]); else P("%-40s %8s\n", names[i], t + 1); }
        else { P(dirp ? "\033[96m%-25.25s\033[0m " : "%-25.25s ", names[i]); if (++col % 3 == 0) P("\n"); }
        free(names[i]);
    }
    if (!details && col % 3) P("\n");
    P("\033[90m%d entries\033[0m\n", n);
}
static int copy(const char *a, const char *b)
{
    static char buf[8192];
    FILE *f = fopen(a, "rb"), *g = f ? fopen(b, "wb") : NULL;
    size_t n;
    int ok = f && g;
    while (ok && (n = fread(buf, 1, sizeof buf, f)) > 0) if (fwrite(buf, 1, n, g) != n) ok = 0;
    if (f) fclose(f);
    if (g && fclose(g)) ok = 0;
    return ok;
}
static volatile int pong;
static void on_echo(const uint8_t *ip, uint16_t seq, uint64_t us, uint8_t ttl, const uint8_t *d, size_t n)
{ (void)ip; (void)d; (void)n; (void)ttl; if (seq) pong = us ? (int)us : 1; }

static int find_program(const char *cwd, const char *n, char *out)
{
    static const char *const dirs[] = { NULL, "/cd/C", "/cd/Apps", "/cd/Windows", "/cd/Linux", "/cd/Amiga", "/ram" };
    char t[300];
    struct stat st;
    unsigned i, k;
    for (i = 0; i < sizeof dirs / sizeof dirs[0]; i++)
        for (k = 0; k < 2; k++) {
            if (dirs[i] && strpbrk(n, "/:")) return 0;
            if (dirs[i]) snprintf(t, sizeof t, "%s/%s%s", dirs[i], n, k ? ".exe" : ""); else snprintf(t, sizeof t, "%s%s", n, k ? ".exe" : "");
            full(cwd, t, out);
            if (stat(out, &st) == 0 && !S_ISDIR(st.st_mode)) return 1;
        }
    return 0;
}
static const char help[] =
    "Files      dir [-l] [DIR]  cd DIR  type FILE  copy A B  delete FILE\n"
    "           makedir DIR  rename A B  volumes: SYS: RAM: VMU: SD0: PC:\n"
    "Programs   NAME [ARGS]     SH-4, Windows, Linux i386 or AmigaOS 3.x, by the file\n"
    "           execute FILE runs the commands of a file\n"
    "           run NAME [ARGS] in the background   open FILE   status   break N   kill N\n"
    "System     avail  threads  version  date  clear  echo TEXT  exit\n"
    "Sound      play FILE.wav|FILE.mid|stop   beep [HZ]   volume [0-100]\n"
    "Network    dial   hangup   netstat   ping HOST   wget URL [FILE]\n"
    "Look       wallpaper FILE.565   overscan 0-12\n";

static int show_thread(kthread_t *t, void *c)
{
    P("%4d  priority %2d  %7lu ms  %s\n", (int)t->tid, (int)t->prio, (unsigned long)t->cpu_time.total, t->label);
    return 0;
}
/* -1 closes the terminal */
int shell_command(QConsole *c, char *line, char *cwd, int cwdn)
{
    char *v[16], b[256], d[256], rest[256], *q;
    int n;
    struct stat st;
    for (q = line + strlen(line); q > line && (q[-1] == '\n' || q[-1] == ' ' || q[-1] == '\r'); ) *--q = 0;
    while (*line == ' ') line++;
    if (!*line || *line == ';' || *line == '#') return 0;
    q = line;
    if (*q == '"') { q = strchr(q + 1, '"'); q = q ? q + 1 : line; } else while (*q && *q != ' ') q++;
    while (*q == ' ') q++;
    snprintf(rest, sizeof rest, "%s", q);
    n = split(line, v, 16);
#define IS(a, b) (!strcasecmp(v[0], a) || !strcasecmp(v[0], b))
    if (IS("help", "?")) P("%s", help);
    else if (IS("exit", "endcli")) return -1;
    else if (IS("clear", "cls")) qcon_clear(c);
    else if (IS("echo", "echo")) P("%s\n", rest);
    else if (IS("prof", "prof")) proc_prof(n > 1);
    else if (IS("threads", "ps")) {
        thd_each(show_thread, c);
    } else if (IS("execute", "source") && n > 1) {
        FILE *f = fopen(full(cwd, v[1], b), "r");
        char l[256];
        int r = 0;
        if (!f) { P("%s: not found\n", b); return 0; }
        if (fread(l, 1, 4, f) == 4 && (!memcmp(l, "\177ELF", 4) || !memcmp(l, "MZ", 2) || !memcmp(l, "\0\0\3\xF3", 4))) { fclose(f); P("%s: a program, not a file of commands\n", b); return 0; }
        rewind(f);
        while (!r && !c->closing && fgets(l, sizeof l, f)) r = shell_command(c, l, cwd, cwdn);
        fclose(f);
        return r;
    } else if (IS("wait", "sleep")) thd_sleep(atoi(rest) * 1000);
    else if (IS("cd", "chdir")) {
        DIR *h;
        full(cwd, n > 1 ? v[1] : "/cd", b);
        if (!strcmp(b, "/") || (h = opendir(b))) { if (strcmp(b, "/")) closedir(h); snprintf(cwd, cwdn, "%s", b); } else P("%s: no such directory\n", b);
    } else if (IS("dir", "ls") || IS("list", "list")) {
        int l = IS("list", "list"), i = 1;
        if (n > 1 && !strcmp(v[1], "-l")) { l = 1; i++; }
        list(c, full(cwd, n > i ? v[i] : ".", b), l);
    } else if (IS("type", "cat") && n > 1) {
        FILE *f = fopen(full(cwd, v[1], b), "rb");
        char t[256];
        size_t k;
        if (!f) P("%s: not found\n", b);
        while (f && !c->closing && (k = fread(t, 1, sizeof t, f)) > 0) qcon_write(c, t, k);
        if (f) fclose(f);
    } else if (IS("copy", "cp") && n > 2) {
        full(cwd, v[1], b); full(cwd, v[2], d);
        if (stat(d, &st) == 0 && S_ISDIR(st.st_mode)) { q = strrchr(b, '/'); snprintf(d + strlen(d), sizeof d - strlen(d), "%s", q ? q : b); }
        P(copy(b, d) ? "%s -> %s\n" : "cannot copy %s to %s\n", b, d);
    } else if (IS("delete", "rm") && n > 1) { if (unlink(full(cwd, v[1], b))) P("cannot delete %s\n", b); }
    else if (IS("makedir", "mkdir") && n > 1) { if (mkdir(full(cwd, v[1], b), 0777)) P("cannot make %s\n", b); }
    else if (IS("rename", "mv") && n > 2) {
        full(cwd, v[1], b); full(cwd, v[2], d);
        if (rename(b, d) && !(copy(b, d) && unlink(b) == 0)) P("cannot rename %s\n", b);
    } else if (IS("avail", "free")) {
        uint32_t f, t, vf;
        qrx_meminfo(&f, &t, &vf);
        P("Main memory   %6lu KB of %lu KB free\nVideo memory  %6lu KB free for windows\n", (unsigned long)f / 1024, (unsigned long)t / 1024, (unsigned long)vf / 1024);
    } else if (IS("version", "ver")) P("QRX OS One for Dreamcast, built " __DATE__ "\nSH-4 at 200 MHz, KallistiOS kernel, AROS API, Win32, Linux i386, AmigaOS 3.x\n");
    else if (IS("date", "date")) { time_t t = time(NULL); P("%s", asctime(localtime(&t))); }
    else if (IS("status", "ps")) {
        QProc *p;
        P("%3s %-28s %-8s %8s\n", "No", "Program", "Kind", "Memory");
        for (p = proc_list; p; p = p->next) if (!p->done) P("%3d %-28.28s %-8s %6lu K\n", p->id, p->name, p->kind, (unsigned long)(p->image_size + p->mem_used) / 1024);
    } else if ((IS("break", "break") || IS("kill", "kill")) && n > 1) {
        QProc *p;
        for (p = proc_list; p; p = p->next) if (p->id == atoi(v[1]) && !p->done) { if (IS("kill", "kill")) qrx_kill(p); else qrx_break(p); return 0; }
        P("no program %s\n", v[1]);
    } else if (IS("play", "play") && n > 1) { if (!strcasecmp(v[1], "stop")) midi_play_file(NULL); else if (!qsnd_play_wav(full(cwd, v[1], b)) && !midi_play_file(b)) P("%s: neither a WAV file with PCM sound nor a MIDI file\n", b); }
    else if (IS("beep", "beep")) qsnd_beep(n > 1 ? atoi(v[1]) : 880, 200);
    else if (IS("volume", "vol")) { if (n > 1) { cfg.volume = atoi(v[1]); cfg_apply(); } P("volume %d\n", qsnd_get_master(NULL)); }
    else if (IS("wallpaper", "wallpaper") && n > 1) { if (!video_load_wallpaper(full(cwd, v[1], b))) P("%s: not a wallpaper\n", b); }
    else if (IS("overscan", "overscan") && n > 1) { cfg.overscan = atoi(v[1]); cfg_apply(); }
    else if (IS("dial", "dial")) {
        int s = -1;
        net_dial();
        while (!c->closing && net_state != NET_UP && net_state != NET_FAILED) { if (net_state != s) { s = net_state; P("%s\n", net_text); } thd_sleep(100); }
        P("%s\n", net_text);
    } else if (IS("hangup", "hangup")) { net_hangup(); P("%s\n", net_text); }
    else if (IS("netstat", "ifconfig")) P("%s\n", net_text);
    else if (IS("ping", "ping") && n > 1) {
        struct addrinfo hints = { .ai_family = AF_INET }, *ai;
        struct in_addr a;
        uint8_t ip[4];
        int i, k;
        if (net_state != NET_UP) { P("not connected\n"); return 0; }
        if (!inet_aton(v[1], &a)) {
            if (getaddrinfo(v[1], "80", &hints, &ai) || !ai) { P("%s: unknown host\n", v[1]); return 0; }
            a = ((struct sockaddr_in *)ai->ai_addr)->sin_addr; freeaddrinfo(ai);
        }
        memcpy(ip, &a, 4);
        net_icmp_echo_cb = on_echo;
        for (i = 1; i <= 4 && !c->closing; i++) {
            pong = 0;
            net_icmp_send_echo(net_default_dev, ip, 0x5158, i, (const uint8_t *)"QRX OS One", 10);
            for (k = 0; k < 200 && !pong; k++) thd_sleep(10);
            if (pong) P("answer from %d.%d.%d.%d: %d.%d ms\n", ip[0], ip[1], ip[2], ip[3], pong / 1000, pong / 100 % 10); else P("no answer\n");
            thd_sleep(300);
        }
    } else if (IS("wget", "wget") && n > 1) {
        char err[128] = "";
        FILE *f;
        int got;
        q = strrchr(v[1], '/');
        snprintf(d, sizeof d, "/ram/%s", q && q[1] ? q + 1 : "index.html");
        f = fopen(n > 2 ? full(cwd, v[2], d) : d, "wb");
        if (!f) { P("cannot write %s\n", d); return 0; }
        got = net_http_get(v[1], f, err, sizeof err);
        fclose(f);
        if (got < 0) { unlink(d); P("%s\n", err); } else P("%d bytes -> %s\n", got, d);
    } else if (IS("open", "open") && n > 1) open_file(full(cwd, v[1], b));
    else if (IS("run", "run") && n > 1) {
        char args[256];
        q = strstr(rest, v[1]); q = q ? q + strlen(v[1]) : rest;
        while (*q == ' ' || *q == '"') q++;
        snprintf(args, sizeof args, "%s", q);
        if (!find_program(cwd, v[1], b)) P("%s: not found\n", v[1]); else terminal_run(v[1], b, args);
    } else if (find_program(cwd, v[0], b)) {
        char err[160] = "";
        QProc *p = qrx_launch(b, rest, c, err, sizeof err);
        int code;
        if (!p) { P("%s\n", err); return 0; }
        code = qrx_wait(p);
        c->raw = 0;
        if (code) P("\033[0m\033[90m[%s ended with %d]\033[0m\n", v[0], code);
    } else P("%s: unknown command (help)\n", v[0]);
    return 0;
}
