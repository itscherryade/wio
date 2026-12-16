// SPDX-License-Identifier: GPL-2.0-or-later
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <glob.h>
#include <limits.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <IOKit/serial/ioss.h>
#endif
#include "options.h"
#include <mbedtls/platform_util.h>

// Adapter for the shared socket and console routines.
typedef int SOCKET, HANDLE;
typedef unsigned DWORD;
typedef uint64_t ULONGLONG;
#define INVALID_SOCKET (-1)
#define closesocket close
#define ioctlsocket ioctl
#define WSAGetLastError() (errno == EINTR ? EWOULDBLOCK : errno)
#define WSASetLastError(e) (errno = (e))
#define WSAEWOULDBLOCK EWOULDBLOCK

static uint64_t GetTickCount64(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static volatile sig_atomic_t stopping;
static void interrupt(int sig) { stopping = sig; }

static bool write_all(int fd, const char *buf, unsigned n)
{
    while (n && !stopping) {
        ssize_t sent = write(fd, buf, n);
        if (sent < 0 && errno == EINTR) continue;
        if (sent < 0 && errno == EAGAIN) {
            struct pollfd out = {fd, POLLOUT, 0};
            if (poll(&out, 1, 1000) > 0) continue;
        }
        if (sent <= 0) return false;
        n -= sent;
        buf += sent;
    }
    return !n;
}

#include "transport.h"
#include "bridge.h"
#include "settings.h"

static bool load_key(bool host, unsigned char *key)
{
    char path[PATH_MAX];
    const char *file = getenv("WIO_KEY_FILE");
    int fd;
    if (file) {
        struct stat info;
        if (*file != '/' || lstat(file, &info) || !S_ISREG(info.st_mode) ||
            info.st_uid != geteuid() || !realpath(file, path)) return false;
        fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    } else {
        const char *home = getenv("HOME");
        struct stat info;
        if (!home || *home != '/' || !realpath(home, path)) return false;
        int parent = open(path, O_DIRECTORY | O_RDONLY | O_NOFOLLOW);
        if (parent < 0) return false;
        if (fstat(parent, &info) || info.st_uid != geteuid() || (info.st_mode & 022)) {
            close(parent);
            return false;
        }
        if (host) mkdirat(parent, ".ssh", 0700);
        int ssh = openat(parent, ".ssh", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        close(parent);
        if (ssh < 0) return false;
        if (fstat(ssh, &info) || info.st_uid != geteuid() || (info.st_mode & 022)) {
            close(ssh);
            return false;
        }
        if (host) mkdirat(ssh, "wio", 0700);
        int dir = openat(ssh, "wio", O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        close(ssh);
        if (dir < 0) return false;
        if (fstat(dir, &info) || info.st_uid != geteuid() || (info.st_mode & 077)) {
            close(dir);
            return false;
        }
        if (host) {
            fd = openat(dir, "bridge.key", O_WRONLY | O_CREAT | O_EXCL, 0600);
            if (fd >= 0) {
                int rng = open("/dev/urandom", O_RDONLY);
                bool ok = rng >= 0 && read(rng, key, KEY_BYTES) == KEY_BYTES &&
                          write(fd, key, KEY_BYTES) == KEY_BYTES;
                if (rng >= 0) close(rng);
                if (close(fd)) ok = false;
                if (!ok) unlinkat(dir, "bridge.key", 0);
                close(dir);
                return ok;
            }
            if (errno != EEXIST) { close(dir); return false; }
        }
        fd = openat(dir, "bridge.key", O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
        close(dir);
    }
    if (fd < 0) return false;
    struct stat st;
    bool ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
              !(st.st_mode & 077) && st.st_size == KEY_BYTES &&
              read(fd, key, KEY_BYTES) == KEY_BYTES;
    close(fd);
    return ok;
}

static speed_t speed(void)
{
    switch (option.baudrate) {
#define RATE(n) case n: return B##n
    RATE(300); RATE(600); RATE(1200); RATE(2400); RATE(4800); RATE(9600);
    RATE(19200); RATE(38400); RATE(57600); RATE(115200); RATE(230400);
#ifdef __linux__
    RATE(460800); RATE(500000); RATE(576000); RATE(921600); RATE(1000000);
    RATE(1152000); RATE(1500000); RATE(2000000); RATE(2500000);
    RATE(3000000); RATE(3500000); RATE(4000000);
#endif
#undef RATE
    default: return 0;
    }
}

static bool configure(int fd, struct termios *saved)
{
    if (tcgetattr(fd, saved)) return false;
    struct termios t = *saved;
    cfmakeraw(&t);
    t.c_iflag &= ~(IXON | IXOFF | IXANY);
    t.c_cflag &= ~(CSIZE | CSTOPB | PARENB | PARODD | CRTSCTS);
    const tcflag_t bits[] = {CS5, CS6, CS7, CS8};
    t.c_cflag |= CLOCAL | CREAD | bits[option.databits - 5];
    if (option.stopbits == 2) t.c_cflag |= CSTOPB;
    if (option.flow == FLOW_HARD) t.c_cflag |= CRTSCTS;
    if (option.flow == FLOW_SOFT) t.c_iflag |= IXON | IXOFF;
    if (option.parity != PARITY_NONE) t.c_cflag |= PARENB;
    if (option.parity == PARITY_ODD || option.parity == PARITY_MARK) t.c_cflag |= PARODD;
#ifdef CMSPAR
    t.c_cflag &= ~CMSPAR;
    if (option.parity == PARITY_MARK || option.parity == PARITY_SPACE) t.c_cflag |= CMSPAR;
#else
    if (option.parity == PARITY_MARK || option.parity == PARITY_SPACE) {
        errno = EINVAL;
        return false;
    }
#endif
    speed_t rate = speed();
    if (cfsetspeed(&t, rate ? rate : B9600) || tcsetattr(fd, TCSANOW, &t)) return false;
#ifdef __APPLE__
    if (!rate) {
        rate = option.baudrate;
        if (ioctl(fd, IOSSIOSPEED, &rate)) {
            tcsetattr(fd, TCSANOW, saved);
            return false;
        }
    }
#endif
    return true;
}

static int session(int fd, struct channel *remote)
{
    bool command = false;
    struct pollfd p[] = {{0, POLLIN, 0}, {remote ? remote->socket : fd, POLLIN, 0}};
    if (remote || option.socket) status_begin();
    while (!stopping) {
        status_draw();
        if (poll(p, 2, 5) < 0) {
            if (errno == EINTR) continue;
            return 1;
        }
        char data[MAX_PAYLOAD];
        int n = 0;
        if (remote) n = client_read(remote, data);
        else if (p[1].revents) {
            n = read(fd, data, sizeof data);
            if (!n) return 1;
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) n = 0;
        }
        if (n < 0) return 1;
        if (option.socket && !bridge_io(fd, data, n)) return 1;
        if (!log_received(data, (unsigned)n)) return 2;
        if (n && !display_serial(1, data, (unsigned)n)) return 2;
        if (!p[0].revents) continue;
        n = read(0, data, sizeof data);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { p[0].fd = -1; continue; }
        if (isatty(0)) {
            int used = 0;
            for (int i = 0; i < n; i++) {
                char ch = data[i];
                if (command) {
                    command = false;
                    if (ch == 'q') return 0;
                    if (ch == 'u' && (remote || option.socket)) list_sessions();
                    else if (ch == 'e') option.local_echo = !option.local_echo;
                    else if (ch == 'b' && !remote) tcsendbreak(fd, 0);
                    else if (ch == 20) data[used++] = ch;
                    else fputs("\r\nCtrl-T q quit, u users, e echo, b serial break, Ctrl-T literal\r\n", stderr);
                } else if (ch == 20) command = true;
                else data[used++] = ch;
            }
            n = used;
        }
        if (!n) continue;
        if (remote ? !send_frame(remote, SERIAL_BYTES, data, n) : !write_all(fd, data, n)) return 1;
        if (option.socket) announce_writer(NULL);
        if (option.local_echo && !write_all(1, data, n)) return 2;
    }
    return 0;
}

static int connect_once(const char *target, bool tcp)
{
    int fd = -1;
    struct channel *remote = NULL;
    struct termios saved;
    if (tcp) {
        int sock = dial();
        if (sock < 0) { fputs("TCP connection failed\n", stderr); return 1; }
        remote = open_channel(sock, &client_config);
        if (!remote) return 2;
        int state = 0;
        while (!stopping && !(state = handshake(remote))) usleep(5000);
        if (state != 1) {
            close_channel(remote);
            fputs("Handshake failed. Check --tls, key and version on both ends.\n", stderr);
            return 2;
        }
    } else {
        char device[PATH_MAX];
        struct stat info;
        if (!realpath(target, device)) { perror(target); return 1; }
        if (strncmp(device, "/dev/", 5)) {
            fputs("Expected a serial device under /dev\\n", stderr);
            return 2;
        }
        fd = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK | O_NOFOLLOW);
        if (fd < 0) { perror(target); return 1; }
        if (fstat(fd, &info) || !S_ISCHR(info.st_mode) || !isatty(fd)) {
            fputs("Expected a TTY device\n", stderr);
            close(fd);
            return 2;
        }
        if (ioctl(fd, TIOCEXCL)) { perror(target); close(fd); return 2; }
        if (!configure(fd, &saved)) {
            perror("Serial settings");
            ioctl(fd, TIOCNXCL);
            close(fd);
            return 2;
        }
    }
    int result = 2;
    if (option.socket && !start_bridge()) perror("Listen");
    else {
        fprintf(stderr, "Connected to %s\r\n", target);
        result = session(fd, remote);
        status_end();
        if (option.socket) stop_bridge();
    }
    close_channel(remote);
    if (fd >= 0) {
        tcsetattr(fd, TCSANOW, &saved);
        ioctl(fd, TIOCNXCL);
        close(fd);
    }
    return result;
}

static char *choose(bool list, bool serial)
{
    static char target[PATH_MAX];
    glob_t devices = {0};
    const char *patterns[] = {"/dev/ttyUSB*", "/dev/ttyACM*", "/dev/ttyS*", "/dev/cu.*"};
    for (size_t i = 0; i < sizeof patterns / sizeof *patterns; i++)
        glob(patterns[i], devices.gl_pathc ? GLOB_APPEND : 0, NULL, &devices);
    for (size_t i = 0; i < devices.gl_pathc; i++) {
        if (list) puts(devices.gl_pathv[i]);
        else fprintf(stderr, "%zu) %s\n", i + 1, devices.gl_pathv[i]);
    }
    if (list) { globfree(&devices); return NULL; }
    if (!serial) fputs("Enter tcp://host:port to connect remotely.\n", stderr);
    fputs("Device number or path: ", stderr);
    if (!fgets(target, sizeof target, stdin)) target[0] = 0;
    target[strcspn(target, "\r\n")] = 0;
    char *end;
    unsigned long index = strtoul(target, &end, 10);
    if (!*end && index && index <= devices.gl_pathc)
        snprintf(target, sizeof target, "%s", devices.gl_pathv[index - 1]);
    globfree(&devices);
    return target;
}

static int run_profile(int argc, char **argv);

static int run_server(int argc, char **argv)
{
    pid_t workers[32];
    int started = 0, result = 1;
    struct sigaction action = {0};
    action.sa_handler = interrupt;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) || sigaction(SIGTERM, &action, NULL) ||
        sigaction(SIGHUP, &action, NULL)) return 1;
    for (int i = 0; i < server_group->group_size && !stopping; i++) {
        struct profile *item = server_group + i;
        fprintf(stderr, "%s -> %s\n", item->value[CFG_TARGET], item->value[CFG_LISTEN]);
        pid_t pid = fork();
        if (pid < 0) { perror("fork"); goto cleanup; }
        if (!pid) {
            int fd = open("/dev/null", O_RDWR);
            if (fd < 0 || dup2(fd, 0) < 0 || dup2(fd, 1) < 0) _exit(1);
            if (fd > 2) close(fd);
            if (!apply_profile(item, &argc, &argv)) _exit(2);
            _exit(run_profile(argc, argv));
        }
        workers[started++] = pid;
    }
    while (!stopping) {
        int status;
        pid_t pid = waitpid(-1, &status, WNOHANG);
        if (!pid) { usleep(50000); continue; }
        if (pid < 0 && errno == EINTR) continue;
        if (pid > 0) {
            for (int i = 0; i < started; i++) if (workers[i] == pid) workers[i] = 0;
            if (WIFEXITED(status) && WEXITSTATUS(status) == 2) result = 2;
        }
        break;
    }
cleanup:
    for (int i = 0; i < started; i++) if (workers[i]) kill(workers[i], SIGTERM);
    for (int i = 0; i < started; i++) if (workers[i])
        while (waitpid(workers[i], NULL, 0) < 0 && errno == EINTR) {}
    return stopping ? 0 : result;
}

