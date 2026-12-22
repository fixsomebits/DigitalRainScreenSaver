// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.

#include "saver.h"

#include <dwmapi.h>
#include <mmsystem.h>
#include <windowsx.h>

#include <algorithm>
#include <memory>

#include "matrix_view.h"

namespace {

const wchar_t kWindowClass[] = L"DigitalRainScreenSaverWindow";

struct SaverState {
    bool running = false;
    bool preview = false;
    bool isTest = false;
    POINT startCursor{};
    ULONGLONG startTick = 0;
    bool quitPosted = false; // a WM_QUIT arrived during a test run and must be re-posted
    bool displayOff = false; // monitor switched off by the power plan: nothing is drawn until it is on again
};

// Power setting notifications for the display state (defined here to avoid initguid/libuuid differences).
// GUID_CONSOLE_DISPLAY_STATE (Windows 8 and later), GUID_MONITOR_POWER_ON (Windows 7).
const GUID kGuidConsoleDisplayState = { 0x6fe69556, 0x704a, 0x47a0, { 0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47 } };
const GUID kGuidMonitorPowerOn = { 0x02731015, 0x4510, 0x4526, { 0x99, 0xe6, 0xe5, 0xa1, 0x7e, 0xbd, 0x1a, 0xea } };

SaverState g_state;

void StopSaver() { g_state.running = false; }

bool InGracePeriod() { return GetTickCount64() - g_state.startTick < 500; }

LRESULT CALLBACK SaverWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* view = reinterpret_cast<MatrixView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    const bool fullscreen = !g_state.preview;

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        // Always black first - stays black even if Direct2D cannot render on this system.
        FillRect(dc, &ps.rcPaint, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        EndPaint(hwnd, &ps);
        if (view) view->Render();
        return 0;
    }

    case WM_SIZE:
        if (view) view->Resize(LOWORD(lp), HIWORD(lp));
        return 0;

    case WM_SETCURSOR:
        if (fullscreen) {
            SetCursor(nullptr);
            return TRUE;
        }
        break;

    case WM_MOUSEMOVE:
        if (fullscreen && !InGracePeriod()) {
            POINT pt;
            GetCursorPos(&pt);
            if (std::abs(pt.x - g_state.startCursor.x) > 8 || std::abs(pt.y - g_state.startCursor.y) > 8)
                StopSaver();
        }
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        if (fullscreen && !InGracePeriod()) StopSaver();
        return 0;

    case WM_ACTIVATEAPP:
        if (fullscreen && !wp && !InGracePeriod()) StopSaver();
        break;

    case WM_DISPLAYCHANGE:
        if (fullscreen) StopSaver();
        break;

    case WM_SYSCOMMAND:
        // No second screen saver. SC_MONITORPOWER must reach DefWindowProc: Windows sends it when the display
        // timeout of the power plan has expired - swallowing it keeps the monitor on forever.
        if (fullscreen && (wp & 0xFFF0) == SC_SCREENSAVE) return 0;
        break;
    case WM_POWERBROADCAST:
        if (wp == PBT_POWERSETTINGCHANGE) {
            const auto* ps = reinterpret_cast<const POWERBROADCAST_SETTING*>(lp);
            if (ps && ps->DataLength >= sizeof(DWORD) &&
                (IsEqualGUID(ps->PowerSetting, kGuidConsoleDisplayState) ||
                 IsEqualGUID(ps->PowerSetting, kGuidMonitorPowerOn)))
                g_state.displayOff = *reinterpret_cast<const DWORD*>(ps->Data) == 0;   // 0 = off, 1 = on, 2 = dimmed
        }
        return TRUE;

    case WM_CLOSE:
        StopSaver();
        return 0;

    case WM_DESTROY:
        // In preview mode Windows destroys our parent (and with it this window).
        if (g_state.preview) StopSaver();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool RegisterSaverClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    if (GetClassInfoExW(instance, kWindowClass, &wc)) return true;
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = SaverWndProc;
    wc.hInstance = instance;
    wc.hCursor = nullptr;
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kWindowClass;
    return RegisterClassExW(&wc) != 0;
}

struct SaverWindow {
    HWND hwnd = nullptr;
    std::unique_ptr<MatrixView> view;
};

// Runs the animation loop until g_state.running is cleared.
void RunLoop(std::vector<SaverWindow>& windows, HWND previewParent) {
    LARGE_INTEGER freq, last, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);
    const double targetFrame = g_state.preview ? 1.0 / 30.0 : 1.0 / 60.0;

    timeBeginPeriod(1);
    while (g_state.running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                g_state.running = false;
                if (g_state.isTest) g_state.quitPosted = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!g_state.running) break;
        if (previewParent && !IsWindow(previewParent)) break;
        if (g_state.displayOff) {
            // Monitor is off: no drawing, just wait for messages (input ends the screen saver as usual).
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 500, QS_ALLINPUT);
            QueryPerformanceCounter(&last);
            continue;
        }

        QueryPerformanceCounter(&now);
        const double dt = static_cast<double>(now.QuadPart - last.QuadPart) / freq.QuadPart;
        last = now;

        for (auto& w : windows) {
            if (!w.view) continue;
            w.view->Update(dt);
            w.view->Render();
        }

        // Pace the loop: wait for the compositor, then cap at the target frame rate.
        BOOL composition = FALSE;
        if (!g_state.preview && SUCCEEDED(DwmIsCompositionEnabled(&composition)) && composition) DwmFlush();
        QueryPerformanceCounter(&now);
        const double spent = static_cast<double>(now.QuadPart - last.QuadPart) / freq.QuadPart;
        if (spent < targetFrame) Sleep(static_cast<DWORD>((targetFrame - spent) * 1000.0));
    }
    timeEndPeriod(1);
}

