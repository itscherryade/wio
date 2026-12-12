// SPDX-License-Identifier: GPL-2.0-or-later
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#undef PARITY_NONE
#undef PARITY_ODD
#undef PARITY_EVEN
#undef PARITY_MARK
#undef PARITY_SPACE
#include "options.h"
#include "transport.h"

static char hostname[256], service[6];

static bool set_service(const char *s)
{
    size_t n = strlen(s);
    if (!n || n >= sizeof service || strspn(s, "0123456789") != n) return false;
    int port = atoi(s);
    if (port < 1 || port > 65535) return false;
    memcpy(service, s, n + 1);
    return true;
}

static bool endpoint(const char *host)
{
    const char *colon = strrchr(host, ':');
    if (!colon) return false;
    const char *end = colon;
    if (*host == '[') {
        if (colon[-1] != ']') return false;
        host++;
        end--;
    } else if (strchr(host, ':') != colon) return false;
    if (end <= host || (size_t)(end - host) >= sizeof hostname) return false;
    memcpy(hostname, host, end - host);
    hostname[end - host] = 0;
    return set_service(colon + 1);
}

static SOCKET dial(void)
{
    struct addrinfo hints = {0}, *addresses;
    hints.ai_socktype = SOCK_STREAM;
    int err = getaddrinfo(hostname, service, &hints, &addresses);
    if (err) { WSASetLastError(err); return INVALID_SOCKET; }
    SOCKET sock = INVALID_SOCKET;
    for (struct addrinfo *a = addresses; a; a = a->ai_next) {
        sock = socket(a->ai_family, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) { err = WSAGetLastError(); continue; }
        DWORD timeout = 3000;
        if (!setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (char *)&timeout, sizeof timeout) &&
            !connect(sock, a->ai_addr, (int)a->ai_addrlen)) break;
        err = WSAGetLastError();
        closesocket(sock);
        sock = INVALID_SOCKET;
    }
    freeaddrinfo(addresses);
    if (sock == INVALID_SOCKET) WSASetLastError(err);
    return sock;
}

#define MAX_PEERS 8
#include "status.h"
static bool membership_changed;
static ULONGLONG host_notify_after;
static SOCKET listener = INVALID_SOCKET;
static struct channel *peers[MAX_PEERS];
static int peer_count;
static int family;
static char bind_address[INET6_ADDRSTRLEN];

static bool bridge_address(const char *spec)
{
    if (!strncmp(spec, "inet:", 5)) family = AF_INET;
    else if (!strncmp(spec, "inet6:", 6)) family = AF_INET6;
    else return false;
    spec += family == AF_INET ? 5 : 6;
    if (set_service(spec)) {
        strcpy(bind_address, family == AF_INET ? "0.0.0.0" : "::");
        return true;
    }
    if (!endpoint(spec) || strlen(hostname) >= sizeof bind_address) return false;
    strcpy(bind_address, hostname);
    struct in6_addr address;
    return inet_pton(family, bind_address, &address) == 1;
}

static bool start_bridge(void)
{
    struct addrinfo hints = {0}, *addr;
    hints.ai_family = family;
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
    hints.ai_socktype = SOCK_STREAM;
    int err = getaddrinfo(bind_address, service, &hints, &addr);
    if (err) { WSASetLastError(err); return false; }
    listener = socket(family, SOCK_STREAM, IPPROTO_TCP);
    BOOL exclusive = TRUE;
    u_long nonblocking = 1;
    bool ok = listener != INVALID_SOCKET &&
        !setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&exclusive, sizeof exclusive) &&
        !bind(listener, addr->ai_addr, (int)addr->ai_addrlen) &&
        !listen(listener, MAX_PEERS) && !ioctlsocket(listener, FIONBIO, &nonblocking);
    err = WSAGetLastError();
    freeaddrinfo(addr);
    if (!ok) {
        if (listener != INVALID_SOCKET) closesocket(listener);
        listener = INVALID_SOCKET;
        WSASetLastError(err);
    }
    return ok;
}

static void drop_peer(int i)
{
    if (peers[i]->authenticated) membership_changed = true;
    close_channel(peers[i]);
    peers[i] = peers[--peer_count];
}

