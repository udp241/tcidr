#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <conio.h>

#define CONNECTING (WSAGetLastError() == WSAEWOULDBLOCK)
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

typedef int  SOCKET;
typedef int  LONG;

#define INVALID_SOCKET (-1)
#define CONNECTING (errno == EINPROGRESS)
#define closesocket close
#define Sleep(ms) usleep((ms) * 1000)
#define InterlockedExchange(p, v) __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST)
#endif
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#endif

#define TCIDR_VERSION  "1.1"
#define TCIDR_AUTHOR   "@wljt"
#define MAX_HOSTS     4096
#define MAX_WORKERS   256
#define ENTRY_W       34
#define HEADER_LINES  4

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

#define CYAN    "\x1b[38;5;87m"
#define GREEN   "\x1b[38;5;120m"
#define RED     "\x1b[38;5;203m"
#define YELLOW  "\x1b[38;5;221m"
#define BLUE    "\x1b[38;5;75m"
#define ORANGE  "\x1b[38;5;215m"
#define GRAY    "\x1b[38;5;245m"
#define RESET   "\x1b[0m"


static int parse_ipv4(const char *s, const char **end, uint32_t *out)
{
    uint32_t v = 0;
    int i;

    for (i = 0; i < 4; i++) {
        unsigned octet = 0;
        int digits = 0;

        if (!isdigit((unsigned char)*s))
            return 0;
        while (isdigit((unsigned char)*s)) {
            octet = octet * 10 + (unsigned)(*s - '0');
            s++;
            if (++digits > 3 || octet > 255)
                return 0;
        }
        v = (v << 8) | octet;
        if (i < 3) {
            if (*s != '.')
                return 0;
            s++;
        }
    }

    *out = v;
    if (end)
        *end = s;
    return 1;
}

static int parse_uint(const char *s, unsigned lo, unsigned hi, unsigned *out)
{
    unsigned v = 0;
    int digits = 0;

    if (!*s)
        return 0;
    for (; *s; s++) {
        if (!isdigit((unsigned char)*s) || ++digits > 5)
            return 0;
        v = v * 10 + (unsigned)(*s - '0');
    }
    if (v < lo || v > hi)
        return 0;
    *out = v;
    return 1;
}

static int parse_range(const char *in, uint32_t *first, uint32_t *last)
{
    char buf[64];
    const char *p;
    size_t len;
    uint32_t a, b;

    while (isspace((unsigned char)*in))
        in++;
    len = strlen(in);
    while (len && isspace((unsigned char)in[len - 1]))
        len--;
    if (len == 0 || len >= sizeof buf)
        return 0;
    memcpy(buf, in, len);
    buf[len] = '\0';

    if (!parse_ipv4(buf, &p, &a))
        return 0;

    if (*p == '\0') {
        *first = *last = a;
        return 1;
    }

    if (*p == '/') {
        unsigned prefix;
        uint32_t mask, net, bcast;

        if (!parse_uint(p + 1, 0, 32, &prefix))
            return 0;
        mask = prefix ? 0xFFFFFFFFu << (32 - prefix) : 0;
        net = a & mask;
        bcast = net | ~mask;
        if (prefix >= 31) {
            *first = net;
            *last = bcast;
        } else {
            *first = net + 1;
            *last = bcast - 1;
        }
        return 1;
    }

    if (*p == '-') {
        const char *q;
        unsigned octet;

        p++;
        if (parse_ipv4(p, &q, &b) && *q == '\0') {
        } else if (parse_uint(p, 0, 255, &octet)) {
            b = (a & 0xFFFFFF00u) | octet;
        } else {
            return 0;
        }
        if (b < a)
            return 0;
        *first = a;
        *last = b;
        return 1;
    }

    return 0;
}


static void normalize_target(const char *in, char *out, size_t n)
{
    const char *p = in;
    const char *scheme, *cut;
    char *at, *colon;
    size_t o = 0, len;

    while (*p && isspace((unsigned char)*p))
        p++;
    scheme = strstr(p, "://");
    if (scheme)
        p = scheme + 3;

    if (*p == '[') {
        p++;
        while (*p && *p != ']' && o + 1 < n)
            out[o++] = *p++;
    } else {
        while (*p && o + 1 < n) {
            if (*p == '?' || *p == '#')
                break;
            if (*p == '/') {
                cut = p + 1;
                if (!*cut || strspn(cut, "0123456789") != strlen(cut))
                    break;
            }
            out[o++] = *p++;
        }
    }
    out[o] = '\0';

    at = strrchr(out, '@');
    if (at)
        memmove(out, at + 1, strlen(at + 1) + 1);

    colon = strchr(out, ':');
    if (colon && !strchr(colon + 1, ':'))
        *colon = '\0';

    len = strlen(out);
    while (len > 0 && isspace((unsigned char)out[len - 1]))
        out[--len] = '\0';
    while (len > 1 && out[len - 1] == '.')
        out[--len] = '\0';
}

