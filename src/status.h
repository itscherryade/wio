// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

struct session_view {
    int count, self, writer;
    ULONGLONG expires;
};

static bool use_color = true, sender_tags = true;
static struct session_view view;
static char session_names[MAX_PEERS + 1][NAME_SIZE];

static const char *slot_color(int slot)
{
    static const char *const palette[MAX_PEERS + 1] = {
        "\033[97;42m", "\033[30;106m", "\033[30;103m", "\033[30;102m",
        "\033[30;105m", "\033[30;101m", "\033[97;44m", "\033[30;107m", "\033[97;45m"
    };
    return palette[slot];
}

static void list_sessions(void)
{
    for (int i = 0; i <= MAX_PEERS; i++)
        if (session_names[i][0]) fprintf(stderr, "\r\n%s %s%s", i ? "Client" : "Host",
                                 session_names[i], i == view.self ? " (you)" : "");
    fputs("\r\n", stderr);
}
static HANDLE display_handle;
#ifdef _WIN32
static DWORD display_mode;
#endif
static int rows, columns;
// Replay only validated color attributes after a temporary sender highlight.
struct colors { char fg[96], bg[96]; };
static struct colors device_colors, saved_colors;
static bool redraw, remote_saved, entering;
static char local_bytes[MAX_PAYLOAD];
static unsigned local_size;
static ULONGLONG local_deadline;

static void toggle_echo(void)
{
    option.local_echo = !option.local_echo;
    local_size = 0;
    fprintf(stderr, "\r\nLocal echo %s\r\n", option.local_echo ? "on" : "off");
    redraw = true;
}
enum ansi_state { TEXT_BYTES, ESCAPE_BYTE, CSI_BYTES, STRING_BYTES, STRING_ESCAPE };
static enum ansi_state ansi;
static char parameters[96];
static unsigned parameter_count;

static void display_write(const char *text)
{
#ifdef _WIN32
    DWORD wrote;
    WriteConsoleA(display_handle, text, (DWORD)strlen(text), &wrote, NULL);
#else
    fputs(text, stderr);
#endif
}

static void status_end(void)
{
    if (display_handle) {
        if (rows) display_write("\033" "7\033[r\033[9999;1H\033[2K\033" "8");
#ifdef _WIN32
        SetConsoleMode(display_handle, display_mode);
        display_handle = NULL;
#else
        display_handle = 0;
#endif
    }
    local_size = 0;
    rows = columns = 0;
    ansi = TEXT_BYTES;
    remote_saved = false;
    device_colors = saved_colors = (struct colors){0};
    view = (struct session_view){0};
}

static void status_begin(void)
{
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    DWORD mode;
    if (!GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode) ||
        !GetConsoleMode(h, &display_mode) ||
        !SetConsoleMode(h, display_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) return;
    display_handle = h;
#else
    display_handle = isatty(1) && isatty(2);
#endif
    entering = true;
    redraw = true;
}

static void status_draw(void)
{
    if (view.expires && GetTickCount64() >= view.expires) {
        view.expires = 0;
        redraw = true;
    }
    // A terminal has just one DEC saved cursor. Defer our own saves while
    // the device owns it, or while a split control sequence is in flight.
    if (!display_handle || remote_saved || ansi != TEXT_BYTES) return;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(display_handle, &info)) return;
    int height = info.srWindow.Bottom - info.srWindow.Top + 1;
    int width = info.srWindow.Right - info.srWindow.Left + 1;
#else
    struct winsize ws;
    if (ioctl(2, TIOCGWINSZ, &ws)) return;
    int height = ws.ws_row, width = ws.ws_col;
#endif
    char line[320];
    if (height < 3 || width < 12) {
        if (rows && rows <= height) {
            snprintf(line, sizeof line, "\033" "7\033[%d;1H\033[2K\033[r\033" "8", rows);
            display_write(line);
        } else if (rows) display_write("\033" "7\033[r\033" "8");
        rows = columns = 0;
        return;
    }
    if (height != rows || width != columns) {
        display_write("\033" "7");
        if (rows && rows <= height) {
            snprintf(line, sizeof line, "\033[%d;1H\033[2K", rows);
            display_write(line);
        }
        rows = height;
        columns = width;
        snprintf(line, sizeof line, "\033[1;%dr\033" "8", rows - 1);
        display_write(line);
        // The connection message ends with CRLF. If that left us on the
        // reserved row, index from the preceding row to scroll just the
        // serial area. Above the margin, up and index cancel each other.
        if (entering) {
            display_write("\033[A\033D");
            entering = false;
        }
        redraw = true;
    }
    if (!redraw) return;
    redraw = false;
    char label[240], activity[96];
    if (!view.expires) snprintf(activity, sizeof activity, "Idle");
    else if (sender_tags) snprintf(activity, sizeof activity, "[%d %s] sending", view.writer, session_names[view.writer]);
    else snprintf(activity, sizeof activity, "%s sending", session_names[view.writer]);
    int used = snprintf(label, sizeof label, " TCP %d/%d | %s", view.count, MAX_PEERS,
                        use_tls ? "TLS 1.3" : "PLAINTEXT");
    const char *hint = " | Ctrl-T ?";
    if (columns <= used + (int)strlen(hint)) hint = "";
    int room = columns - used - (int)strlen(hint) - 1;
    if (room > 3) {
        used += snprintf(label + used, sizeof label - (size_t)used, " | %.*s", room - 3, activity);
        const char *name = local_name();
        if (used + 3 + (int)strlen(name) + (int)strlen(hint) < columns)
            snprintf(label + used, sizeof label - (size_t)used, " | %s", name);
    }
    const char *style = use_color ? (view.expires ? slot_color(view.writer) : "\033[97;44m") : "\033[7m";
    snprintf(line, sizeof line, "\033" "7\033[%d;1H\033[0m%s\033[2K%.*s%s\033[0m\033" "8",
             rows, style, columns - 1, label, hint);
    display_write(line);
}

