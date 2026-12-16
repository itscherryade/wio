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

static bool write_all(HANDLE h, const char *buf, DWORD n);
#include "bridge.h"
#include "settings.h"

static void usage(void)
{
    puts("TCP defaults to plaintext. Use -T or --tls on both ends for TLS 1.3.\n"
         "wio --service --settings FILE --profile NAME (Windows Service Control Manager)\n"
         "Logging  --log FILE | --no-log\nOutput options  --color | --no-color   --tags | --no-tags\nwio [--settings FILE] [--profile NAME | --server]\nwio [options] [COM12 | tcp://host:port] | wio --list\n"
         "  No target: choose a COM port or TCP connection interactively\n"
         "  -b --baudrate BPS      115200\n"
         "  -d --databits 5..8     8\n"
         "  -s --stopbits 1|2      1\n"
         "  -p --parity none|odd|even|mark|space\n"
         "  -f --flow none|hard|soft\n"
         "  -S --socket inet:PORT | inet6:PORT   share COM on all interfaces\n"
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
        {'T',"tls"}, {'S',"socket"}, {'h',"help"}, {'v',"version"}
    };
    int port = 0;
    bool options = true, serial_settings = false;
    int i = 1;
    while (i < argc) {
        char *arg = argv[i++];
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
                if (!value) value = *next ? next : (i < argc ? argv[i++] : NULL);
                if (!value || !*value) return 0;
                next += strlen(next);
            } else if (value) return 0;
            switch (k) {
            case 'T': use_tls = true; break;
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
            case 'v': puts("wio (TLS 1.3, console protocol v2, upstream 6fb3a64)"); exit(0);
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
static UINT previous_output_cp;

// Read the console as UTF-16 so pasted text survives legacy OEM code pages.
static bool read_keyboard(void)
{
    if (!interactive) return ReadFile(input, keyboard, sizeof keyboard, &length, NULL) != 0;
    static WCHAR pending;
    WCHAR chars[1024];
    for (;;) {
        DWORD used = pending ? 1 : 0, n;
        chars[0] = pending;
        if (!ReadConsoleW(input, chars + used, 1024 - used, &n, NULL)) return false;
        if (!n) { length = 0; return true; }
        n += used;
        pending = 0;
        if (IS_HIGH_SURROGATE(chars[n - 1])) pending = chars[--n];
        if (!n) continue;
        length = (DWORD)WideCharToMultiByte(CP_UTF8, 0, chars, (int)n, keyboard, sizeof keyboard, NULL, NULL);
        return length != 0;
    }
}

static DWORD WINAPI read_input(void *unused)
{
    (void)unused;
    for (;;) {
        if (!read_keyboard()) {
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
    if (previous_output_cp) SetConsoleOutputCP(previous_output_cp);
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

static bool service_mode;
static volatile LONG stop_requested;

static bool stopping_service(void)
{
    return service_mode && InterlockedCompareExchange(&stop_requested, 0, 0);
}

enum result { DONE, RETRY, FAILED };

static enum result session(HANDLE port, struct channel *remote)
{
    bool tcp = remote != NULL;
    bool prefix = false, dtr = true, rts = true;
    char data[8192];
    for (;;) {
        if (stopping_service()) return DONE;
        DWORD received = 0;
        if (tcp || option.socket) status_draw();
        if (tcp) {
            int n = client_read(remote, data);
            if (n < 0) return option.no_reconnect ? DONE : RETRY;
            received = (DWORD)n;
        } else if (!ReadFile(port, data, sizeof data, &received, NULL)) return RETRY;
        if (listener != INVALID_SOCKET && !bridge_io(port, data, (int)received)) return FAILED;
        if (!log_received(data, received)) return FAILED;
        if (service_mode) {
            if (!received) Sleep(5);
            continue;
        }
        if (received && !display_serial(output, data, received)) return FAILED;
        if (WaitForSingleObject(ready, received ? 0 : 10) != WAIT_OBJECT_0) continue;
        if (!length) {
            // A bridge can run with stdin redirected from an empty file.
            if (listener != INVALID_SOCKET && !interactive && !input_error) continue;
            if (input_error) { SetLastError(input_error); return FAILED; }
            if (tcp) {
                if (use_tls) mbedtls_ssl_close_notify(&remote->ssl);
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
                    fprintf(stderr, "\r\nTCP: Ctrl-T then q quit, u users, e echo, Ctrl-T literal\r\n");
                    continue;
                }
                switch (c) {
                case 'u': if (tcp || option.socket) list_sessions(); continue;
                case 'q': return DONE;
                case '?':
                    fprintf(stderr, "\r\nCtrl-T then q quit, u users, e echo, b break, d DTR, r RTS, m modem status, Ctrl-T literal\r\n");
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
    if (!service_mode) {
        input = GetStdHandle(STD_INPUT_HANDLE);
        output = GetStdHandle(STD_OUTPUT_HANDLE);
        interactive = GetConsoleMode(input, &saved_mode) != 0;
        ready = CreateEvent(NULL, FALSE, FALSE, NULL);
        consumed = CreateEvent(NULL, FALSE, FALSE, NULL);
        if (!ready || !consumed) return 1;
    }
    bool started = service_mode, waiting = false;
    for (;;) {
        if (stopping_service()) return 0;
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
                    fprintf(stderr, "Handshake failed. Check --tls on both ends. Check the shared key and wio versions.\n");
                    close_channel(remote);
                    return 1;
                }
                fprintf(stderr, "%s connected to %s:%s\n", use_tls ? "TLS 1.3" : "Plaintext", hostname, service);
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
                fprintf(stderr, "Listening on %s (%s)\n", option.socket, use_tls ? "TLS 1.3" : "plaintext");
            }
            if (!started) {
                if (interactive) {
                    atexit(restore_console);
                    DWORD output_mode;
                    if (GetConsoleMode(output, &output_mode)) {
                        previous_output_cp = GetConsoleOutputCP();
                        if (!SetConsoleOutputCP(CP_UTF8)) return 1;
                    }
                    if (!SetConsoleMode(input, ENABLE_VIRTUAL_TERMINAL_INPUT)) return 1;
                }
                HANDLE thread = CreateThread(NULL, 0, read_input, NULL, 0, NULL);
                if (!thread) return 1;
                CloseHandle(thread);
                started = true;
            }
            if (!tcp)
                fprintf(stderr, "Connected to COM%d at %d baud\n", n, option.baudrate);
            if (!service_mode && (tcp || option.socket)) status_begin();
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

static HANDLE start_worker(HANDLE job, const char *exe, char *command)
{
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION process = {0};
    si.cb = sizeof si;
    if (!CreateProcessA(exe, command, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                        NULL, NULL, &si, &process)) return NULL;
    bool ok = AssignProcessToJobObject(job, process.hProcess) && ResumeThread(process.hThread) != (DWORD)-1;
    CloseHandle(process.hThread);
    if (ok) return process.hProcess;
    TerminateProcess(process.hProcess, 1);
    CloseHandle(process.hProcess);
    return NULL;
}

static int run_server(void)
{
    char exe[MAX_PATH];
    DWORD len = GetModuleFileNameA(NULL, exe, sizeof exe);
    const char *name = server_group->name;
    if (!len || len >= sizeof exe || !name || strchr(server_settings, '"') ||
        strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != strlen(name) ||
        strlen(name) > 40) return 2;
    HANDLE job = CreateJobObjectA(NULL, NULL);
    if (!job) return 1;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    HANDLE workers[32] = {0};
    DWORD started = 0;
    int result = 1;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits))
        goto cleanup;
    for (int i = 0; i < server_group->group_size; i++) {
        struct profile *item = server_group + i;
        int port = port_number(item->value[CFG_TARGET]);
        if (!port) { result = 2; goto cleanup; }
        for (int j = 0; j < i; j++)
            if (port_number(server_group[j].value[CFG_TARGET]) == port) { result = 2; goto cleanup; }
    }
    for (int i = 0; i < server_group->group_size; i++) {
        struct profile *item = server_group + i;
        fprintf(stderr, "%s -> %s\n", item->value[CFG_TARGET], item->value[CFG_LISTEN]);
        char command[4608];
        snprintf(command, sizeof command, "\"%s\" --worker %d --settings \"%s\" --profile %s%s",
                 exe, i, server_settings, name, log_override ? " --no-log" : "");
        HANDLE child = start_worker(job, exe, command);
        if (!child) goto cleanup;
        workers[started++] = child;
    }
    while (!stopping_service()) {
        DWORD index = WaitForMultipleObjects(started, workers, FALSE, 250);
        if (index == WAIT_TIMEOUT) continue;
        if (index < started) {
            DWORD code;
            if (GetExitCodeProcess(workers[index], &code) && code == 2) result = 2;
            fprintf(stderr, "Bridge for %s exited\n", server_group[index].value[CFG_TARGET]);
        }
        goto cleanup;
    }
    result = 0;
cleanup:
    CloseHandle(job);
    for (DWORD i = 0; i < started; i++) {
        if (workers[i]) CloseHandle(workers[i]);
    }
    return result;
}

static int run_app(int argc, char **argv)
{
    if (!output_args(&argc, argv) || !load_settings(&argc, &argv)) {
        fputs("Invalid output options or settings.json profile. Check --settings FILE and --profile NAME.\n", stderr);
        return 2;
    }
    if (server_group) {
        // Create the shared default key once before any workers can race to open it.
        for (int i = 0; i < server_group->group_size; i++) {
            char **v = server_group[i].value;
            if (!v[CFG_KEY_FILE] && v[CFG_TLS] && !strcmp(v[CFG_TLS], "true")) {
                unsigned char key[KEY_BYTES];
                bool ok = load_key(true, key);
                SecureZeroMemory(key, sizeof key);
                if (!ok) { fputs("Cannot prepare server TLS key\n", stderr); return 2; }
                break;
            }
        }
        return run_server();
    }
    int n = parse_args(argc, argv);
    if (service_mode && (n <= 0 || !option.socket)) return 2;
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
    if (network && !use_tls) fputs("WARNING: plaintext TCP, no authentication. Use --tls on both ends.\n", stderr);
    if (network && use_tls) {
        unsigned char key[KEY_BYTES];
        bool ok = load_key(option.socket != NULL, key) && init_tls(key);
        SecureZeroMemory(key, sizeof key);
        if (!ok) {
            fprintf(stderr, "TLS setup failed. Check WIO_KEY_FILE or %%USERPROFILE%%\\.ssh\\wio\\bridge.key (32 binary bytes).\n");
            WSACleanup();
            return 1;
        }
    }
    atexit(status_end);
    int status = 2;
    if (open_log()) {
        status = run(n);
        if (log_path) CloseHandle(log_handle);
    } else fputs("Cannot open session log\n", stderr);
    if (network && use_tls) free_tls();
    if (network) WSACleanup();
    return status;
}

static SERVICE_STATUS_HANDLE service_handle;
static int saved_argc;
static char **saved_argv;

static void report_state(DWORD state, DWORD error)
{
    SERVICE_STATUS status = {0};
    status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    status.dwCurrentState = state;
    status.dwWin32ExitCode = error;
    if (state == SERVICE_RUNNING)
        status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    if (state == SERVICE_STOP_PENDING) {
        status.dwCheckPoint = 1;
        status.dwWaitHint = 10000;
    }
    SetServiceStatus(service_handle, &status);
}

static void WINAPI service_control(DWORD code)
{
    if (code == SERVICE_CONTROL_STOP || code == SERVICE_CONTROL_SHUTDOWN) {
        report_state(SERVICE_STOP_PENDING, NO_ERROR);
        InterlockedExchange(&stop_requested, 1);
    }
}

static void WINAPI service_start(DWORD count, LPWSTR *args)
{
    if (!count) return;
    service_handle = RegisterServiceCtrlHandlerW(args[0], service_control);
    if (!service_handle) return;
    service_mode = true;
    report_state(SERVICE_RUNNING, NO_ERROR);
    int result = run_app(saved_argc, saved_argv);
    report_state(SERVICE_STOPPED, result == 2 ? ERROR_INVALID_DATA :
                 result ? ERROR_GEN_FAILURE : NO_ERROR);
}

int main(int argc, char **argv)
{
    if ((argc == 7 || (argc == 8 && !strcmp(argv[7], "--no-log"))) && !strcmp(argv[1], "--worker") && !strcmp(argv[3], "--settings") &&
        !strcmp(argv[5], "--profile")) {
        if (!*argv[2] || strlen(argv[2]) > 2 || strspn(argv[2], "0123456789") != strlen(argv[2])) return 2;
        worker_index = atoi(argv[2]);
        service_mode = true;
        return run_app(argc - 2, argv + 2);
    }
    if (argc < 2 || strcmp(argv[1], "--service")) return run_app(argc, argv);
    if (argc != 6 || strcmp(argv[2], "--settings") || strcmp(argv[4], "--profile") ||
        strlen(argv[3]) < 3 || argv[3][1] != ':' ||
        (argv[3][2] != '\\' && argv[3][2] != '/')) return 2;
    saved_argc = argc - 1;
    saved_argv = argv + 1;
    SERVICE_TABLE_ENTRYW table[] = {{L"", service_start}, {NULL, NULL}};
    return StartServiceCtrlDispatcherW(table) ? 0 : 1;
}