BOOL CALLBACK MonitorEnumProc(HMONITOR monitor, HDC, LPRECT, LPARAM param) {
    auto* list = reinterpret_cast<std::vector<MonitorInfo>*>(param);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(monitor, &mi)) {
        MonitorInfo info;
        info.handle = monitor;
        info.rect = mi.rcMonitor;
        info.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        info.device = mi.szDevice;
        list->push_back(info);
    }
    return TRUE;
}

} // namespace

std::vector<MonitorInfo> EnumerateMonitors() {
    std::vector<MonitorInfo> list;
    EnumDisplayMonitors(nullptr, nullptr, MonitorEnumProc, reinterpret_cast<LPARAM>(&list));
    std::stable_sort(list.begin(), list.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
        return a.rect.left != b.rect.left ? a.rect.left < b.rect.left : a.rect.top < b.rect.top;
    });
    return list;
}

int RunScreenSaver(HINSTANCE instance, const Settings& settings, bool isTest) {
    if (!Graphics::Init() || !RegisterSaverClass(instance)) return 1;

    g_state = SaverState{};
    g_state.running = true;
    g_state.preview = false;
    g_state.isTest = isTest;
    g_state.startTick = GetTickCount64();
    GetCursorPos(&g_state.startCursor);

    const auto monitors = EnumerateMonitors();

    // Which monitors show the animation? The others are blacked out.
    bool specificFound = false;
    if (settings.monitorMode == MonitorMode::Specific)
        for (const auto& m : monitors)
            if (_wcsicmp(m.device.c_str(), settings.monitorDevice.c_str()) == 0) specificFound = true;

    std::vector<SaverWindow> windows;
    unsigned seed = static_cast<unsigned>(GetTickCount64() ^ GetCurrentProcessId());
    for (size_t i = 0; i < monitors.size(); ++i) {
        const auto& m = monitors[i];
        bool active = true;
        if (settings.monitorMode == MonitorMode::Primary || (settings.monitorMode == MonitorMode::Specific && !specificFound))
            active = m.primary;
        else if (settings.monitorMode == MonitorMode::Specific)
            active = _wcsicmp(m.device.c_str(), settings.monitorDevice.c_str()) == 0;

        SaverWindow w;
        w.hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kWindowClass, L"DigitalRainScreenSaver", WS_POPUP,
                                 m.rect.left, m.rect.top, m.rect.right - m.rect.left, m.rect.bottom - m.rect.top,
                                 nullptr, nullptr, instance, nullptr);
        if (!w.hwnd) continue;
        if (active) {
            w.view = std::make_unique<MatrixView>(w.hwnd, settings, false, seed + static_cast<unsigned>(i) * 7919u);
            SetWindowLongPtrW(w.hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(w.view.get()));
        }
        ShowWindow(w.hwnd, SW_SHOW);
        UpdateWindow(w.hwnd);
        windows.push_back(std::move(w));
    }

    if (windows.empty()) return 1;
    SetForegroundWindow(windows.front().hwnd);
    SetFocus(windows.front().hwnd);

    g_state.displayOff = false;
    // Find out when the power plan switches the monitor off, to stop drawing meanwhile.
    HPOWERNOTIFY powerNotify = RegisterPowerSettingNotification(windows.front().hwnd, &kGuidConsoleDisplayState,
                                                                DEVICE_NOTIFY_WINDOW_HANDLE);
    if (!powerNotify)
        powerNotify = RegisterPowerSettingNotification(windows.front().hwnd, &kGuidMonitorPowerOn, DEVICE_NOTIFY_WINDOW_HANDLE);

    RunLoop(windows, nullptr);
    if (powerNotify) UnregisterPowerSettingNotification(powerNotify);

    for (auto& w : windows) {
        SetWindowLongPtrW(w.hwnd, GWLP_USERDATA, 0);
        w.view.reset();
        DestroyWindow(w.hwnd);
    }
    if (g_state.quitPosted) PostQuitMessage(0);
    return 0;
}

int RunPreview(HINSTANCE instance, const Settings& settings, HWND parent) {
    if (!IsWindow(parent) || !Graphics::Init() || !RegisterSaverClass(instance)) return 1;

    g_state = SaverState{};
    g_state.running = true;
    g_state.preview = true;
    g_state.startTick = GetTickCount64();

    RECT rc{};
    GetClientRect(parent, &rc);
    std::vector<SaverWindow> windows(1);
    windows[0].hwnd = CreateWindowExW(0, kWindowClass, L"FixSomeBits DigitalRainScreenSaver Preview", WS_CHILD | WS_VISIBLE, 0, 0,
                                      rc.right - rc.left, rc.bottom - rc.top, parent, nullptr, instance, nullptr);
    if (!windows[0].hwnd) return 1;
    windows[0].view = std::make_unique<MatrixView>(windows[0].hwnd, settings, true,
                                                   static_cast<unsigned>(GetTickCount64()));
    SetWindowLongPtrW(windows[0].hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(windows[0].view.get()));

    RunLoop(windows, parent);

    if (IsWindow(windows[0].hwnd)) {
        SetWindowLongPtrW(windows[0].hwnd, GWLP_USERDATA, 0);
        windows[0].view.reset();
        DestroyWindow(windows[0].hwnd);
    }
    return 0;
}
