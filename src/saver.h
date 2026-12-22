// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.

#pragma once

#include <windows.h>
#include <string>
#include <vector>

#include "settings.h"

struct MonitorInfo {
    HMONITOR handle = nullptr;
    RECT rect{};
    bool primary = false;
    std::wstring device; // e.g. \\.\DISPLAY1
};

std::vector<MonitorInfo> EnumerateMonitors();

// Full-screen screen saver on the configured monitors. Returns when the user moves the
// mouse, presses a key etc. isTest = started from the settings dialog.
int RunScreenSaver(HINSTANCE instance, const Settings& settings, bool isTest);

// Small preview inside the "Screen Saver Settings" dialog (/p <hwnd>).
int RunPreview(HINSTANCE instance, const Settings& settings, HWND parent);
