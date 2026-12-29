/* The network: the modem with PPP, or a broadband/LAN adapter with DHCP. */
#include "kernel.h"
#include <arpa/inet.h>
#include <dc/modem/modem.h>
#include <dc/net/broadband_adapter.h>
#include <dc/net/lan_adapter.h>
#include <errno.h>
#include <kos/net.h>
#include <netdb.h>
#include <netinet/in.h>
#include <ppp/ppp.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

volatile int net_state = NET_OFF;
char net_text[96] = "Not connected";
int net_rate;
NetCfg net_cfg = { "1111111", "dream", "dreamcast", "", 1 };
static volatile int busy, inited, ppp_on;

int qrx_net_up(char *ip, int n)
{
    netif_t *d = net_default_dev;
    if (ip && n) ip[0] = 0;
    if (net_state != NET_UP || !d) return 0;
    if (ip) snprintf(ip, n, "%d.%d.%d.%d", d->ip_addr[0], d->ip_addr[1], d->ip_addr[2], d->ip_addr[3]);
    return 1;
}
static void state(int s, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt); vsnprintf(net_text, sizeof net_text, fmt, a); va_end(a);
    net_state = s;
    qrx_log("net: %s", net_text);
    video_dirty();
}
static void set_dns(void)
{
    struct in_addr a;
    if (net_default_dev && net_cfg.dns[0] && inet_aton(net_cfg.dns, &a)) memcpy(net_default_dev->dns, &a.s_addr, 4);
}
static void up(const char *how)
{
    char ip[20];
    set_dns();
    net_state = NET_UP;
    qrx_net_up(ip, sizeof ip);
    state(NET_UP, "%s, address %s", how, ip);
}
static void *lan_thread(void *a)
{
    (void)a;
    if (bba_init() < 0) la_init();
    net_init(0);
    inited = 1;
    if (net_default_dev && net_default_dev->ip_addr[0]) up("Broadband adapter");
    busy = 0;
    return NULL;
}
static void *dial_thread(void *a)
{
    int r;
    (void)a;
    while (!inited) thd_sleep(100);
    if (!modem_init()) { state(NET_FAILED, "No modem found"); busy = 0; return NULL; }
    state(NET_DIALING, "Dialling %s ...", net_cfg.number);
    ppp_init();
    r = ppp_modem_init(net_cfg.number, net_cfg.blind, &net_rate);
    if (r < 0) {
        ppp_shutdown();
        state(NET_FAILED, r == -2 ? "No dial tone" : r == -4 ? "The other side does not answer" : "The modem does not dial");
        busy = 0;
        return NULL;
    }
    state(NET_LOGIN, "Connected at %d bit/s, logging in ...", net_rate);
    ppp_set_login(net_cfg.user, net_cfg.pass);
    if (ppp_connect() < 0) { ppp_shutdown(); modem_shutdown(); state(NET_FAILED, "The login failed (PPP)"); busy = 0; return NULL; }
    ppp_on = 1;
    net_init(0);        /* without a network card the first call gave up before UDP and TCP; does nothing the second time */
    up("Modem");
    busy = 0;
    return NULL;
}
static void go(void *(*f)(void *))
{
    kthread_attr_t at = { .stack_size = 32768, .prio = 12, .label = "network", .create_detached = 1 };
    busy = 1;
    if (!thd_create_ex(&at, f, NULL)) busy = 0;
}
void net_start(void) { go(lan_thread); }
void net_dial(void) { if (net_state == NET_OFF || net_state == NET_FAILED) { state(NET_DIALING, "Looking for the modem ..."); go(dial_thread); } }
void net_hangup(void)
{
    if (!ppp_on) return;
    ppp_shutdown();
    modem_shutdown();
    ppp_on = 0;
    state(NET_OFF, "Not connected");
}
static int cgetc(int s, char *buf, int *h, int *t)
{
    if (*h == *t) { int n = recv(s, buf, 1024, 0); if (n <= 0) return -1; *h = 0; *t = n; }
    return (uint8_t)buf[(*h)++];
}
/* HTTP/1.0 without encryption; follows no redirections, but says where they lead */
int net_http_get(const char *url, FILE *out, char *err, int errn)
{
    char host[128], port[8] = "80", line[512], *path, *p;
    static char buf[1024];
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *ai;
    int s, h = 0, t = 0, n, code = 0, total = 0, c;
    if (!strncasecmp(url, "https:", 6)) { snprintf(err, errn, "https is not supported"); return -1; }
    if (!strncasecmp(url, "http://", 7)) url += 7;
    snprintf(host, sizeof host, "%s", url);
    if ((path = strchr(host, '/'))) *path = 0;
    path = strchr(url, '/');
    if ((p = strchr(host, ':'))) { *p = 0; snprintf(port, sizeof port, "%s", p + 1); }
    if (net_state != NET_UP) { snprintf(err, errn, "not connected (dial first)"); return -1; }
    if (getaddrinfo(host, port, &hints, &ai) || !ai) { snprintf(err, errn, "%s: unknown host", host); return -1; }
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0 || connect(s, ai->ai_addr, ai->ai_addrlen) < 0) { snprintf(err, errn, "%s does not answer (%s)", host, strerror(errno)); freeaddrinfo(ai); if (s >= 0) close(s); return -1; }
    freeaddrinfo(ai);
    n = snprintf(line, sizeof line, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: QRXOSOne\r\nConnection: close\r\n\r\n", path ? path : "/", host);
    send(s, line, n, 0);
    for (n = 0; (c = cgetc(s, buf, &h, &t)) >= 0; ) {   /* the head */
        if (c == '\r') continue;
        if (c != '\n') { if (n < (int)sizeof line - 1) line[n++] = c; continue; }
        line[n] = 0;
        if (!n) break;
        if (!code) { p = strchr(line, ' '); code = p ? atoi(p) : -1; }
        if (code >= 300 && code < 400 && !strncasecmp(line, "Location:", 9)) snprintf(err, errn, "moved to%s", line + 9);
        n = 0;
    }
    if (code != 200) { if (code < 300 || code >= 400) snprintf(err, errn, "the server says %d", code); close(s); return -1; }
    for (;;) {
        if (h < t) { fwrite(buf + h, 1, t - h, out); total += t - h; }
        t = recv(s, buf, sizeof buf, 0); h = 0;
        if (t <= 0) break;
    }
    close(s);
    return total;
}