static int resolve_host_range(const char *in, uint32_t *first, uint32_t *last)
{
    char buf[256];
    struct addrinfo hints, *res = NULL;
    size_t len;

    while (isspace((unsigned char)*in))
        in++;
    len = strlen(in);
    while (len && isspace((unsigned char)in[len - 1]))
        len--;
    if (len == 0 || len >= sizeof buf)
        return 0;
    memcpy(buf, in, len);
    buf[len] = '\0';
    if (strpbrk(buf, "/ "))
        return 0;

    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(buf, NULL, &hints, &res) != 0 || !res)
        return 0;
    *first = *last = ntohl(((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr);
    freeaddrinfo(res);
    return 1;
}

static void fmt_ipv4(uint32_t a, char *out, size_t n)
{
    snprintf(out, n, "%u.%u.%u.%u",
             (unsigned)(a >> 24) & 0xFF, (unsigned)(a >> 16) & 0xFF,
             (unsigned)(a >> 8) & 0xFF, (unsigned)a & 0xFF);
}


typedef struct {
    uint32_t      addr;
    volatile LONG up;
    volatile LONG ms;
} Host;

static Host *g_hosts;
static int   g_count;
static int   g_workers;
static int   g_port;
static int   g_interval = 4000;
static int   g_timeout = 1000;
static int   g_only_up;
static char  g_range[64];

static volatile LONG g_running = 1;
static volatile LONG g_dirty = 1;
#ifdef _WIN32
static HANDLE         g_out;
#else
static struct termios g_tty;
#endif


static double now_ms(void)
{
#ifdef _WIN32
    LARGE_INTEGER t, freq;

    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000 / (double)freq.QuadPart;
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
#endif
}

static int probe_tcp(uint32_t addr, int *ms)
{
    struct sockaddr_in sa;
    struct timeval tv;
    double t0, t1;
    fd_set wr, ex;
    SOCKET s;
    int up = 0, err = 0;
    socklen_t elen = sizeof err;

    s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
        return 0;
#ifdef _WIN32
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
#else
    fcntl(s, F_SETFL, O_NONBLOCK);
#endif

    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((u_short)g_port);
    sa.sin_addr.s_addr = htonl(addr);

    t0 = now_ms();
    if (connect(s, (struct sockaddr *)&sa, sizeof sa) == 0) {
        up = 1;
    } else if (CONNECTING) {
        FD_ZERO(&wr);
        FD_SET(s, &wr);
        FD_ZERO(&ex);
        FD_SET(s, &ex);
        tv.tv_sec = g_timeout / 1000;
        tv.tv_usec = (g_timeout % 1000) * 1000;
        if (select((int)s + 1, NULL, &wr, &ex, &tv) > 0 && FD_ISSET(s, &wr) &&
            getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &elen) == 0 && err == 0)
            up = 1;
    }
    t1 = now_ms();

    if (up) {
        /* reset on close so a big range doesn't pile up TIME_WAIT sockets */
        struct linger lg = { 1, 0 };
        setsockopt(s, SOL_SOCKET, SO_LINGER, (const char *)&lg, sizeof lg);
        *ms = (int)(t1 - t0);
    }
    closesocket(s);
    return up;
}

#ifdef _WIN32
static DWORD WINAPI worker(LPVOID arg)
#else
static void *worker(void *arg)
#endif
{
    int id = (int)(intptr_t)arg;

    while (g_running) {
        double start = now_ms();
        int i;

        for (i = id; i < g_count && g_running; i += g_workers) {
            Host *h = &g_hosts[i];
            int ms = 0;
            int up = probe_tcp(h->addr, &ms);

            if (h->up != up || h->ms != ms) {
                InterlockedExchange(&h->ms, ms);
                InterlockedExchange(&h->up, up);
                InterlockedExchange(&g_dirty, 1);
            }
        }

        while (g_running && now_ms() - start < g_interval)
            Sleep(50);
    }

    return 0;
}

static int start_worker(int id)
{
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, worker, (LPVOID)(INT_PTR)id, 0, NULL);

    if (!t)
        return 0;
    CloseHandle(t);
#else
    pthread_t t;

    if (pthread_create(&t, NULL, worker, (void *)(intptr_t)id) != 0)
        return 0;
    pthread_detach(t);
#endif
    return 1;
}


typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} Buf;

static void bput(Buf *b, const char *s, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 16384;
        char *p;
        while (cap < b->len + n + 1)
            cap *= 2;
        p = realloc(b->data, cap);
        if (!p)
            return;
        b->data = p;
        b->cap = cap;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void bprintf(Buf *b, const char *fmt, ...)
{
    char tmp[512];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n > 0)
        bput(b, tmp, n < (int)sizeof tmp ? (size_t)n : sizeof tmp - 1);
}

static void draw_entry(Buf *f, const Host *h)
{
    char ip[16], ms[16];
    LONG up = h->up, t = h->ms;

    fmt_ipv4(h->addr, ip, sizeof ip);
    if (up) {
        const char *mc = t < 50 ? GREEN : t < 150 ? YELLOW : ORANGE;
        if (t < 1)
            snprintf(ms, sizeof ms, "<1ms");
        else
            snprintf(ms, sizeof ms, "%ldms", (long)t);
        bprintf(f, GREEN "%-9s" RESET " %-15s %s%6s" RESET "  ",
                "[OPEN]", ip, mc, ms);
    } else {
        bprintf(f, RED "%-9s" RESET " " GRAY "%-15s %6s" RESET "  ",
                "[CLOSED]", ip, "----");
    }
}

static void window_size(int *cols, int *rows)
{
    *cols = 80;
    *rows = 25;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (GetConsoleScreenBufferInfo(g_out, &csbi)) {
        *cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        *rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
    }
#else
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col && ws.ws_row) {
        *cols = ws.ws_col;
        *rows = ws.ws_row;
    }
#endif
}

static int count_up(void)
{
    int i, up = 0;
    for (i = 0; i < g_count; i++)
        up += g_hosts[i].up != 0;
    return up;
}

static void render(double started)
{
    static Buf f;
    static int *vis;
    int cols, rows, per_row, avail, shown, grid_rows, nvis = 0, up = 0, r, c, i;
    unsigned secs = (unsigned)((now_ms() - started) / 1000);

    if (!vis) {
        vis = malloc((size_t)g_count * sizeof *vis);
        if (!vis)
            return;
    }
    for (i = 0; i < g_count; i++) {
        int is_up = g_hosts[i].up != 0;
        up += is_up;
        if (!g_only_up || is_up)
            vis[nvis++] = i;
    }

    window_size(&cols, &rows);
    f.len = 0;
    bput(&f, "\x1b[H", 3);

    bprintf(&f, "  " CYAN "[*] Rhino's TCP Monitor v" TCIDR_VERSION " [*]" RESET "\x1b[K\r\n");
    bprintf(&f, "  " YELLOW "%s" RESET GRAY "  |  %d hosts  |  TCP port %d  |  every %ds  |  ESC to quit" RESET "\x1b[K\r\n",
            g_range, g_count, g_port, g_interval / 1000);
    bprintf(&f, "  " GREEN "%s: %d" RESET "   " RED "%s: %d" RESET "   " GRAY "%02u:%02u:%02u" RESET "\x1b[K\r\n",
            "Open", up, "Closed", g_count - up,
            secs / 3600, (secs / 60) % 60, secs % 60);
    bput(&f, "\x1b[K\r\n", 5);

    per_row = (cols - 2) / ENTRY_W;
    if (per_row < 1)
        per_row = 1;
    avail = rows - HEADER_LINES - 1;
    if (avail < 0)
        avail = 0;
    shown = nvis < avail * per_row ? nvis : avail * per_row;
    grid_rows = (shown + per_row - 1) / per_row;

    for (r = 0; r < grid_rows; r++) {
        bput(&f, "  ", 2);
        for (c = 0; c < per_row; c++) {
            int k = c * grid_rows + r;
            if (k >= shown)
                break;
            draw_entry(&f, &g_hosts[vis[k]]);
        }
        bput(&f, "\x1b[K\r\n", 5);
    }

    if (shown < nvis)
        bprintf(&f, "  " GRAY "+%d more - make the window bigger%s" RESET,
                nvis - shown, g_only_up ? "" : " or run with -a");
    else if (nvis == 0 && g_only_up)
        bprintf(&f, "  " GRAY "nothing up yet" RESET);
    bput(&f, "\x1b[K\x1b[J", 6);

#ifdef _WIN32
    DWORD written;
    WriteConsoleA(g_out, f.data, (DWORD)f.len, &written, NULL);
#else
    fwrite(f.data, 1, f.len, stdout);
    fflush(stdout);
#endif
}