static void stop_bridge(void)
{
    host_notify_after = 0;
    while (peer_count) drop_peer(0);
    membership_changed = false;
    closesocket(listener);
    listener = INVALID_SOCKET;
}

static void usage(void)
{
    puts("TCP requires TLS 1.3 and a shared key (WIO_KEY_FILE or local default).\n"
         "wio [options] [COM12 | tcp://host:port] | wio --list\n"
         "  No target: choose a COM port or TCP connection interactively\n"
         "  -b --baudrate BPS      115200\n"
         "  -d --databits 5..8     8\n"
         "  -s --stopbits 1|2      1\n"
         "  -p --parity none|odd|even|mark|space\n"
         "  -f --flow none|hard|soft\n"
         "  -S --socket inet:PORT | inet6:PORT   share COM on all interfaces (raw, unauthenticated)\n"
         "              inet:127.0.0.1:PORT     restrict to local clients\n"
         "  -n --no-reconnect     exit on disconnect\n"
         "  -e --local-echo       echo keyboard input\n"
         "  -l --list             list Windows ports\n"
         "  -v --version          show version\n"
         "  -h --help             show help\n"
         "Ctrl-T then ? for commands, Ctrl-T then q to quit.");
}

static int port_number(const char *s)
{
    if (!strncmp(s, "\\\\.\\", 4) || !strncmp(s, "\\\\?\\", 4)) s += 4;
    if (_strnicmp(s, "COM", 3) || s[3] < '1' || s[3] > '9') return 0;
    char *end;
    unsigned long n = strtoul(s + 3, &end, 10);
    return n <= INT_MAX && (!*end || !strcmp(end, ":")) ? (int)n : 0;
}

