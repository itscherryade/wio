// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "update_script.h"

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

static int update_wio(int argc, char **argv)
{
    bool check = argc == 3 && !strcmp(argv[2], "--check");
    if (argc != 2 && !check) {
        fputs("Usage: wio update [--check]\n", stderr);
        return 2;
    }
#ifdef _WIN32
    static wchar_t target[32768];
    wchar_t shell[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, target, ARRAYSIZE(target));
    if (!n || n >= ARRAYSIZE(target)) return 1;
    UINT length = GetSystemDirectoryW(shell, ARRAYSIZE(shell));
    if (!length || length >= ARRAYSIZE(shell) ||
        wcscat_s(shell, ARRAYSIZE(shell), L"\\WindowsPowerShell\\v1.0\\powershell.exe") ||
        !SetEnvironmentVariableW(L"WIO_UPDATE_PATH", target) ||
        !SetEnvironmentVariableW(L"WIO_UPDATE_MODE", check ? L"check" : L"install")) return 1;
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION child = {0};
    startup.cb = sizeof startup;
    if (!CreateProcessW(shell, update_command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child)) {
        fputs("Cannot start Windows PowerShell for the update.\n", stderr);
        return 1;
    }
    CloseHandle(child.hThread);
    DWORD result = 1;
    if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &result);
    CloseHandle(child.hProcess);
    return result ? 1 : 0;
#else
    char target[PATH_MAX];
#ifdef __APPLE__
    char path[PATH_MAX];
    uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size)) return 1;
#else
    const char *path = "/proc/self/exe";
#endif
    if (!realpath(path, target)) { perror("Cannot locate wio"); return 1; }
    execl("/bin/bash", "bash", "-p", "-c", update_script, "wio-update", target,
          check ? "check" : "install", (char *)NULL);
    perror("Cannot start bash for the update");
    return 1;
#endif
}