#ifdef _WIN32
static BOOL WINAPI on_ctrl(DWORD type)
{
    (void)type;
    InterlockedExchange(&g_running, 0);
    return TRUE;
}
#else
static void on_signal(int sig)
{
    (void)sig;
    g_running = 0;
}
#endif

static int console_init(void)
{
#ifdef _WIN32
    DWORD mode = 0;

    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!GetConsoleMode(g_out, &mode) ||
        !SetConsoleMode(g_out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING))
        return 0;
    SetConsoleTitleA("Rhino is a God");
#else
    if (!isatty(STDOUT_FILENO))
        return 0;
    printf("\x1b]0;Rhino is a God\x07");
#endif
    return 1;
}

static void open_screen(void)
{
#ifdef _WIN32
    SetConsoleCtrlHandler(on_ctrl, TRUE);
#else
    struct termios raw;

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    tcgetattr(STDIN_FILENO, &g_tty);
    raw = g_tty;
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_cc[VSUSP] = _POSIX_VDISABLE;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
#endif
    printf("\x1b[?1049h\x1b[?25l\x1b[?7l\x1b[2J");
    fflush(stdout);
}

static void close_screen(void)
{
    printf("\x1b[?7h\x1b[?25h\x1b[?1049l");
#ifndef _WIN32
    fflush(stdout);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_tty);
#endif
}

static int quit_pressed(void)
{
#ifdef _WIN32
    int ch;

    if (!_kbhit())
        return 0;
    ch = _getch();
    if (ch == 0 || ch == 0xE0)
        _getch();
    return ch == 27 || ch == 'q' || ch == 'Q';
#else
    struct pollfd pfd = { STDIN_FILENO, POLLIN, 0 };
    char buf[32];
    int n;

    if (poll(&pfd, 1, 0) <= 0)
        return 0;
    n = (int)read(STDIN_FILENO, buf, sizeof buf);
    /* arrow keys start with ESC too but come with more bytes */
    return n > 0 && (buf[0] == 'q' || buf[0] == 'Q' || (buf[0] == 27 && n == 1));
#endif
}

static void flashing_banner(void)
{
    static const char *cycle[] = { RED, GREEN, BLUE, YELLOW, CYAN };
    int i;

    printf("\n");
    for (i = 0; i < 5; i++) {
        printf("\r  %s[*] Rhino's TCP Monitor v" TCIDR_VERSION " [*]" RESET, cycle[i]);
        fflush(stdout);
        Sleep(200);
    }
    printf("\r  " CYAN "[*] Rhino's TCP Monitor v" TCIDR_VERSION " [*]" RESET "\n");
    printf("  " GRAY "tcidr v" TCIDR_VERSION " - Copyright (c) 2026 " TCIDR_AUTHOR RESET "\n\n");
    fflush(stdout);
}

static void usage(void)
{
    printf("  usage: tcidr [range] [port] [-i seconds] [-t ms] [-a]\n\n"
           "    range       192.168.1.0/24, 10.0.0.1-10.0.0.50, 10.0.0.1-50 or one IP\n"
           "    port        TCP port to scan (1-65535); -p <port> also works\n"
           "    -i <sec>    seconds between checks of each host (default 4)\n"
           "    -t <ms>     timeout per check in ms (default 1000)\n"
           "    -a          only show hosts that are up\n\n"
           "  With no range and port it asks for them. ESC or q quits.\n\n");
}

static int prompt(const char *label, char *out, size_t n)
{
    printf("  " CYAN "%s" RESET, label);
    fflush(stdout);
    if (!fgets(out, (int)n, stdin))
        return 0;
    out[strcspn(out, "\r\n")] = '\0';
    return 1;
}

static int fail(const char *msg)
{
    printf("  " RED "[!] %s" RESET "\n\n", msg);
    fflush(stdout);
    return 1;
}


#ifdef _WIN32
static void set_console_icon(void)
{
    HWND con = GetConsoleWindow();
    HICON icon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(1));

    if (con && icon) {
        SendMessage(con, WM_SETICON, ICON_BIG, (LPARAM)icon);
        SendMessage(con, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    }
}
#endif

int main(int argc, char **argv)
{
    const char *range_arg = NULL;
    char line[128];
    uint32_t first = 0, last = 0;
    uint64_t total;
    unsigned v;
    int i, port_given = 0, cols, rows, last_cols = 0, last_rows = 0, up;
    double started, last_draw = 0;
    unsigned secs;
#ifdef _WIN32
    set_console_icon();
#endif
#ifdef _WIN32
    WSADATA wsa;

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return 1;
    }
