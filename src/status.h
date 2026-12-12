// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

struct session_view {
    int count, self, writer;
    ULONGLONG expires;
};

static struct session_view view;
static HANDLE display_handle;
static DWORD display_mode;
static int rows, columns;
static bool redraw;

static void display_write(const char *text)
{
    DWORD wrote;
    WriteConsoleA(display_handle, text, (DWORD)strlen(text), &wrote, NULL);
}

static void status_end(void)
{
    if (display_handle) {
        display_write("\x1b" "7\033[r\033[9999;1H\033[2K\x1b" "8");
        SetConsoleMode(display_handle, display_mode);
        display_handle = NULL;
    }
    rows = columns = 0;
    view = (struct session_view){0};
}

static void status_begin(void)
{
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    DWORD mode;
    if (!GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode) ||
        !GetConsoleMode(h, &display_mode) ||
        !SetConsoleMode(h, display_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) return;
    display_handle = h;
    redraw = true;
}

static void status_draw(void)
{
    if (view.expires && GetTickCount64() >= view.expires) {
        view.expires = 0;
        redraw = true;
    }
    if (!display_handle) return;
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(display_handle, &info)) return;
    int height = info.srWindow.Bottom - info.srWindow.Top + 1;
    int width = info.srWindow.Right - info.srWindow.Left + 1;
    if (height < 3 || width < 12) return;
    char line[256], label[96], activity[48];
    if (height != rows || width != columns) {
        rows = height;
        columns = width;
        if (info.dwCursorPosition.Y >= info.srWindow.Bottom - 1)
            display_write("\r\n\r\n\033[1A");
        snprintf(line, sizeof line, "\x1b" "7\033[1;%dr\x1b" "8", rows - 1);
        display_write(line);
        redraw = true;
    }
    if (!redraw) return;
    redraw = false;
    if (!view.expires) snprintf(activity, sizeof activity, "Idle");
    else if (view.writer) snprintf(activity, sizeof activity, "Client #%d sending", view.writer);
    else snprintf(activity, sizeof activity, "Host sending");
    char name[24] = "Host";
    if (view.self) snprintf(name, sizeof name, "Client #%d", view.self);
    snprintf(label, sizeof label, " TCP %d/%d  |  %s  |  TLS 1.3  |  %s  |  Ctrl-T ?",
             view.count, MAX_PEERS, activity, name);
    snprintf(line, sizeof line, "\x1b" "7\033[%d;1H\033[%sm\033[2K%.*s\033[0m\x1b" "8",
             rows, view.expires ? "30;103" : "97;44", columns - 1, label);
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
            if (writer) fprintf(stderr, "Client #%d sending\n", writer);
            else fputs("Host sending\n", stderr);
        }
        redraw = true;
    }
    view.writer = writer;
    view.expires = now + 2000;
}