int main(int argc, char **argv)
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
                mbedtls_platform_zeroize(key, sizeof key);
                if (!ok) { fputs("Cannot prepare server TLS key\n", stderr); return 2; }
                break;
            }
        }
        return run_server(argc, argv);
    }
    return run_profile(argc, argv);
}

static int run_profile(int argc, char **argv)
{
    const struct option flags[] = {
        {"baudrate",1,0,'b'}, {"databits",1,0,'d'}, {"stopbits",1,0,'s'},
        {"parity",1,0,'p'}, {"flow",1,0,'f'}, {"socket",1,0,'S'},
        {"no-reconnect",0,0,'n'}, {"local-echo",0,0,'e'}, {"list",0,0,'l'},
        {"tls",0,0,'T'}, {"help",0,0,'h'}, {"version",0,0,'v'}, {0}
    };
    bool serial = false;
    char *target = NULL;
    // BSD getopt stops at the first positional argument.
    if (argc > 1 && argv[1][0] != '-') { target = argv[1]; argv++; argc--; }
    int ch;
    while ((ch = getopt_long(argc, argv, "b:d:s:p:f:S:Tnelhv", flags, NULL)) != -1) {
        if (strchr("bdspfS", ch)) serial = true;
        switch (ch) {
        case 'b': option_string_to_integer(optarg, &option.baudrate, "baudrate", 1, INT_MAX); break;
        case 'd': option_string_to_integer(optarg, &option.databits, "databits", 5, 8); break;
        case 's': option_string_to_integer(optarg, &option.stopbits, "stopbits", 1, 2); break;
        case 'p': option_parse_parity(optarg, &option.parity); break;
        case 'f': option_parse_flow(optarg, &option.flow); break;
        case 'T': use_tls = true; break;
        case 'S': option.socket = optarg; break;
        case 'n': option.no_reconnect = true; break;
        case 'e': option.local_echo = true; break;
        case 'l': choose(true, true); return 0;
        case 'v': puts("wio (TLS 1.3, console protocol v2)"); return 0;
        case 'h':
            puts("Logging  --log FILE | --no-log\nOutput options  --color | --no-color   --tags | --no-tags\nwio [--settings FILE] [--profile NAME | --server]\nwio [DEVICE | tcp://HOST:PORT] [-b 115200] [-d 8] [-s 1] [-p none] [-f none]\n"
                 "    [-T --tls] [TCP defaults to plaintext] [-S inet:127.0.0.1:5000] [-n no-reconnect] [-e local-echo] [-l list]");
            return 0;
        default: return 2;
        }
    }
    if (!target && optind < argc) target = argv[optind++];
    if (!target && isatty(0)) target = choose(false, serial);
    if (!target || !*target || optind != argc) { fputs("See wio --help\n", stderr); return 2; }
    bool tcp = !strncmp(target, "tcp://", 6);
    if ((tcp && (serial || !endpoint(target + 6))) ||
        (option.socket && !bridge_address(option.socket))) {
        fputs("Invalid endpoint or serial options\n", stderr);
        return 2;
    }
#ifndef __APPLE__
    if (!speed()) { fputs("Unsupported baud rate\n", stderr); return 2; }
#endif
    if ((tcp || option.socket) && !use_tls)
        fputs("WARNING: plaintext TCP, no authentication. Use --tls on both ends.\n", stderr);
    if ((tcp || option.socket) && use_tls) {
        unsigned char key[KEY_BYTES];
        bool ok = load_key(!tcp, key) && init_tls(key);
        mbedtls_platform_zeroize(key, sizeof key);
        if (!ok) { fputs("Check WIO_KEY_FILE or ~/.ssh/wio/bridge.key (32 bytes, mode 600)\n", stderr); return 2; }
    }
    if (!open_log()) { fputs("Cannot open private session log (mode 600)\n", stderr); return 2; }
    signal(SIGPIPE, SIG_IGN);
    struct sigaction action = {0};
    action.sa_handler = interrupt;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    struct termios normal;
    bool interactive = isatty(0);
    int result = 0;
    while (!stopping) {
        if (interactive) {
            if (tcgetattr(0, &normal)) return 2;
            struct termios raw = normal;
            cfmakeraw(&raw);
            if (tcsetattr(0, TCSANOW, &raw)) return 2;
        }
        result = connect_once(target, tcp);
        if (interactive) tcsetattr(0, TCSANOW, &normal);
        if (result != 1 || option.no_reconnect || stopping) break;
        fputs("Retrying in one second. Ctrl-C to exit.\n", stderr);
        sleep(1);
    }
    if ((tcp || option.socket) && use_tls) free_tls();
    return stopping ? 0 : result;
}
