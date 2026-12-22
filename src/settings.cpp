// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.

#include "settings.h"

#include <algorithm>
#include <cmath>

namespace {

const wchar_t kRegKey[] = L"Software\\fixsomebits\\DigitalRainScreenSaver";

DWORD ReadDword(HKEY key, const wchar_t* name, DWORD def) {
    DWORD value = 0, size = sizeof(value), type = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&value), &size) == ERROR_SUCCESS &&
        type == REG_DWORD)
        return value;
    return def;
}

std::wstring ReadString(HKEY key, const wchar_t* name, const std::wstring& def) {
    DWORD type = 0, size = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS || type != REG_SZ)
        return def;
    std::wstring s(size / sizeof(wchar_t) + 1, L'\0');
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&s[0]), &size) != ERROR_SUCCESS)
        return def;
    s.resize(wcsnlen(s.c_str(), s.size()));
    return s;
}

void WriteDword(HKEY key, const wchar_t* name, DWORD value) {
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
}

void WriteString(HKEY key, const wchar_t* name, const std::wstring& value) {
    RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

// Level <-> value on an exponential scale between lo (level 1) and hi (level n).
double LevelToValue(int level, int levels, double lo, double hi) {
    const double t = static_cast<double>(std::clamp(level, 1, levels) - 1) / (levels - 1);
    return lo * std::pow(hi / lo, t);
}

constexpr double kSpeedMin = 0.04, kSpeedMax = 1.0;  // screen heights per second
constexpr double kFreqMin = 0.5, kFreqMax = 120.0;   // messages per minute

} // namespace

double SpeedScreensPerSecond(int level) { return LevelToValue(level, kSpeedLevels, kSpeedMin, kSpeedMax); }
double MessagesPerMinute(int level) { return LevelToValue(level, kFrequencyLevels, kFreqMin, kFreqMax); }
double LargeMessagesPerMinute(int level) { return LevelToValue(level, kFrequencyLevels, 0.2, 12.0); }

const wchar_t* const kTemplateMessages[kMaxMessages] = {
    L"SYSTEM ONLINE",
    L"DECRYPTING DATA STREAM...",
    L"SIGNAL ACQUIRED",
    L"ACCESS GRANTED",
    L"SYSTEM FAILURE",
    L"REBOOTING REALITY...",
    L"CONNECTION ESTABLISHED",
    L"COMPILING THE UNIVERSE...",
    L"HELLO, WORLD",
    L"FIX SOME BITS",
};

const wchar_t* const kTemplateLargeMessages[kMaxMessages] = {
    L"DIGITAL RAIN",
    L"ACCESS GRANTED",
    L"SYSTEM ONLINE",
    L"DECRYPTING",
    L"SYSTEM FAILURE",
    L"HELLO WORLD",
    L"0xDEADBEEF",
    L"404",
    L"GAME OVER",
    L"FIX SOME BITS",
};

void Settings::LoadTemplates() {
    for (int i = 0; i < kMaxMessages; ++i) {
        messages[i] = kTemplateMessages[i];
        messageOn[i] = true;
    }
}

void Settings::LoadLargeTemplates() {
    for (int i = 0; i < kMaxMessages; ++i) {
        largeMessages[i] = kTemplateLargeMessages[i];
        largeOn[i] = true;
    }
}

const ColorPreset kColorPresets[] = {
    {L"Digital green", RGB(0, 255, 65)},
    {L"Classic green", RGB(32, 194, 14)},
    {L"Cyan", RGB(0, 230, 255)},
    {L"Blue", RGB(40, 110, 255)},
    {L"Red", RGB(255, 40, 40)},
    {L"Amber", RGB(255, 176, 0)},
    {L"Purple", RGB(180, 70, 255)},
    {L"Pink", RGB(255, 80, 200)},
    {L"White", RGB(230, 230, 230)},
};
const int kColorPresetCount = static_cast<int>(sizeof(kColorPresets) / sizeof(kColorPresets[0]));

COLORREF Settings::Color() const {
    if (colorPreset >= 0 && colorPreset < kColorPresetCount) return kColorPresets[colorPreset].color;
    return customColor;
}

void Settings::Clamp() {
    colorPreset = std::clamp(colorPreset, 0, kColorPresetCount);
    if (static_cast<int>(charSet) < 0 || static_cast<int>(charSet) >= static_cast<int>(CharSet::Count))
        charSet = CharSet::Classic;
    charSize = std::clamp(charSize, 10, 48);
    speed = std::clamp(speed, 1, kSpeedLevels);
    density = std::clamp(density, 1, 10);
    trailLength = std::clamp(trailLength, 1, 10);
    mutation = std::clamp(mutation, 0, 10);
    glow = std::clamp(glow, 0, 10);
    if (static_cast<int>(monitorMode) < 0 || static_cast<int>(monitorMode) > 2) monitorMode = MonitorMode::All;
    messageFrequency = std::clamp(messageFrequency, 1, kFrequencyLevels);
    largeFrequency = std::clamp(largeFrequency, 1, kFrequencyLevels);
    largeDuration = std::clamp(largeDuration, kMinLargeDuration, kMaxLargeDuration);
    for (auto& m : messages)
        if (m.size() > static_cast<size_t>(kMaxMessageLength)) m.resize(kMaxMessageLength);
    for (auto& m : largeMessages)
        if (m.size() > static_cast<size_t>(kMaxMessageLength)) m.resize(kMaxMessageLength);
}

