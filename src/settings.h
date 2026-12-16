// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <errno.h>

// Parse the fixed settings schema in place. Values remain valid for the session.
static char settings_text[65537];
static char *cursor;
static char *profile_args[20];

static void skip_space(void)
{
    cursor += strspn(cursor, " \n\r\t");
}

static bool take_token(char token)
{
    skip_space();
    if (*cursor != token) return false;
    cursor++;
    return true;
}

static char *read_string(void)
{
    if (!take_token('"')) return NULL;
    char *start = cursor, *out = start;
    while (*cursor != '"') {
        if ((unsigned char)*cursor < 32) return NULL;
        if (*cursor == '\\') {
            cursor++;
            if (*cursor != '\\' && *cursor != '"' && *cursor != '/') return NULL;
        }
        *out++ = *cursor++;
    }
    cursor++;
    *out = 0;
    return *start ? start : NULL;
}

enum field { CFG_TARGET, CFG_LISTEN, CFG_KEY_FILE, CFG_PARITY, CFG_FLOW, CFG_IP, CFG_LOG_FILE, CFG_BAUD, CFG_DATA_BITS, CFG_STOP_BITS,
             CFG_PORT, CFG_TLS, CFG_ECHO, CFG_RECONNECT, CFG_COLOR, CFG_TAGS, CFG_FIELD_COUNT };
struct profile {
    char *name;
    int group_size;
    char *value[CFG_FIELD_COUNT];
    char numbers[4][11];
    char endpoint_text[80];
};

static bool read_profile(struct profile *item)
{
    static const char *const fields[] = {"target", "listen", "keyFile", "parity", "flow", "ip", "logFile",
        "baudrate", "databits", "stopbits", "port", "tls", "localEcho", "reconnect", "color", "senderTags"};
    if (!take_token('{')) return false;
    do {
        char *key = read_string();
        if (!key || !take_token(':')) return false;
        int i = 0;
        while (i < CFG_FIELD_COUNT && strcmp(fields[i], key)) i++;
        if (i == CFG_FIELD_COUNT || item->value[i]) return false;
        skip_space();
        if (i < CFG_BAUD) {
            item->value[i] = read_string();
            if (!item->value[i]) return false;
        } else if (i < CFG_TLS) {
            size_t digits = strspn(cursor, "0123456789");
            if (!digits || digits > 10 || *cursor == '0') return false;
            char *number = item->numbers[i - CFG_BAUD];
            memcpy(number, cursor, digits);
            number[digits] = 0;
            item->value[i] = number;
            cursor += digits;
        } else if (!strncmp(cursor, "true", 4)) {
            item->value[i] = "true";
            cursor += 4;
        } else if (!strncmp(cursor, "false", 5)) {
            item->value[i] = "false";
            cursor += 5;
        } else return false;
    } while (take_token(','));
    char **v = item->value;
    if (!take_token('}')) return false;
    if (v[CFG_IP] || v[CFG_PORT]) {
        const char *ip = v[CFG_IP], *port = v[CFG_PORT];
        if (!ip || !port || strlen(port) > 5 || atoi(port) > 65535 || v[CFG_LISTEN]) return false;
        bool host = v[CFG_TARGET] != NULL;
        if (host && !strncmp(v[CFG_TARGET], "tcp://", 6)) return false;
        bool ipv6 = strchr(ip, ':') != NULL;
        struct in6_addr binary;
        if (inet_pton(ipv6 ? AF_INET6 : AF_INET, ip, &binary) != 1) return false;
        const char *prefix = host ? (ipv6 ? "inet6:" : "inet:") : "tcp://";
        int len = snprintf(item->endpoint_text, sizeof item->endpoint_text,
                           ipv6 ? "%s[%s]:%s" : "%s%s:%s", prefix, ip, port);
        if (len < 0 || (size_t)len >= sizeof item->endpoint_text) return false;
        v[host ? CFG_LISTEN : CFG_TARGET] = item->endpoint_text;
    }
    if (!v[CFG_TARGET] || v[CFG_TARGET][0] == '-') return false;
    if (v[CFG_KEY_FILE] && (!v[CFG_TLS] || strcmp(v[CFG_TLS], "true"))) return false;
    return true;
}

static struct profile *server_group;
#ifdef _WIN32
static char server_settings[4096];
static int worker_index = -1;
#endif