static int compare_ports(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

static int enumerate_ports(int **result)
{
    DWORD size = 16384;
    char *names;
    for (;;) {
        names = malloc(size);
        if (!names) return -1;
        if (QueryDosDeviceA(NULL, names, size)) break;
        DWORD error = GetLastError();
        free(names);
        if (error != ERROR_INSUFFICIENT_BUFFER || size >= 16777216) {
            fprintf(stderr, "QueryDosDevice failed (%lu)\n", error);
            return -1;
        }
        size *= 2;
    }
    // The shortest matching device name is "COM1" plus a terminator.
    int *ports = malloc((size / 5 + 1) * sizeof(int));
    if (!ports) { free(names); return -1; }
    size_t count = 0;
    for (char *s = names; *s; s += strlen(s) + 1) {
        int n = port_number(s);
        if (n) ports[count++] = n;
    }
    qsort(ports, count, sizeof(int), compare_ports);
    free(names);
    *result = ports;
    return (int)count;
}

static int list_ports(void)
{
    int *ports;
    int count = enumerate_ports(&ports);
    if (count < 0) return 1;
    for (int i = 0; i < count; i++) printf("COM%d\n", ports[i]);
    free(ports);
    return 0;
}

enum target { TCP_CLIENT = -1, PICK_ANY = -2, PICK_SERIAL = -3, CANCEL = -4, REFRESH = -5 };
enum menu_key { UP = 256, DOWN, HOME_KEY, END_KEY };

static int consume_key(KEY_EVENT_RECORD *key)
{
    key->wRepeatCount--;
    switch (key->wVirtualKeyCode) {
    case VK_UP: return UP;
    case VK_DOWN: return DOWN;
    case VK_HOME: return HOME_KEY;
    case VK_END: return END_KEY;
    default: return (unsigned char)key->uChar.AsciiChar;
    }
}

static int menu_key(void)
{
    // Windows may combine repeated keystrokes (e.g. the zeros in 5000).
    static KEY_EVENT_RECORD key;
    while (!key.wRepeatCount) {
        INPUT_RECORD event;
        DWORD read;
        if (!ReadConsoleInputA(GetStdHandle(STD_INPUT_HANDLE), &event, 1, &read) || !read)
            return EOF;
        if (event.EventType == KEY_EVENT && event.Event.KeyEvent.bKeyDown)
            key = event.Event.KeyEvent;
    }
    return consume_key(&key);
}

// Read a single field without leaving a newline in the serial input stream.
static bool prompt_endpoint(bool bridge, int (*read_key)(void))
{
    static char address[32];
    char entry[272];
    for (;;) {
        fprintf(stderr, "%s", bridge ? "Local TCP port [5000]: " : "TCP host:port: ");
        size_t n = 0;
        bool overflow = false;
        for (;;) {
            int key = read_key();
            if (key == 27 || key == 3 || key == EOF) {
                fputc('\n', stderr);
                return false;
            }
            if (key == '\r') break;
            if (key == '\b' && n) {
                n--;
                fputs("\b \b", stderr);
            } else if (key >= 32 && key <= 126) {
                if (n == sizeof entry - 1) { overflow = true; continue; }
                entry[n++] = (char)key;
                fputc(key, stderr);
            }
        }
        fputc('\n', stderr);
        if (overflow) {
            fputs("Address too long. Try again.\n", stderr);
            continue;
        }
        entry[n] = 0;
        if (bridge) {
            if (set_service(n ? entry : "5000")) {
                snprintf(address, sizeof address, "inet:127.0.0.1:%s", service);
                option.socket = address;
                return true;
            }
            fputs("Use a port from 1 to 65535.\n", stderr);
        } else {
            const char *host = !_strnicmp(entry, "tcp://", 6) ? entry + 6 : entry;
            if (!strpbrk(host, " /\\") && endpoint(host)) return true;
            fputs("Use host:port or [IPv6]:port.\n", stderr);
        }
    }
}

static int pick_from(const int *ports, int count, bool allow_client, int (*read_key)(void))
{
    // Direct connections first, then the TCP client and loopback bridges.
    int bridge_start = count + (allow_client ? 1 : 0);
    int total = bridge_start + (option.socket ? 0 : count);
    int selected = 0;
    for (;;) {
        int first = min(max(selected - 4, 0), max(total - 9, 0));
        int end = min(first + 9, total);
        fprintf(stderr, "wio  |  %s\n", count ? "Select a connection" : "No COM ports detected");
        for (int i = first; i < end; i++) {
            fputs(i == selected ? "\x1b[7m > " : "   ", stderr);
            if (i < count)
                fprintf(stderr, "COM%d  %s", ports[i], option.socket ? "TCP bridge" : "Serial");
            else if (i < bridge_start)
                fputs("Connect to TCP host", stderr);
            else
                fprintf(stderr, "Share COM%d over TCP (localhost)", ports[i - bridge_start]);
            fputs(i == selected ? "\x1b[0m\n" : "\n", stderr);
        }
        fputs("Up/Down  Enter select  R refresh  Esc quit\n", stderr);
        int key = read_key();
        if (key == 27 || key == 3 || key == EOF) return CANCEL;
        if (key == 'r' || key == 'R') return REFRESH;
        if (key == '\r' && total) {
            if (selected < count) return ports[selected];
            bool bridge = selected >= bridge_start;
            if (prompt_endpoint(bridge, read_key))
                return bridge ? ports[selected - bridge_start] : TCP_CLIENT;
            continue;
        }
        if (total) {
            if (key == UP) selected = (selected + total - 1) % total;
            if (key == DOWN) selected = (selected + 1) % total;
            if (key == HOME_KEY) selected = 0;
            if (key == END_KEY) selected = total - 1;
        }
        fprintf(stderr, "\x1b[%dA\r\x1b[J", end - first + 2);
    }
}

static int pick_target(bool allow_client)
{
    HANDLE display = GetStdHandle(STD_ERROR_HANDLE);
    DWORD mode, input_mode;
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &input_mode) ||
        !GetConsoleMode(display, &mode) ||
        !SetConsoleMode(display, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING))
        return 0;

    int choice;
    do {
        int *ports;
        int count = enumerate_ports(&ports);
        if (count < 0) { choice = 0; break; }
        choice = pick_from(ports, count, allow_client, menu_key);
        free(ports);
    } while (choice == REFRESH);
    SetConsoleMode(display, mode);
    return choice;
}