void Settings::Load() {
    ResetToDefaults();
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return;

    colorPreset = static_cast<int>(ReadDword(key, L"ColorPreset", colorPreset));
    customColor = ReadDword(key, L"CustomColor", customColor) & 0x00FFFFFF;
    brightHeads = ReadDword(key, L"BrightHeads", brightHeads) != 0;
    charSet = static_cast<CharSet>(ReadDword(key, L"CharSet", static_cast<DWORD>(charSet)));
    mirrored = ReadDword(key, L"Mirrored", mirrored) != 0;
    charSize = static_cast<int>(ReadDword(key, L"CharSize", charSize));
    speed = static_cast<int>(ReadDword(key, L"SpeedLevel", speed));
    density = static_cast<int>(ReadDword(key, L"Density", density));
    trailLength = static_cast<int>(ReadDword(key, L"TrailLength", trailLength));
    mutation = static_cast<int>(ReadDword(key, L"Mutation", mutation));
    glow = static_cast<int>(ReadDword(key, L"Glow", glow));
    boldChars = ReadDword(key, L"BoldCharacters", boldChars) != 0;
    colorGradient = ReadDword(key, L"ColorGradient", colorGradient) != 0;
    afterglow = ReadDword(key, L"Afterglow", afterglow) != 0;
    depthLayers = ReadDword(key, L"DepthLayers", depthLayers) != 0;
    glints = ReadDword(key, L"Glints", glints) != 0;
    filmGrain = ReadDword(key, L"FilmGrain", filmGrain) != 0;
    smoothMotion = ReadDword(key, L"SmoothMotion", smoothMotion) != 0;
    monitorMode = static_cast<MonitorMode>(ReadDword(key, L"MonitorMode", static_cast<DWORD>(monitorMode)));
    monitorDevice = ReadString(key, L"MonitorDevice", L"");
    language = ReadString(key, L"Language", L"");
    messagesEnabled = ReadDword(key, L"MessagesEnabled", messagesEnabled) != 0;
    messageFrequency = static_cast<int>(ReadDword(key, L"MessageRate", messageFrequency));
    for (int i = 0; i < kMaxMessages; ++i) {
        wchar_t name[32];
        wsprintfW(name, L"Message%d", i + 1);
        messages[i] = ReadString(key, name, messages[i]);
        wsprintfW(name, L"Message%dEnabled", i + 1);
        messageOn[i] = ReadDword(key, name, messageOn[i]) != 0;
    }
    largeEnabled = ReadDword(key, L"LargeMessagesEnabled", largeEnabled) != 0;
    largeFrequency = static_cast<int>(ReadDword(key, L"LargeMessageRate", largeFrequency));
    largeDuration = static_cast<int>(ReadDword(key, L"LargeMessageDuration", largeDuration));
    for (int i = 0; i < kMaxMessages; ++i) {
        wchar_t name[32];
        wsprintfW(name, L"LargeMessage%d", i + 1);
        largeMessages[i] = ReadString(key, name, largeMessages[i]);
        wsprintfW(name, L"LargeMessage%dEnabled", i + 1);
        largeOn[i] = ReadDword(key, name, largeOn[i]) != 0;
    }
    RegCloseKey(key);
    Clamp();
}

void Settings::Save() const {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return;
    WriteDword(key, L"ColorPreset", static_cast<DWORD>(colorPreset));
    WriteDword(key, L"CustomColor", customColor);
    WriteDword(key, L"BrightHeads", brightHeads ? 1 : 0);
    WriteDword(key, L"CharSet", static_cast<DWORD>(charSet));
    WriteDword(key, L"Mirrored", mirrored ? 1 : 0);
    WriteDword(key, L"CharSize", static_cast<DWORD>(charSize));
    WriteDword(key, L"SpeedLevel", static_cast<DWORD>(speed));
    WriteDword(key, L"Density", static_cast<DWORD>(density));
    WriteDword(key, L"TrailLength", static_cast<DWORD>(trailLength));
    WriteDword(key, L"Mutation", static_cast<DWORD>(mutation));
    WriteDword(key, L"Glow", static_cast<DWORD>(glow));
    WriteDword(key, L"BoldCharacters", boldChars ? 1 : 0);
    WriteDword(key, L"ColorGradient", colorGradient ? 1 : 0);
    WriteDword(key, L"Afterglow", afterglow ? 1 : 0);
    WriteDword(key, L"DepthLayers", depthLayers ? 1 : 0);
    WriteDword(key, L"Glints", glints ? 1 : 0);
    WriteDword(key, L"FilmGrain", filmGrain ? 1 : 0);
    WriteDword(key, L"SmoothMotion", smoothMotion ? 1 : 0);
    WriteDword(key, L"MonitorMode", static_cast<DWORD>(monitorMode));
    WriteString(key, L"MonitorDevice", monitorDevice);
    WriteString(key, L"Language", language);
    WriteDword(key, L"MessagesEnabled", messagesEnabled ? 1 : 0);
    WriteDword(key, L"MessageRate", static_cast<DWORD>(messageFrequency));
    for (int i = 0; i < kMaxMessages; ++i) {
        wchar_t name[32];
        wsprintfW(name, L"Message%d", i + 1);
        WriteString(key, name, messages[i]);
        wsprintfW(name, L"Message%dEnabled", i + 1);
        WriteDword(key, name, messageOn[i] ? 1 : 0);
    }
    WriteDword(key, L"LargeMessagesEnabled", largeEnabled ? 1 : 0);
    WriteDword(key, L"LargeMessageRate", static_cast<DWORD>(largeFrequency));
    WriteDword(key, L"LargeMessageDuration", static_cast<DWORD>(largeDuration));
    for (int i = 0; i < kMaxMessages; ++i) {
        wchar_t name[32];
        wsprintfW(name, L"LargeMessage%d", i + 1);
        WriteString(key, name, largeMessages[i]);
        wsprintfW(name, L"LargeMessage%dEnabled", i + 1);
        WriteDword(key, name, largeOn[i] ? 1 : 0);
    }
    RegCloseKey(key);
}