#endif

    if (!console_init()) {
#ifdef _WIN32
        fprintf(stderr, "tcidr needs a Windows 10 or newer console\n");
#else
        fprintf(stderr, "tcidr needs a terminal\n");
#endif
        return 1;
    }

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (!strcmp(a, "-h") || !strcmp(a, "--help") || !strcmp(a, "/?")) {
            flashing_banner();
            usage();
            return 0;
        } else if (!strcmp(a, "-a")) {
            g_only_up = 1;
        } else if (!strcmp(a, "-p") || !strcmp(a, "-i") || !strcmp(a, "-t")) {
            if (i + 1 >= argc)
                return fail("missing value after option (try -h)");
            if (a[1] == 'p') {
                if (!parse_uint(argv[++i], 1, 65535, &v))
                    return fail("port must be 1-65535");
                g_port = (int)v;
                port_given = 1;
            } else if (a[1] == 'i') {
                if (!parse_uint(argv[++i], 1, 3600, &v))
                    return fail("interval must be 1-3600 seconds");
                g_interval = (int)v * 1000;
            } else {
                if (!parse_uint(argv[++i], 100, 10000, &v))
                    return fail("timeout must be 100-10000 ms");
                g_timeout = (int)v;
            }
        } else if (a[0] == '-') {
            printf("  " RED "[!] unknown option %s (try -h)" RESET "\n", a);
            return 1;
        } else if (!range_arg) {
            range_arg = a;
        } else if (!port_given) {
            if (!parse_uint(a, 1, 65535, &v))
                return fail("port must be 1-65535");
            g_port = (int)v;
            port_given = 1;
        } else {
            return fail("too many arguments (try -h)");
        }
    }

    flashing_banner();

    if (range_arg) {
        char target[256];
        normalize_target(range_arg, target, sizeof target);
        if (!parse_range(target, &first, &last) &&
            !resolve_host_range(target, &first, &last))
            return fail("couldn't read that range (try -h)");
        snprintf(g_range, sizeof g_range, "%s", target);
        if (!port_given)
            return fail("tcidr needs a port: tcidr <range> <port>");
    } else {
        printf("  " GRAY "Example: 192.168.1.0/24, 10.0.0.1-50 or 8.8.8.8" RESET "\n\n");
        for (;;) {
            if (!prompt("Network Range: ", line, sizeof line))
                return 1;
            char target[256];
            normalize_target(line, target, sizeof target);
            if (parse_range(target, &first, &last) ||
                resolve_host_range(target, &first, &last)) {
                snprintf(line, sizeof line, "%s", target);
                break;
            }
            printf("  " RED "[!] Invalid range" RESET "\n");
        }
        snprintf(g_range, sizeof g_range, "%s", line);

        if (!port_given) {
            for (;;) {
                if (!prompt("Target Port: ", line, sizeof line))
                    return 1;
                if (parse_uint(line, 1, 65535, &v)) {
                    g_port = (int)v;
                    break;
                }
                printf("  " RED "[!] Port must be 1-65535" RESET "\n");
            }
        }
    }

    total = (uint64_t)last - first + 1;
    if (total > MAX_HOSTS) {
        printf("  " RED "[!] That's %lu hosts. The limit is %d (a /20)." RESET "\n\n",
               (unsigned long)total, MAX_HOSTS);
        return 1;
    }

    g_count = (int)total;
    g_hosts = calloc((size_t)g_count, sizeof *g_hosts);
    if (!g_hosts)
        return fail("out of memory");
    for (i = 0; i < g_count; i++)
        g_hosts[i].addr = first + (uint32_t)i;

    g_workers = g_count < MAX_WORKERS ? g_count : MAX_WORKERS;
    for (i = 0; i < g_workers; i++) {
        if (!start_worker(i)) {
            g_workers = i;
            break;
        }
    }
    if (g_workers == 0)
        return fail("couldn't start worker threads");

    open_screen();

    started = now_ms();
    while (g_running) {
        double now;

        if (quit_pressed())
            break;

        window_size(&cols, &rows);
        now = now_ms();
        if (InterlockedExchange(&g_dirty, 0) || now - last_draw >= 1000 ||
            cols != last_cols || rows != last_rows) {
            render(started);
            last_draw = now;
            last_cols = cols;
            last_rows = rows;
        }
        Sleep(50);
    }
    InterlockedExchange(&g_running, 0);

    close_screen();
    secs = (unsigned)((now_ms() - started) / 1000);
    up = count_up();
    printf("  " GRAY "Stopped after %02u:%02u:%02u - " RESET
           GREEN "%d %s" RESET GRAY ", " RESET RED "%d %s" RESET "\n\n",
           secs / 3600, (secs / 60) % 60, secs % 60,
           up, "open", g_count - up, "closed");
    fflush(stdout);

#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