static int parse_args(int argc, char **argv)
{
    static const struct { char key; const char *name; } keys[] = {
        {'b',"baudrate"}, {'d',"databits"}, {'s',"stopbits"}, {'p',"parity"},
        {'f',"flow"}, {'e',"local-echo"}, {'n',"no-reconnect"}, {'l',"list"},
        {'S',"socket"}, {'h',"help"}, {'v',"version"}
    };
    int port = 0;
    bool options = true, serial_settings = false;
    for (int i = 1; i < argc; i++) {
        char *arg = argv[i];
        if (options && !strcmp(arg, "--")) { options = false; continue; }
        if (!options || *arg != '-') {
            if (port) return 0;
            if (!_strnicmp(arg, "tcp://", 6)) {
                if (!endpoint(arg + 6)) return 0;
                port = TCP_CLIENT;
            } else if (!(port = port_number(arg))) return 0;
            continue;
        }
        char *next = arg + 1;
        if (!*next) return 0;
        while (*next) {
            char k = *next++;
            const char *value = NULL;
            if (k == '-') {
                size_t len = strcspn(next, "=");
                k = 0;
                for (size_t j = 0; j < sizeof(keys)/sizeof(keys[0]); j++)
                    if (strlen(keys[j].name) == len && !strncmp(next, keys[j].name, len))
                        k = keys[j].key;
                if (!k) return 0;
                next += len;
                if (*next) value = ++next;
                next += strlen(next);
            }
            if (strchr("bdspfS", k)) {
                serial_settings = true;
                if (!value) value = *next ? next : (++i < argc ? argv[i] : NULL);
                if (!value || !*value) return 0;
                next += strlen(next);
            } else if (value) return 0;
            switch (k) {
            case 'S':
                if (option.socket) return 0;
                option.socket = (char *)value;
                break;
            case 'b': option_string_to_integer(value, &option.baudrate, "baudrate", 1, INT_MAX); break;
            case 'd': option_string_to_integer(value, &option.databits, "databits", 5, 8); break;
            case 's': option_string_to_integer(value, &option.stopbits, "stopbits", 1, 2); break;
            case 'p': option_parse_parity(value, &option.parity); break;
            case 'f': option_parse_flow(value, &option.flow); break;
            case 'n': option.no_reconnect = true; break;
            case 'e': option.local_echo = true; break;
            case 'l': exit(list_ports());
            case 'h': usage(); exit(0);
            case 'v': puts("wio (TLS 1.3, console protocol v1, upstream 6fb3a64)"); exit(0);
            default: return 0;
            }
        }
    }
    if (!port) return serial_settings ? PICK_SERIAL : PICK_ANY;
    return port < 0 && serial_settings ? 0 : port;
}

static void configure(DCB *d)
{
    static const BYTE parity[] = {NOPARITY, ODDPARITY, EVENPARITY, MARKPARITY, SPACEPARITY};
    d->BaudRate = (DWORD)option.baudrate;
    d->ByteSize = (BYTE)option.databits;
    d->Parity = parity[option.parity];
    d->StopBits = option.stopbits == 2 ? TWOSTOPBITS : ONESTOPBIT;
    d->fBinary = TRUE;
    d->fParity = d->Parity != NOPARITY;
    d->fOutxCtsFlow = option.flow == FLOW_HARD;
    d->fRtsControl = option.flow == FLOW_HARD ? RTS_CONTROL_HANDSHAKE : RTS_CONTROL_ENABLE;
    d->fOutxDsrFlow = d->fDsrSensitivity = FALSE;
    d->fDtrControl = DTR_CONTROL_ENABLE;
    d->fInX = d->fOutX = option.flow == FLOW_SOFT;
    d->XonChar = 17;
    d->XoffChar = 19;
    d->fTXContinueOnXoff = d->fNull = d->fErrorChar = d->fAbortOnError = FALSE;
}

static HANDLE input, output, ready, consumed;
static char keyboard[4096];
static DWORD length, saved_mode, input_error;
static bool interactive;

static DWORD WINAPI read_input(void *unused)
{
    (void)unused;
    for (;;) {
        if (!ReadFile(input, keyboard, sizeof keyboard, &length, NULL)) {
            DWORD error = GetLastError();
            if (error != ERROR_BROKEN_PIPE && error != ERROR_HANDLE_EOF) input_error = error;
            length = 0;
        }
        SetEvent(ready);
        if (!length) return 0;
        WaitForSingleObject(consumed, INFINITE);
    }
}

static void restore_console(void)
{
    if (interactive) SetConsoleMode(input, saved_mode);
}

