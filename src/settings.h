// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.

#pragma once

#include <windows.h>
#include <array>
#include <string>

constexpr int kMaxMessages = 10;
constexpr int kMaxMessageLength = 80;
constexpr int kSpeedLevels = 20;     // speed slider 1..20
constexpr int kFrequencyLevels = 20; // message frequency slider 1..20

// Falling speed in screen heights per second (level 1 = 0.04 ... level 20 = 1.0, exponential).
double SpeedScreensPerSecond(int level);
// Custom messages per minute and monitor (level 1 = 0.5 ... level 20 = 120, exponential).
double MessagesPerMinute(int level);
// Large messages per minute and monitor (level 1 = 0.2 ... level 20 = 12, exponential).
double LargeMessagesPerMinute(int level);
constexpr int kMinLargeDuration = 2, kMaxLargeDuration = 30; // seconds

// Film-themed text templates (editable by the user)
extern const wchar_t* const kTemplateMessages[kMaxMessages];
extern const wchar_t* const kTemplateLargeMessages[kMaxMessages];

enum class CharSet : int {
    Classic = 0,     // half-width katakana + digits + a few symbols (film look)
    Katakana = 1,    // half-width katakana only
    LatinDigits = 2, // A-Z + 0-9
    Binary = 3,      // 0 and 1
    Hex = 4,         // 0-9 A-F
    Count
};

enum class MonitorMode : int {
    All = 0,      // animation on every monitor
    Primary = 1,  // primary monitor only, others black
    Specific = 2  // one selected monitor (by device name), others black
};

struct ColorPreset {
    const wchar_t* name; // English name (the dialog uses the translations from i18n)
    COLORREF color;
};

extern const ColorPreset kColorPresets[];
extern const int kColorPresetCount; // index kColorPresetCount == "Custom"

struct Settings {
    Settings() { LoadTemplates(); LoadLargeTemplates(); }

    int colorPreset = 0;
    COLORREF customColor = RGB(0, 255, 65);
    bool brightHeads = true;
    CharSet charSet = CharSet::Classic;
    bool mirrored = true;
    int charSize = 20;     // 10..48, pixel height on a 1080-line screen (scaled with resolution)
    int speed = 15;        // 1..kSpeedLevels
    int density = 6;       // 1..10
    int trailLength = 5;   // 1..10
    int mutation = 4;      // 0..10 (how often characters change)
    // Visual effects (version 1.4.0)
    int glow = 6;              // 0..10, 0 = off
    bool boldChars = true;
    bool colorGradient = true;
    bool afterglow = true;
    bool depthLayers = true;
    bool glints = true;
    bool filmGrain = true;
    bool smoothMotion = true;
    MonitorMode monitorMode = MonitorMode::All;
    std::wstring monitorDevice; // e.g. \\.\DISPLAY2 (MonitorMode::Specific)
    std::wstring language;      // settings dialog language code, empty = system language
    bool messagesEnabled = true;
    int messageFrequency = 11; // 1..kFrequencyLevels
    std::array<std::wstring, kMaxMessages> messages;          // falling messages
    std::array<bool, kMaxMessages> messageOn{};               // each text can be switched off
    bool largeEnabled = true;
    int largeFrequency = 9;   // 1..kFrequencyLevels
    int largeDuration = 6;    // seconds
    std::array<std::wstring, kMaxMessages> largeMessages;     // large messages across the screen
    std::array<bool, kMaxMessages> largeOn{};

    void LoadTemplates();
    void LoadLargeTemplates();

    COLORREF Color() const;
    void Load();
    void Save() const;
    void ResetToDefaults() { *this = Settings(); }
    void Clamp();
};