static bool read_profiles(struct profile *items, int *count)
{
    if (!take_token('{')) return false;
    do {
        if (*count == 32) return false;
        struct profile *item = &items[*count];
        item->name = read_string();
        if (!item->name || !take_token(':')) return false;
        for (int i = 0; i < *count; i++)
            if (!strcmp(items[i].name, item->name)) return false;
        bool group = take_token('[');
        int first = *count;
        do {
            if (*count >= 32) return false;
            struct profile *entry = &items[*count];
            entry->name = item->name;
            if (!read_profile(entry)) return false;
            if (group) {
                char **v = entry->value;
                if (!v[CFG_LISTEN] || !v[CFG_PORT]) return false;
#ifndef _WIN32
                if (strncmp(v[CFG_TARGET], "/dev/", 5)) return false;
#endif
                for (int j = first; j < *count; j++) {
                    char **old = items[j].value;
                    if (!strcmp(old[CFG_PORT], v[CFG_PORT])) return false;
#ifdef _WIN32
                    if (!_stricmp(old[CFG_TARGET], v[CFG_TARGET])) return false;
#else
                    if (!strcmp(old[CFG_TARGET], v[CFG_TARGET])) return false;
#endif
                }
            }
            (*count)++;
        } while (group && take_token(','));
        if (group) {
            if (!take_token(']')) return false;
            item->group_size = *count - first;
        }
    } while (take_token(','));
    return take_token('}');
}

static const char *log_path;
static bool log_override;
static HANDLE log_handle;