static bool write_all(HANDLE h, const char *buf, DWORD n)
{
    while (n) {
        DWORD sent;
        if (!WriteFile(h, buf, n, &sent, NULL) || !sent) return false;
        buf += sent;
        n -= sent;
    }
    return true;
}

static void assign_id(struct channel *c)
{
    bool taken[MAX_PEERS + 1] = {0};
    for (int i = 0; i < peer_count; i++) taken[peers[i]->id] = true;
    for (unsigned char id = 1; id <= MAX_PEERS; id++) {
        if (taken[id]) continue;
        c->id = id;
        membership_changed = true;
        return;
    }
}

static void announce_members(void)
{
    while (membership_changed) {
        membership_changed = false;
        unsigned char count = 0;
        for (int i = 0; i < peer_count; i++) if (peers[i]->authenticated) count++;
        for (int i = peer_count - 1; i >= 0; i--) {
            struct channel *c = peers[i];
            unsigned char data[] = {count, c->id};
            if (c->authenticated && !send_frame(c, MEMBERS, data, sizeof data)) drop_peer(i);
        }
        if (!membership_changed) status_count(count, 0);
    }
}

// Coalesce bursts, never include keystrokes and exclude the sender.
static void announce_writer(struct channel *source)
{
    ULONGLONG *next = source ? &source->notify_after : &host_notify_after;
    ULONGLONG now = GetTickCount64();
    if (*next > now) return;
    *next = now + 750;
    unsigned char writer = source ? source->id : 0;
    if (source) status_alert(writer);
    for (int i = 0; i < peer_count; i++) {
        struct channel *c = peers[i];
        if (c != source && c->authenticated && !send_frame(c, ACTIVITY, &writer, 1))
            c->stalled = true; // defer removal until the current iteration finishes
    }
}

static int client_read(struct channel *remote, char *data)
{
    int n = read_frame(remote);
    if (n <= 0) return n;
    unsigned char *payload = remote->frame + 3;
    switch (remote->frame[0]) {
    case SERIAL_BYTES:
        memcpy(data, payload, (size_t)n);
        return n;
    case MEMBERS:
        if (n != 2 || !payload[0] || payload[0] > MAX_PEERS ||
            !payload[1] || payload[1] > MAX_PEERS) return -1;
        status_count(payload[0], payload[1]);
        return 0;
    case ACTIVITY:
        if (n != 1 || payload[0] > MAX_PEERS) return -1;
        status_alert(payload[0]);
        return 0;
    default: return -1;
    }
}

// Keep slow clients from blocking serial reads or other clients.
static bool bridge_io(HANDLE port, const char *data, int size)
{
    SOCKET incoming = accept(listener, NULL, NULL);
    if (incoming != INVALID_SOCKET) {
        if (peer_count == MAX_PEERS) closesocket(incoming);
        else {
            struct channel *c = open_channel(incoming, &server_config);
            if (c) peers[peer_count++] = c;
        }
    } else if (WSAGetLastError() != WSAEWOULDBLOCK) return false;

    for (int i = peer_count - 1; i >= 0; i--) {
        struct channel *c = peers[i];
        if (c->stalled) { drop_peer(i); continue; }
        int state = handshake(c);
        if (!state) continue;
        if (state < 0) { drop_peer(i); continue; }
        if (!c->id) assign_id(c);
        int n = read_frame(c);
        if (n < 0 || (n && c->frame[0] != SERIAL_BYTES)) { drop_peer(i); continue; }
        if (n && !write_all(port, (const char *)c->frame + 3, (DWORD)n)) return false;
        if (n) announce_writer(c);
        if (size && !send_frame(c, SERIAL_BYTES, data, (size_t)size)) drop_peer(i);
    }
    announce_members();
    return true;
}

enum result { DONE, RETRY, FAILED };

