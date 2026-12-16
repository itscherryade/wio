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
        "\033[30;103m", "\033[30;106m", "\033[30;103m", "\033[30;102m",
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
static char prompt[512];
static unsigned prompt_len;
static bool complex_line;
static unsigned char tagged_slot;
static bool redraw;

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
        display_write("\x1b" "7\033[r\033[9999;1H\033[2K\x1b" "8");
#ifdef _WIN32
        SetConsoleMode(display_handle, display_mode);
        display_handle = NULL;
#else
        display_handle = 0;
#endif
    }
    rows = columns = 0;
    tagged_slot = 0;
    prompt_len = 0;
    complex_line = false;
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
    redraw = true;
}

static void status_draw(void)
{
    if (view.expires && GetTickCount64() >= view.expires) {
        view.expires = 0;
        redraw = true;
    }
    if (!display_handle) return;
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
    if (height < 3 || width < 12) {
        if (rows) display_write("\033[r");
        rows = columns = 0;
        return;
    }
    char line[320], label[240], activity[88];
    if (height != rows || width != columns) {
        // A saved cursor can be on the reserved row when a terminal starts
        // or shrinks. Explicitly enter the last scrolling row before output.
        rows = height;
        columns = width;
        snprintf(line, sizeof line, "\033[r\r\n\r\n\033[1;%dr\033[%d;1H",
                 rows - 1, rows - 1);
        display_write(line);
        redraw = true;
    }
    if (!redraw) return;
    redraw = false;
    if (!view.expires) snprintf(activity, sizeof activity, "Idle");
    else snprintf(activity, sizeof activity, "%s sending", session_names[view.writer]);
    const char *name = local_name();
    snprintf(label, sizeof label, " TCP %d/%d  |  %s  |  %s  |  %s  |  Ctrl-T ?",
             view.count, MAX_PEERS, use_tls ? "TLS 1.3" : "PLAINTEXT", activity, name);
    snprintf(line, sizeof line, "\x1b" "7\033[%d;1H%s\033[2K%.*s%s\x1b" "8",
             rows, use_color ? (view.expires ? slot_color(view.writer) : "\033[97;44m") : "",
             columns - 1, label, use_color ? "\033[0m" : "");
    display_write(line);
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