static void remember_colors(void)
{
    if (strspn(parameters, "0123456789;:") != parameter_count) return;
    const char *p = parameters;
    for (;;) {
        const char *end = p + strcspn(p, ";");
        unsigned long code = strtoul(p, NULL, 10);
        if ((code == 38 || code == 48 || code == 58) && *end && !memchr(p, ':', (size_t)(end - p))) {
            const char *mode = end + 1;
            int parts = *mode == '2' ? 4 : 2;
            while (parts-- && *end) {
                end++;
                end += strcspn(end, ";");
            }
        }
        char *field = NULL;
        if (!code) device_colors = (struct colors){0};
        if ((code >= 30 && code <= 39) || (code >= 90 && code <= 97)) field = device_colors.fg;
        if ((code >= 40 && code <= 49) || (code >= 100 && code <= 107)) field = device_colors.bg;
        if (field) {
            size_t length = (size_t)(end - p);
            memcpy(field, p, length);
            field[length] = 0;
        }
        if (!*end) break;
        p = end + 1;
    }
}

static void restore_colors(void)
{
    char sgr[208];
    snprintf(sgr, sizeof sgr, "\033[%s;%sm", *device_colors.fg ? device_colors.fg : "39",
             *device_colors.bg ? device_colors.bg : "49");
    display_write(sgr);
}

// Inspect terminal output only. Logs and bridge traffic retain the original bytes.
static void observe_byte(unsigned char ch)
{
    if (ch == 24 || ch == 26) { ansi = TEXT_BYTES; return; }
    if (ansi == STRING_BYTES || ansi == STRING_ESCAPE) {
        if (ch == 7 || (ansi == STRING_ESCAPE && ch == '\\')) ansi = TEXT_BYTES;
        else ansi = ch == 27 ? STRING_ESCAPE : STRING_BYTES;
        return;
    }
    if (ch == 27) { ansi = ESCAPE_BYTE; return; }
    if (ansi == TEXT_BYTES) return;
    if (ansi == ESCAPE_BYTE) {
        ansi = TEXT_BYTES;
        if (ch == '[') { ansi = CSI_BYTES; parameter_count = 0; }
        else if (ch && strchr("]PX^_", ch)) ansi = STRING_BYTES;
        else if (ch == '7') { remote_saved = true; saved_colors = device_colors; }
        else if (ch == '8') { device_colors = saved_colors; remote_saved = false; redraw = true; }
        else if (ch == 'c') { device_colors = (struct colors){0}; remote_saved = false; redraw = true; }
        return;
    }
    if (ch < 0x40 || ch > 0x7e) {
        if (parameter_count < sizeof parameters - 1) parameters[parameter_count++] = (char)ch;
        return;
    }
    ansi = TEXT_BYTES;
    parameters[parameter_count] = 0;
    if (ch == 'm') remember_colors();
    if (ch == 'J') redraw = true;
    if (!parameter_count && (ch == 's' || ch == 'u')) {
        remote_saved = ch == 's';
        redraw = true;
    }
}

static bool terminal_write(HANDLE out, const char *data, unsigned n)
{
    unsigned start = 0;
    for (unsigned i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)data[i];
        bool clear = ansi == CSI_BYTES && ch == 'J' && !remote_saved;
        bool margin = ansi == CSI_BYTES && ch == 'r';
        bool reset = ansi == ESCAPE_BYTE && ch == 'c';
        observe_byte(ch);
        if (!rows) continue;
        if (clear && (!*parameters || !strcmp(parameters, "0") || !strcmp(parameters, "2"))) {
            // tmux archives the whole screen on full erasure. Remove our row first.
            if (!write_all(out, data + start, i - start)) return false;
            char erase[64];
            snprintf(erase, sizeof erase, "\030\033" "7\033[%d;1H\033[2K\033" "8\033[%sJ", rows, *parameters == '2' ? "2" : "");
            display_write(erase);
            start = i + 1;
            continue;
        }
        if (!reset && !margin) continue;
        if (margin) {
            const char *bottom = strchr(parameters, ';');
            if (strspn(parameters, "0123456789;") != parameter_count) continue;
            if (bottom && bottom[1] && strlen(bottom) < 8) {
                int limit = atoi(bottom + 1);
                if (limit && limit < rows) continue;
            }
        }
        // DECSTBM homes the cursor. Restore the reserved row before any
        // following line feeds, even when they arrived in the same frame.
        if (!write_all(out, data + start, i + 1 - start)) return false;
        start = i + 1;
        char region[40];
        snprintf(region, sizeof region, "\033[1;%dr", rows - 1);
        display_write(region);
        redraw = true;
    }
    return start == n || write_all(out, data + start, n - start);
}

static void status_count(int count, int self)
{
    view.count = count;
    view.self = self;
    redraw = true;
    if (!display_handle) fprintf(stderr, "TCP sessions: %d/%d\n", count, MAX_PEERS);
}

static void status_alert(int writer)
{
    ULONGLONG now = GetTickCount64();
    if (writer != view.writer || now >= view.expires) {
        if (!display_handle) {
            fprintf(stderr, "%s sending\n", session_names[writer]);
        }
        redraw = true;
    }
    view.writer = writer;
    view.expires = now + 2000;
}
