// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

static void heading(const char *text, bool color)
{
    printf("%s%s%s\n", color ? "\033[1;36m" : "", text, color ? "\033[0m" : "");
}

static void help_row(const char *flags, const char *description)
{
    printf("  %-26s%s\n", flags, description);
}

static void usage(void)
{
#ifdef _WIN32
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    bool color = use_color && GetConsoleMode(out, &mode) &&
                 SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#else
    bool color = use_color && isatty(STDOUT_FILENO);
#endif
    heading("Usage", color);
#ifdef _WIN32
    puts("  wio [options] [COM12 | tcp://host:port]");
    puts("  wio --service --settings FILE --profile NAME");
#else
    puts("  wio [options] [DEVICE | tcp://host:port]");
#endif
    puts("  wio [--settings FILE] [--profile NAME | --server]");
    puts("  Run wio without a target to choose a connection or use autoStart.\n");
    heading("Connections", color);
    help_row("-l, --list", "List serial ports");
    help_row("    --settings FILE", "Read a different settings.json");
    help_row("    --profile NAME", "Start a saved profile");
    help_row("    --server", "Start the server profile");
    help_row("-S, --socket ADDRESS", "Share locally with inet:127.0.0.1:5000");
    help_row("", "Use inet:PORT or inet6:PORT on all interfaces");
    help_row("-T, --tls", "Enable TLS 1.3 on both ends (default plaintext)");
    help_row("-n, --no-reconnect", "Exit on disconnect");
    puts("");
    heading("Serial", color);
    help_row("-b, --baudrate BPS", "Baud rate (default 115200)");
    help_row("-d, --databits BITS", "5 to 8 (default 8)");
    help_row("-s, --stopbits BITS", "1 or 2 (default 1)");
#ifdef __APPLE__
    help_row("-p, --parity MODE", "none, odd or even (default none)");
#else
    help_row("-p, --parity MODE", "none, odd, even, mark or space (default none)");
#endif
    help_row("-f, --flow MODE", "none, hard or soft (default none)");
    puts("");
    heading("Session output", color);
    help_row("-e, --local-echo", "Echo keyboard input");
    help_row("    --color", "Enable highlighting (default)");
    help_row("    --no-color", "Disable highlighting and help colors");
    help_row("    --tags", "Show sender labels (default)");
    help_row("    --no-tags", "Hide sender slot labels");
    help_row("    --log FILE", "Append received bytes to a file");
    help_row("    --no-log", "Disable file logging (default)");
    puts("");
    heading("Information", color);
    help_row("wio update --check", "Compare with the latest stable release");
    help_row("wio update", "Install the latest stable release");
    help_row("-v, --version", "Show version");
    help_row("-h, --help", "Show this help");
    puts("\n  Ctrl-T then ? for commands, Ctrl-T then q to quit.");
#ifdef _WIN32
    if (color) {
        fflush(stdout);
        SetConsoleMode(out, mode);
    }
#endif
}