static enum result session(HANDLE port, struct channel *remote)
{
    bool tcp = remote != NULL;
    bool prefix = false, dtr = true, rts = true;
    char data[8192];
    for (;;) {
        DWORD received = 0;
        if (tcp || option.socket) status_draw();
        if (tcp) {
            int n = client_read(remote, data);
            if (n < 0) return option.no_reconnect ? DONE : RETRY;
            received = (DWORD)n;
        } else if (!ReadFile(port, data, sizeof data, &received, NULL)) return RETRY;
        if (listener != INVALID_SOCKET && !bridge_io(port, data, (int)received)) return FAILED;
        if (received && !write_all(output, data, received)) return FAILED;
        if (WaitForSingleObject(ready, received ? 0 : 10) != WAIT_OBJECT_0) continue;
        if (!length) {
            // A bridge can run with stdin redirected from an empty file.
            if (listener != INVALID_SOCKET && !interactive && !input_error) continue;
            if (input_error) { SetLastError(input_error); return FAILED; }
            if (tcp) {
                mbedtls_ssl_close_notify(&remote->ssl);
                return DONE;
            }
            if (!interactive && !FlushFileBuffers(port)) return FAILED;
            return DONE;
        }
        DWORD count = 0;
        for (DWORD i = 0; i < length; i++) {
            char c = keyboard[i];
            if (interactive && prefix) {
                prefix = false;
                DWORD status;
                if (tcp && c != 0 && strchr("bmdr?", c)) {
                    fprintf(stderr, "\r\nTCP: Ctrl-T then q quit, e echo, Ctrl-T literal\r\n");
                    continue;
                }
                switch (c) {
                case 'q': return DONE;
                case '?':
                    fprintf(stderr, "\r\nCtrl-T then q quit, e echo, b break, d DTR, r RTS, m modem status, Ctrl-T literal\r\n");
                    continue;
                case 'e': option.local_echo = !option.local_echo; continue;
                case 'b':
                    if (!SetCommBreak(port)) return RETRY;
                    Sleep(250);
                    if (!ClearCommBreak(port)) return RETRY;
                    continue;
                case 'm':
                    if (!GetCommModemStatus(port, &status)) return RETRY;
                    fprintf(stderr, "\r\nCTS=%d DSR=%d DCD=%d RI=%d\r\n",
                        !!(status & MS_CTS_ON), !!(status & MS_DSR_ON),
                        !!(status & MS_RLSD_ON), !!(status & MS_RING_ON));
                    continue;
                case 'd':
                    if (!EscapeCommFunction(port, dtr ? CLRDTR : SETDTR)) return RETRY;
                    dtr = !dtr;
                    continue;
                case 'r':
                    if (option.flow == FLOW_HARD) {
                        fprintf(stderr, "RTS is controlled by hardware flow control\n");
                        continue;
                    }
                    if (!EscapeCommFunction(port, rts ? CLRRTS : SETRTS)) return RETRY;
                    rts = !rts;
                    continue;
                default: if (c != option.prefix_code) continue;
                }
            } else if (interactive && c == option.prefix_code) {
                prefix = true;
                continue;
            }
            keyboard[count++] = c;
        }
        if (count && !(tcp ? send_frame(remote, SERIAL_BYTES, keyboard, count) : write_all(port, keyboard, count))) return FAILED;
        if (count && option.socket) announce_writer(NULL);
        if (option.local_echo && !write_all(output, keyboard, count)) return FAILED;
        SetEvent(consumed);
    }
}