static bool open_log(void)
{
    if (!log_path) return true;
#ifdef _WIN32
    char resolved[MAX_PATH];
    DWORD length = GetFullPathNameA(log_path, sizeof resolved, resolved, NULL);
    if (length < 4 || length >= sizeof resolved || resolved[1] != ':' || resolved[2] != '\\' ||
        strchr(resolved + 2, ':') || resolved[length - 1] == '\\') return false;
    log_handle = CreateFileA(resolved, FILE_APPEND_DATA | FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
                            NULL, OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (log_handle == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileType(log_handle) == FILE_TYPE_DISK && GetFileInformationByHandle(log_handle, &info) &&
        !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && info.nNumberOfLinks == 1) return true;
    CloseHandle(log_handle);
#else
    // Resolve the directory separately so the final component cannot follow a link.
    char directory[PATH_MAX], resolved[PATH_MAX];
    const char *base = strrchr(log_path, '/');
    size_t length = base ? (size_t)(base - log_path) + 1 : 1;
    if (length >= sizeof directory) return false;
    memcpy(directory, base ? log_path : ".", length);
    directory[length] = 0;
    base = base ? base + 1 : log_path;
    if (!*base || !strcmp(base, ".") || !strcmp(base, "..") || strchr(base, '/') ||
        !realpath(directory, resolved)) return false;
    int parent = open(resolved, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (parent < 0) return false;
    log_handle = openat(parent, base, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY, 0600);
    close(parent);
    if (log_handle < 0) return false;
    struct stat st;
    if (!fstat(log_handle, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
        st.st_nlink == 1 && !(st.st_mode & 077) && !flock(log_handle, LOCK_EX | LOCK_NB)) return true;
    close(log_handle);
#endif
    return false;
}

static bool log_received(const char *data, unsigned n)
{
    if (!log_path || !n || write_all(log_handle, data, n)) return true;
    fputs("Cannot write session log\n", stderr);
    return false;
}

static bool color_override, tags_override;

// Remove output switches before deciding between profile and direct connection syntax.
static bool output_args(int *argc, char **argv)
{
    int n = 1, i = 1;
    while (i < *argc) {
        char *arg = argv[i++];
        bool off = !strncmp(arg, "--no-", 5);
        const char *name = off ? arg + 5 : arg + (strncmp(arg, "--", 2) ? 0 : 2);
        if (!strncmp(arg, "--", 2) && (!strcmp(name, "color") || !strcmp(name, "colour"))) {
            color_override = true;
            use_color = !off;
        } else if (!strcmp(arg, "--tags") || !strcmp(arg, "--no-tags")) {
            tags_override = true;
            sender_tags = !off;
        } else if (!strcmp(arg, "--no-log")) {
            log_override = true;
            log_path = NULL;
        } else if (!strcmp(arg, "--log") || !strncmp(arg, "--log=", 6)) {
            if (arg[5] == '=') log_path = arg + 6;
            else if (i < *argc && argv[i][0] != '-') log_path = argv[i++];
            else return false;
            if (!*log_path) return false;
            log_override = true;
        } else {
            argv[n++] = arg;
            if (!strcmp(arg, "--")) {
                while (i < *argc) argv[n++] = argv[i++];
                break;
            }
            if ((!strcmp(arg, "--settings") || !strcmp(arg, "--profile") ||
                 !strcmp(arg, "--socket") || !strcmp(arg, "--baudrate") ||
                 !strcmp(arg, "--databits") || !strcmp(arg, "--stopbits") ||
                 !strcmp(arg, "--parity") || !strcmp(arg, "--flow") ||
                 (strlen(arg) == 2 && arg[0] == '-' && strchr("bdspfS", arg[1]))) &&
                i < *argc) argv[n++] = argv[i++];
        }
    }
    if (n < *argc) argv[n] = NULL;
    *argc = n;
    return true;
}

static bool apply_profile(struct profile *item, int *argc, char ***argv)
{
    char **v = item->value;
    if (!log_override) log_path = v[CFG_LOG_FILE];
    if (!color_override && v[CFG_COLOR]) use_color = !strcmp(v[CFG_COLOR], "true");
    if (!tags_override && v[CFG_TAGS]) sender_tags = !strcmp(v[CFG_TAGS], "true");
    int n = 0;
    profile_args[n++] = (*argv)[0];
    profile_args[n++] = v[CFG_TARGET];
    static char *const flags[] = {NULL, "-S", NULL, "-p", "-f", NULL, NULL, "-b", "-d", "-s"};
    for (int i = CFG_LISTEN; i <= CFG_STOP_BITS; i++) {
        if (!flags[i] || !v[i]) continue;
        profile_args[n++] = flags[i];
        profile_args[n++] = v[i];
    }
    if (v[CFG_TLS] && !strcmp(v[CFG_TLS], "true")) profile_args[n++] = "--tls";
    if (v[CFG_ECHO] && !strcmp(v[CFG_ECHO], "true")) profile_args[n++] = "-e";
    if (v[CFG_RECONNECT] && !strcmp(v[CFG_RECONNECT], "false")) profile_args[n++] = "-n";
    if (v[CFG_KEY_FILE]) {
#ifdef _WIN32
        if (!SetEnvironmentVariableA("WIO_KEY_FILE", v[CFG_KEY_FILE])) return false;
#else
        if (setenv("WIO_KEY_FILE", v[CFG_KEY_FILE], 1)) return false;
#endif
    }
    profile_args[n] = NULL;
    *argv = profile_args;
    *argc = n;
    return true;
}

// Create a template only for a bare invocation. Never replace an existing profile.
static void create_settings(const char *home, const char *path)
{
#ifdef _WIN32
#define STARTER_DEVICE "COM3"
#elif defined(__APPLE__)
#define STARTER_DEVICE "/dev/cu.usbserial-1234"
#else
#define STARTER_DEVICE "/dev/ttyUSB0"
#endif
    static const char text[] =
        "{\n"
        "  \"profiles\": {\n"
        "    \"server\": {\n"
        "      \"target\": \"" STARTER_DEVICE "\",\n"
        "      \"baudrate\": 115200,\n"
        "      \"databits\": 8,\n"
        "      \"parity\": \"none\",\n"
        "      \"stopbits\": 1,\n"
        "      \"flow\": \"none\",\n"
        "      \"ip\": \"127.0.0.1\",\n"
        "      \"port\": 5000,\n"
        "      \"tls\": true,\n"
        "      \"color\": true,\n"
        "      \"senderTags\": true\n"
        "    },\n"
        "    \"remote\": {\n"
        "      \"ip\": \"127.0.0.1\",\n"
        "      \"port\": 5000,\n"
        "      \"tls\": true,\n"
        "      \"color\": true,\n"
        "      \"senderTags\": true\n"
        "    }\n"
        "  }\n"
        "}\n";
#undef STARTER_DEVICE
#ifdef _WIN32
    char dir[MAX_PATH + 32];
    const char *folders[] = {".config", ".config\\wio"};
    for (int i = 0; i < 2; i++) {
        snprintf(dir, sizeof dir, "%s\\%s", home, folders[i]);
        if (!CreateDirectoryA(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) goto failed;
        DWORD attr = GetFileAttributesA(dir);
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) goto failed;
    }
    HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_EXISTS) return;
        goto failed;
    }
    DWORD wrote;
    bool ok = WriteFile(file, text, sizeof text - 1, &wrote, NULL) && wrote == sizeof text - 1;
    if (!CloseHandle(file) || !ok) goto failed;
#else
    char root[PATH_MAX];
    if (!realpath(home, root)) goto failed;
    int dir = open(root, O_DIRECTORY | O_RDONLY | O_NOFOLLOW);
    if (dir < 0) goto failed;
    const char *folders[] = {".config", "wio"};
    for (int i = 0; i < 2; i++) {
        struct stat info;
        if (fstat(dir, &info) || info.st_uid != geteuid() || (info.st_mode & 022)) {
            close(dir);
            goto failed;
        }
        mkdirat(dir, folders[i], 0700);
        int next = openat(dir, folders[i], O_DIRECTORY | O_RDONLY | O_NOFOLLOW);
        close(dir);
        if (next < 0) goto failed;
        dir = next;
    }
    struct stat final_dir;
    if (fstat(dir, &final_dir) || final_dir.st_uid != geteuid() || (final_dir.st_mode & 022)) {
        close(dir);
        goto failed;
    }
    int fd = openat(dir, "settings.json", O_WRONLY | O_CREAT | O_EXCL, 0600);
    int error = errno;
    close(dir);
    if (fd < 0) {
        if (error == EEXIST) return;
        goto failed;
    }
    bool ok = write_all(fd, text, sizeof text - 1);
    if (close(fd) || !ok) goto failed;
#endif
    fprintf(stderr, "Created %s\n", path);
    return;
failed:
    fprintf(stderr, "Could not create %s\n", path);
}

// Plain CLI invocations bypass saved state. Never read settings from the CWD.
static bool load_settings(int *argc, char ***argv)
{
    const char *path = NULL, *selected = NULL;
    char default_path[4096];
    if (*argc > 1 && strcmp((*argv)[1], "--settings") && strcmp((*argv)[1], "--profile") &&
        strcmp((*argv)[1], "--server"))
        return true;
    for (int i = 1; i < *argc;) {
        if (!strcmp((*argv)[i], "--server") && !selected) {
            selected = "server";
            i++;
            continue;
        }
        if (i + 1 >= *argc) return false;
        if (!strcmp((*argv)[i], "--settings") && !path) path = (*argv)[i+1];
        else if (!strcmp((*argv)[i], "--profile") && !selected) selected = (*argv)[i+1];
        else return false;
        i += 2;
    }
    if (!path) {
#ifdef _WIN32
        char home[MAX_PATH];
        if (SHGetFolderPathA(NULL, CSIDL_PROFILE, NULL, SHGFP_TYPE_CURRENT, home) != S_OK)
            return *argc == 1;
        int len = snprintf(default_path, sizeof default_path, "%s\\.config\\wio\\settings.json", home);
#else
        const char *home = getenv("HOME");
        if (!home || *home != '/') return *argc == 1;
        int len = snprintf(default_path, sizeof default_path, "%s/.config/wio/settings.json", home);
#endif
        if (len < 0 || (size_t)len >= sizeof default_path) return false;
        path = default_path;
        if (*argc == 1) create_settings(home, path);
    }
    char resolved[4096];
#ifdef _WIN32
    DWORD length = GetFullPathNameA(path, sizeof resolved, resolved, NULL);
    if (!length || length >= sizeof resolved || resolved[1] != ':') return false;
#else
    if (!realpath(path, resolved)) return *argc == 1 && errno == ENOENT;
#endif
    FILE *file = fopen(resolved, "rb");
    if (!file) return *argc == 1 && errno == ENOENT;
    size_t size = fread(settings_text, 1, sizeof settings_text, file);
    bool ok = !ferror(file) && size < sizeof settings_text && !memchr(settings_text, 0, size);
    fclose(file);
    if (!ok) return false;
    settings_text[size] = 0;
    cursor = settings_text;
    if (!strncmp(cursor, "\xef\xbb\xbf", 3)) cursor += 3;
    if (!take_token('{')) return false;
    static struct profile items[32] = {0};
    int count = 0;
    char *startup = NULL;
    do {
        char *key = read_string();
        if (!key || !take_token(':')) return false;
        if (!strcmp(key, "autoStart") && !startup) {
            startup = read_string();
            if (!startup) return false;
        } else if (!strcmp(key, "profiles") && !count) {
            if (!read_profiles(items, &count)) return false;
        } else return false;
    } while (take_token(','));
    if (!take_token('}')) return false;
    skip_space();
    if (*cursor || !count) return false;
    if (!selected) selected = startup;
    if (!selected) return *argc == 1;
    for (int i = 0; i < count; i++) {
        struct profile *item = &items[i];
        if (!item->name || strcmp(selected, item->name)) continue;
#ifdef _WIN32
        if (worker_index >= 0)
            return worker_index < item->group_size && apply_profile(item + worker_index, argc, argv);
#endif
        if (!item->group_size) return apply_profile(item, argc, argv);
#ifdef _WIN32
        if (strlen(resolved) >= sizeof server_settings) return false;
        strcpy(server_settings, resolved);
#endif
        if (log_path) {
            fputs("Set logFile separately for each server entry\n", stderr);
            return false;
        }
        server_group = item;
        return true;
    }
    return false;
}
