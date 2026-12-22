// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.
//
// Command line (standard Windows screen saver protocol):
//   /s              run full screen
//   /p <hwnd>       preview inside the given window (also /p:<hwnd>)
//   /c[:<hwnd>]     show the settings dialog (owner window optional)
//   (no argument)   show the settings dialog

#include <windows.h>
#include <shellapi.h>
#include <objbase.h>

#include <cwchar>
#include <cwctype>
#include <string>

#include "config_dialog.h"
#include "matrix_view.h"
#include "saver.h"
#include "settings.h"

namespace {

enum class Mode { Config, Run, Preview };

struct Args {
    Mode mode = Mode::Config;
    HWND hwnd = nullptr;
};

HWND ParseHwnd(const std::wstring& s) {
    if (s.empty()) return nullptr;
    return reinterpret_cast<HWND>(static_cast<ULONG_PTR>(_wcstoui64(s.c_str(), nullptr, 10)));
}

Args ParseArgs() {
    Args args;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return args;

    if (argc >= 2) {
        std::wstring a = argv[1];
        if (!a.empty() && (a[0] == L'/' || a[0] == L'-')) a.erase(0, 1);
        const wchar_t cmd = a.empty() ? L'c' : static_cast<wchar_t>(std::towlower(a[0]));
        std::wstring rest = a.size() > 1 ? a.substr(1) : L"";
        if (!rest.empty() && rest[0] == L':') rest.erase(0, 1);
        if (rest.empty() && argc >= 3) rest = argv[2];

        switch (cmd) {
        case L's': args.mode = Mode::Run; break;
        case L'p':
        case L'l':
            args.mode = Mode::Preview;
            args.hwnd = ParseHwnd(rest);
            break;
        case L'c':
        default:
            args.mode = Mode::Config;
            args.hwnd = ParseHwnd(rest);
            break;
        }
    }
    LocalFree(argv);
    return args;
}

// Only one full-screen instance at a time.
HANDLE AcquireRunMutex() {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\DigitalRainScreenSaver.Running");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return nullptr;
    }
    return mutex;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Settings settings;
    settings.Load();

    const Args args = ParseArgs();
    int result = 0;

    switch (args.mode) {
    case Mode::Run: {
        HANDLE mutex = AcquireRunMutex();
        if (mutex) {
            result = RunScreenSaver(instance, settings, false);
            ReleaseMutex(mutex);
            CloseHandle(mutex);
        }
        break;
    }
    case Mode::Preview:
        result = RunPreview(instance, settings, args.hwnd);
        break;
    case Mode::Config:
    default:
        result = ShowConfigDialog(instance, IsWindow(args.hwnd) ? args.hwnd : nullptr);
        break;
    }

    Graphics::Shutdown();
    CoUninitialize();
    return result;
}