static int run(int n)
{
    char path[32];
    snprintf(path, sizeof path, "\\\\.\\COM%d", n);
    input = GetStdHandle(STD_INPUT_HANDLE);
    output = GetStdHandle(STD_OUTPUT_HANDLE);
    interactive = GetConsoleMode(input, &saved_mode) != 0;
    ready = CreateEvent(NULL, FALSE, FALSE, NULL);
    consumed = CreateEvent(NULL, FALSE, FALSE, NULL);
    if (!ready || !consumed) return 1;
    bool started = false, waiting = false;
    for (;;) {
        bool tcp = n < 0;
        SOCKET sock = tcp ? dial() : INVALID_SOCKET;
        HANDLE port = tcp ? INVALID_HANDLE_VALUE : CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                                  OPEN_EXISTING, 0, NULL);
        if (port != INVALID_HANDLE_VALUE || sock != INVALID_SOCKET) {
            struct channel *remote = NULL;
            if (tcp) {
                remote = open_channel(sock, &client_config);
                if (!remote) return 1;
                int state;
                while (!(state = handshake(remote))) Sleep(5);
                if (state < 0) {
                    fprintf(stderr, "TLS handshake failed. Check the shared key and wio versions.\n");
                    close_channel(remote);
                    return 1;
                }
                fprintf(stderr, "TLS 1.3 connected to %s:%s\n", hostname, service);
            } else {
                DCB d = {0};
                d.DCBlength = sizeof d;
                COMMTIMEOUTS timeouts = {MAXDWORD, 0, 0, 10, 2000};
                bool ok = GetCommState(port, &d) != 0;
                configure(&d);
                if (!ok || !SetCommState(port, &d) || !SetCommTimeouts(port, &timeouts)) {
                    fprintf(stderr, "Cannot configure COM%d (Windows error %lu)\n", n, GetLastError());
                    CloseHandle(port);
                    return 1;
                }
            }
            if (option.socket) {
                if (!start_bridge()) {
                    fprintf(stderr, "Cannot listen on %s (%d)\n", option.socket, WSAGetLastError());
                    CloseHandle(port);
                    return 1;
                }
                fprintf(stderr, "Listening on %s (TLS 1.3, shared key)\n", option.socket);
            }
            if (!started) {
                if (interactive) {
                    atexit(restore_console);
                    if (!SetConsoleMode(input, ENABLE_VIRTUAL_TERMINAL_INPUT)) return 1;
                }
                HANDLE thread = CreateThread(NULL, 0, read_input, NULL, 0, NULL);
                if (!thread) return 1;
                CloseHandle(thread);
                started = true;
            }
            if (!tcp)
                fprintf(stderr, "Connected to COM%d at %d baud\n", n, option.baudrate);
            if (tcp || option.socket) status_begin();
            enum result result = session(port, remote);
            DWORD error = GetLastError();
            status_end();
            if (option.socket) stop_bridge();
            if (tcp) close_channel(remote); else CloseHandle(port);
            if (result == DONE) return 0;
            if (tcp) fprintf(stderr, "TCP disconnected\n");
            else fprintf(stderr, "I/O error on COM%d (%lu)\n", n, error);
            if (result == FAILED || option.no_reconnect) return 1;
            waiting = false;
        } else {
            DWORD error = GetLastError();
            if (!waiting && tcp) fprintf(stderr, "Cannot connect to %s:%s (%lu)\n", hostname, service, error);
            else if (!waiting) fprintf(stderr, "Cannot open COM%d (Windows error %lu)\n", n, error);
            if (option.no_reconnect) return 1;
        }
        if (!waiting) fprintf(stderr, "Waiting to reconnect, Ctrl-C to quit\n");
        waiting = true;
        if (interactive && started) {
            if (WaitForSingleObject(ready, 500) == WAIT_OBJECT_0) {
                if (!length || memchr(keyboard, 3, length)) return 0;
                SetEvent(consumed);
            }
        } else Sleep(500);
    }
}

int main(int argc, char **argv)
{
    int n = parse_args(argc, argv);
    if (n == PICK_ANY || n == PICK_SERIAL) n = pick_target(n == PICK_ANY);
    if (n == CANCEL) return 0;
    if (!n) {
        fprintf(stderr, "Expected one COM port or tcp://host:port and valid options. See wio --help.\n");
        return 2;
    }
    WSADATA wsa;
    bool network = n < 0 || option.socket;
    if (network && WSAStartup(MAKEWORD(2,2), &wsa)) return 1;
    if (option.socket && !bridge_address(option.socket)) {
        fprintf(stderr, "Expected inet:PORT, inet:IPv4:PORT, inet6:PORT or inet6:[IPv6]:PORT\n");
        WSACleanup();
        return 2;
    }
    if (network) {
        unsigned char key[KEY_BYTES];
        bool ok = load_key(option.socket != NULL, key) && init_tls(key);
        SecureZeroMemory(key, sizeof key);
        if (!ok) {
            fprintf(stderr, "TLS setup failed. Check WIO_KEY_FILE or %%LOCALAPPDATA%%\\wio\\bridge.key (32 binary bytes).\n");
            WSACleanup();
            return 1;
        }
    }
    atexit(status_end);
    int status = run(n);
    if (network) free_tls();
    if (network) WSACleanup();
    return status;
}
