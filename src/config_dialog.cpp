// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.

#include "config_dialog.h"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#include <array>
#include <initializer_list>
#include <string>
#include <vector>

#include "i18n.h"
#include "resource.h"
#include "saver.h"
#include "settings.h"

namespace {

struct DialogState {
    HINSTANCE instance = nullptr;
    Settings settings;
    std::vector<MonitorInfo> monitors;
    HBRUSH swatchBrush = nullptr;
    COLORREF customColors[16] = {};
    HWND tooltip = nullptr;
};

static_assert(S_COLOR_CUSTOM - S_COLOR_0 == 9, "nine color presets expected");

// Static texts of the dialog
struct TextDef {
    int id;
    StringId text;
};

const TextDef kTexts[] = {
    {IDC_GRP_APPEARANCE, S_GRP_APPEARANCE}, {IDC_LBL_COLOR, S_LBL_COLOR},       {IDC_COLOR_CUSTOM, S_BTN_PICK},
    {IDC_LBL_CHARS, S_LBL_CHARS},           {IDC_MIRRORED, S_CHK_MIRRORED},     {IDC_BRIGHT_HEADS, S_CHK_BRIGHT},
    {IDC_LBL_SIZE, S_LBL_SIZE},             {IDC_GRP_ANIM, S_GRP_ANIM},         {IDC_LBL_SPEED, S_LBL_SPEED},
    {IDC_LBL_DENSITY, S_LBL_DENSITY},       {IDC_LBL_TRAIL, S_LBL_TRAIL},       {IDC_LBL_CHANGES, S_LBL_CHANGES},
    {IDC_GRP_LANGUAGE, S_GRP_LANGUAGE},     {IDC_LBL_MONITOR, S_LBL_MONITOR}, {IDC_GRP_FALLING, S_GRP_FALLING},
    {IDC_MSG_ENABLE, S_CHK_SHOW},           {IDC_MSG_TEMPLATES, S_BTN_TEMPLATES}, {IDC_LBL_MSG_FREQ, S_LBL_FREQ},
    {IDC_HINT_FALLING, S_HINT_FALLING},     {IDC_GRP_LARGE, S_GRP_LARGE},       {IDC_LARGE_ENABLE, S_CHK_SHOW},
    {IDC_LARGE_TEMPLATES, S_BTN_TEMPLATES}, {IDC_LBL_LARGE_FREQ, S_LBL_FREQ},   {IDC_LBL_LARGE_DUR, S_LBL_DUR},
    {IDC_HINT_LARGE, S_HINT_LARGE},         {IDC_DEFAULTS, S_BTN_DEFAULTS},     {IDC_TEST, S_BTN_TEST},
    {IDOK, S_BTN_OK},                       {IDCANCEL, S_BTN_CANCEL},
    {IDC_BOLD, S_CHK_BOLD},                 {IDC_LBL_GLOW, S_LBL_GLOW},         {IDC_GRP_EFFECTS, S_GRP_EFFECTS},
    {IDC_FX_GRADIENT, S_CHK_GRADIENT},      {IDC_FX_AFTERGLOW, S_CHK_AFTERGLOW}, {IDC_FX_DEPTH, S_CHK_DEPTH},
    {IDC_FX_GLINTS, S_CHK_GLINTS},          {IDC_FX_GRAIN, S_CHK_GRAIN},        {IDC_FX_SMOOTH, S_CHK_SMOOTH},
};

// Tool tips (label and control share the same tip)
const TextDef kTips[] = {
    {IDC_LBL_COLOR, S_TT_COLOR},         {IDC_COLOR_PRESET, S_TT_COLOR},     {IDC_COLOR_CUSTOM, S_TT_PICK},
    {IDC_LBL_CHARS, S_TT_CHARS},         {IDC_CHARSET, S_TT_CHARS},          {IDC_MIRRORED, S_TT_MIRRORED},
    {IDC_BRIGHT_HEADS, S_TT_BRIGHT},     {IDC_LBL_SIZE, S_TT_SIZE},          {IDC_CHARSIZE, S_TT_SIZE},
    {IDC_LBL_SPEED, S_TT_SPEED},         {IDC_SPEED, S_TT_SPEED},            {IDC_LBL_DENSITY, S_TT_DENSITY},
    {IDC_DENSITY, S_TT_DENSITY},         {IDC_LBL_TRAIL, S_TT_TRAIL},        {IDC_TRAIL, S_TT_TRAIL},
    {IDC_LBL_CHANGES, S_TT_CHANGES},     {IDC_MUTATION, S_TT_CHANGES},       {IDC_MONITOR, S_TT_MONITOR},
    {IDC_LBL_MONITOR, S_TT_MONITOR},     {IDC_LANGUAGE, S_TT_LANGUAGE},      {IDC_MSG_ENABLE, S_TT_SHOW_FALLING},
    {IDC_MSG_TEMPLATES, S_TT_TEMPLATES}, {IDC_LBL_MSG_FREQ, S_TT_FREQ_FALLING}, {IDC_MSG_FREQ, S_TT_FREQ_FALLING},
    {IDC_LARGE_ENABLE, S_TT_SHOW_LARGE}, {IDC_LARGE_TEMPLATES, S_TT_TEMPLATES}, {IDC_LBL_LARGE_FREQ, S_TT_FREQ_LARGE},
    {IDC_LARGE_FREQ, S_TT_FREQ_LARGE},   {IDC_LBL_LARGE_DUR, S_TT_DUR},      {IDC_LARGE_DUR, S_TT_DUR},
    {IDC_DEFAULTS, S_TT_DEFAULTS},       {IDC_TEST, S_TT_TEST},
    {IDC_BOLD, S_TT_BOLD},               {IDC_LBL_GLOW, S_TT_GLOW},          {IDC_GLOW, S_TT_GLOW},
    {IDC_FX_GRADIENT, S_TT_GRADIENT},    {IDC_FX_AFTERGLOW, S_TT_AFTERGLOW}, {IDC_FX_DEPTH, S_TT_DEPTH},
    {IDC_FX_GLINTS, S_TT_GLINTS},        {IDC_FX_GRAIN, S_TT_GRAIN},         {IDC_FX_SMOOTH, S_TT_SMOOTH},
};

struct SliderDef {
    int id;
    int valueId;
    int minValue;
    int maxValue;
};

const SliderDef kSliders[] = {
    {IDC_CHARSIZE, IDC_CHARSIZE_VAL, 10, 48},     {IDC_SPEED, IDC_SPEED_VAL, 1, kSpeedLevels},
    {IDC_DENSITY, IDC_DENSITY_VAL, 1, 10}, {IDC_TRAIL, IDC_TRAIL_VAL, 1, 10},
    {IDC_MUTATION, IDC_MUTATION_VAL, 0, 10}, {IDC_MSG_FREQ, IDC_MSG_FREQ_VAL, 1, kFrequencyLevels},
    {IDC_LARGE_FREQ, IDC_LARGE_FREQ_VAL, 1, kFrequencyLevels},
    {IDC_LARGE_DUR, IDC_LARGE_DUR_VAL, kMinLargeDuration, kMaxLargeDuration},
    {IDC_GLOW, IDC_GLOW_VAL, 0, 10},
};

// Effect check boxes and the corresponding settings
struct EffectDef {
    int id;
    bool Settings::*value;
};

const EffectDef kEffects[] = {
    {IDC_BOLD, &Settings::boldChars},          {IDC_FX_GRADIENT, &Settings::colorGradient},
    {IDC_FX_AFTERGLOW, &Settings::afterglow},  {IDC_FX_DEPTH, &Settings::depthLayers},
    {IDC_FX_GLINTS, &Settings::glints},        {IDC_FX_GRAIN, &Settings::filmGrain},
    {IDC_FX_SMOOTH, &Settings::smoothMotion},
};

void SetPerMinuteLabel(HWND dlg, int id, double perMinute) {
    wchar_t buf[32];
    if (perMinute < 9.95)
        swprintf(buf, 32, L"%.1f/min", perMinute);
    else
        swprintf(buf, 32, L"%d/min", static_cast<int>(perMinute + 0.5));
    SetDlgItemTextW(dlg, id, buf);
}

int GetSlider(HWND dlg, int id) { return static_cast<int>(SendDlgItemMessageW(dlg, id, TBM_GETPOS, 0, 0)); }

void SetSlider(HWND dlg, int id, int value) { SendDlgItemMessageW(dlg, id, TBM_SETPOS, TRUE, value); }

void UpdateSliderLabels(HWND dlg) {
    for (const auto& s : kSliders) SetDlgItemInt(dlg, s.valueId, GetSlider(dlg, s.id), FALSE);

    // Message frequencies are shown as messages per minute, the duration in seconds.
    SetPerMinuteLabel(dlg, IDC_MSG_FREQ_VAL, MessagesPerMinute(GetSlider(dlg, IDC_MSG_FREQ)));
    SetPerMinuteLabel(dlg, IDC_LARGE_FREQ_VAL, LargeMessagesPerMinute(GetSlider(dlg, IDC_LARGE_FREQ)));
    wchar_t buf[32];
    swprintf(buf, 32, L"%d s", GetSlider(dlg, IDC_LARGE_DUR));
    SetDlgItemTextW(dlg, IDC_LARGE_DUR_VAL, buf);
}

void UpdateSwatch(HWND dlg, DialogState* st) {
    const int preset = static_cast<int>(SendDlgItemMessageW(dlg, IDC_COLOR_PRESET, CB_GETCURSEL, 0, 0));
    const COLORREF color = (preset >= 0 && preset < kColorPresetCount) ? kColorPresets[preset].color
                                                                       : st->settings.customColor;
    if (st->swatchBrush) DeleteObject(st->swatchBrush);
    st->swatchBrush = CreateSolidBrush(color);
    InvalidateRect(GetDlgItem(dlg, IDC_COLOR_SWATCH), nullptr, TRUE);
}

void UpdateMessageGroup(HWND dlg, int enableId, int onFirst, int editFirst, std::initializer_list<int> others) {
    const bool enabled = IsDlgButtonChecked(dlg, enableId) == BST_CHECKED;
    for (int id : others) EnableWindow(GetDlgItem(dlg, id), enabled);
    for (int i = 0; i < kMaxMessages; ++i) {
        EnableWindow(GetDlgItem(dlg, onFirst + i), enabled);
        const bool on = IsDlgButtonChecked(dlg, onFirst + i) == BST_CHECKED;
        EnableWindow(GetDlgItem(dlg, editFirst + i), enabled && on);
    }
}

void UpdateMessageControls(HWND dlg) {
    UpdateMessageGroup(dlg, IDC_MSG_ENABLE, IDC_MSG_ON_FIRST, IDC_MSG_FIRST, {IDC_MSG_FREQ, IDC_MSG_TEMPLATES});
    UpdateMessageGroup(dlg, IDC_LARGE_ENABLE, IDC_LARGE_ON_FIRST, IDC_LARGE_FIRST,
                       {IDC_LARGE_FREQ, IDC_LARGE_DUR, IDC_LARGE_TEMPLATES});
}

void FillTexts(HWND dlg, int onFirst, int editFirst, const std::array<std::wstring, kMaxMessages>& texts,
               const std::array<bool, kMaxMessages>& on) {
    for (int i = 0; i < kMaxMessages; ++i) {
        SetDlgItemTextW(dlg, editFirst + i, texts[i].c_str());
        CheckDlgButton(dlg, onFirst + i, on[i] ? BST_CHECKED : BST_UNCHECKED);
    }
}

void ReadTexts(HWND dlg, int onFirst, int editFirst, std::array<std::wstring, kMaxMessages>& texts,
               std::array<bool, kMaxMessages>& on) {
    for (int i = 0; i < kMaxMessages; ++i) {
        wchar_t buf[kMaxMessageLength + 1] = {};
        GetDlgItemTextW(dlg, editFirst + i, buf, kMaxMessageLength + 1);
        texts[i] = buf;
        on[i] = IsDlgButtonChecked(dlg, onFirst + i) == BST_CHECKED;
    }
}

std::wstring MonitorLabel(const MonitorInfo& m) {
    // \\.\DISPLAY2 -> "Display 2"
    std::wstring number;
    for (wchar_t ch : m.device)
        if (ch >= L'0' && ch <= L'9') number += ch;
    wchar_t buf[160];
    swprintf(buf, 160, L"%ls %ls: %ld x %ld", i18n::Tr(S_DISPLAY_WORD), number.empty() ? L"?" : number.c_str(),
             m.rect.right - m.rect.left, m.rect.bottom - m.rect.top);
    std::wstring label = buf;
    if (m.primary) label += std::wstring(L" (") + i18n::Tr(S_PRIMARY_MARK) + L")";
    return label;
}

void FillControls(HWND dlg, DialogState* st) {
    const Settings& s = st->settings;

    SendDlgItemMessageW(dlg, IDC_COLOR_PRESET, CB_SETCURSEL, s.colorPreset, 0);
    SendDlgItemMessageW(dlg, IDC_CHARSET, CB_SETCURSEL, static_cast<int>(s.charSet), 0);
    CheckDlgButton(dlg, IDC_MIRRORED, s.mirrored ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dlg, IDC_BRIGHT_HEADS, s.brightHeads ? BST_CHECKED : BST_UNCHECKED);

    SetSlider(dlg, IDC_CHARSIZE, s.charSize);
    SetSlider(dlg, IDC_SPEED, s.speed);
    SetSlider(dlg, IDC_DENSITY, s.density);
    SetSlider(dlg, IDC_TRAIL, s.trailLength);
    SetSlider(dlg, IDC_MUTATION, s.mutation);
    SetSlider(dlg, IDC_MSG_FREQ, s.messageFrequency);
    SetSlider(dlg, IDC_LARGE_FREQ, s.largeFrequency);
    SetSlider(dlg, IDC_LARGE_DUR, s.largeDuration);
    SetSlider(dlg, IDC_GLOW, s.glow);
    for (const auto& e : kEffects) CheckDlgButton(dlg, e.id, (s.*e.value) ? BST_CHECKED : BST_UNCHECKED);

    int monitorSel = 0;
    if (s.monitorMode == MonitorMode::Primary) monitorSel = 1;
    if (s.monitorMode == MonitorMode::Specific) {
        monitorSel = 1; // device not connected any more -> primary
        for (size_t i = 0; i < st->monitors.size(); ++i)
            if (_wcsicmp(st->monitors[i].device.c_str(), s.monitorDevice.c_str()) == 0)
                monitorSel = static_cast<int>(i) + 2;
    }
    SendDlgItemMessageW(dlg, IDC_MONITOR, CB_SETCURSEL, monitorSel, 0);

    int langSel = 0;
    for (int i = 0; i < i18n::LanguageCount(); ++i)
        if (_wcsicmp(i18n::LanguageCode(i), s.language.c_str()) == 0) langSel = i + 1;
    SendDlgItemMessageW(dlg, IDC_LANGUAGE, CB_SETCURSEL, langSel, 0);

    CheckDlgButton(dlg, IDC_MSG_ENABLE, s.messagesEnabled ? BST_CHECKED : BST_UNCHECKED);
    FillTexts(dlg, IDC_MSG_ON_FIRST, IDC_MSG_FIRST, s.messages, s.messageOn);
    CheckDlgButton(dlg, IDC_LARGE_ENABLE, s.largeEnabled ? BST_CHECKED : BST_UNCHECKED);
    FillTexts(dlg, IDC_LARGE_ON_FIRST, IDC_LARGE_FIRST, s.largeMessages, s.largeOn);

    UpdateSliderLabels(dlg);
    UpdateSwatch(dlg, st);
    UpdateMessageControls(dlg);
}

Settings ReadControls(HWND dlg, const DialogState* st) {
    Settings s = st->settings;

    s.colorPreset = static_cast<int>(SendDlgItemMessageW(dlg, IDC_COLOR_PRESET, CB_GETCURSEL, 0, 0));
    s.charSet = static_cast<CharSet>(SendDlgItemMessageW(dlg, IDC_CHARSET, CB_GETCURSEL, 0, 0));
    s.mirrored = IsDlgButtonChecked(dlg, IDC_MIRRORED) == BST_CHECKED;
    s.brightHeads = IsDlgButtonChecked(dlg, IDC_BRIGHT_HEADS) == BST_CHECKED;

    s.charSize = GetSlider(dlg, IDC_CHARSIZE);
    s.speed = GetSlider(dlg, IDC_SPEED);
    s.density = GetSlider(dlg, IDC_DENSITY);
    s.trailLength = GetSlider(dlg, IDC_TRAIL);
    s.mutation = GetSlider(dlg, IDC_MUTATION);
    s.messageFrequency = GetSlider(dlg, IDC_MSG_FREQ);
    s.largeFrequency = GetSlider(dlg, IDC_LARGE_FREQ);
    s.largeDuration = GetSlider(dlg, IDC_LARGE_DUR);
    s.glow = GetSlider(dlg, IDC_GLOW);
    for (const auto& e : kEffects) s.*e.value = IsDlgButtonChecked(dlg, e.id) == BST_CHECKED;

    const int monitorSel = static_cast<int>(SendDlgItemMessageW(dlg, IDC_MONITOR, CB_GETCURSEL, 0, 0));
    if (monitorSel <= 0) {
        s.monitorMode = MonitorMode::All;
        s.monitorDevice.clear();
    } else if (monitorSel == 1) {
        s.monitorMode = MonitorMode::Primary;
        s.monitorDevice.clear();
    } else if (monitorSel - 2 < static_cast<int>(st->monitors.size())) {
        s.monitorMode = MonitorMode::Specific;
        s.monitorDevice = st->monitors[monitorSel - 2].device;
    }

    const int langSel = static_cast<int>(SendDlgItemMessageW(dlg, IDC_LANGUAGE, CB_GETCURSEL, 0, 0));
    s.language = (langSel > 0 && langSel <= i18n::LanguageCount()) ? i18n::LanguageCode(langSel - 1) : L"";

    s.messagesEnabled = IsDlgButtonChecked(dlg, IDC_MSG_ENABLE) == BST_CHECKED;
    ReadTexts(dlg, IDC_MSG_ON_FIRST, IDC_MSG_FIRST, s.messages, s.messageOn);
    s.largeEnabled = IsDlgButtonChecked(dlg, IDC_LARGE_ENABLE) == BST_CHECKED;
    ReadTexts(dlg, IDC_LARGE_ON_FIRST, IDC_LARGE_FIRST, s.largeMessages, s.largeOn);
    s.Clamp();
    return s;
}

// Refills a combo box with new texts and keeps the selection.
void RefillCombo(HWND dlg, int id, const std::vector<std::wstring>& items) {
    HWND combo = GetDlgItem(dlg, id);
    const LRESULT sel = SendMessageW(combo, CB_GETCURSEL, 0, 0);
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto& item : items) SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    if (sel != CB_ERR) SendMessageW(combo, CB_SETCURSEL, sel, 0);
}

void AddTooltip(HWND dlg, DialogState* st, int id, StringId text) {
    HWND ctrl = GetDlgItem(dlg, id);
    if (!st->tooltip || !ctrl) return;
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = dlg;
    ti.uId = reinterpret_cast<UINT_PTR>(ctrl);
    ti.lpszText = const_cast<LPWSTR>(i18n::Tr(text));
    TOOLINFOW existing = ti;
    existing.lpszText = nullptr;
    if (SendMessageW(st->tooltip, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&existing)))
        SendMessageW(st->tooltip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
    else
        SendMessageW(st->tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
}

// Sets all texts, combo box entries and tool tips in the current language.
void ApplyLanguage(HWND dlg, DialogState* st) {
    SetWindowTextW(dlg, i18n::Tr(S_CAPTION));
    for (const auto& t : kTexts) SetDlgItemTextW(dlg, t.id, i18n::Tr(t.text));

    std::vector<std::wstring> items;
    for (int i = 0; i <= kColorPresetCount; ++i) items.emplace_back(i18n::Tr(static_cast<StringId>(S_COLOR_0 + i)));
    RefillCombo(dlg, IDC_COLOR_PRESET, items);

    items.clear();
    for (int i = 0; i < static_cast<int>(CharSet::Count); ++i) items.emplace_back(i18n::Tr(static_cast<StringId>(S_CS_0 + i)));
    RefillCombo(dlg, IDC_CHARSET, items);

    items.clear();
    items.emplace_back(i18n::Tr(S_ALL_MONITORS));
    items.emplace_back(i18n::Tr(S_PRIMARY_ONLY));
    for (const auto& m : st->monitors) items.push_back(MonitorLabel(m));
    RefillCombo(dlg, IDC_MONITOR, items);

    items.clear();
    items.emplace_back(i18n::Tr(S_LANG_AUTO));
    for (int i = 0; i < i18n::LanguageCount(); ++i) items.emplace_back(i18n::LanguageName(i));
    RefillCombo(dlg, IDC_LANGUAGE, items);

    wchar_t version[200];
    swprintf(version, 200, L"%ls %ls - (c) 2026 Markus Debus - GPL-3.0-or-later - %ls", i18n::Tr(S_VERSION),
             FSBM_VERSION_DISPLAY, i18n::Tr(S_NO_WARRANTY));
    SetDlgItemTextW(dlg, IDC_VERSION, version);

    // Show the full entries in the drop-down lists, even if the closed combo box is narrower.
    for (int id : {IDC_COLOR_PRESET, IDC_CHARSET, IDC_MONITOR, IDC_LANGUAGE}) {
        RECT rc{0, 0, 200, 0};
        MapDialogRect(dlg, &rc);
        SendDlgItemMessageW(dlg, id, CB_SETDROPPEDWIDTH, rc.right, 0);
    }

    for (const auto& t : kTips) AddTooltip(dlg, st, t.id, t.text);
    for (int i = 0; i < kMaxMessages; ++i) {
        AddTooltip(dlg, st, IDC_MSG_ON_FIRST + i, S_TT_ROW_ON);
        AddTooltip(dlg, st, IDC_LARGE_ON_FIRST + i, S_TT_ROW_ON);
        AddTooltip(dlg, st, IDC_MSG_FIRST + i, S_TT_EDIT);
        AddTooltip(dlg, st, IDC_LARGE_FIRST + i, S_TT_EDIT);
    }
    // Group boxes and labels do not always repaint fully after a text change.
    RedrawWindow(dlg, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void InitControls(HWND dlg, DialogState* st) {
    st->tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                  CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, dlg, nullptr,
                                  st->instance, nullptr);
    if (st->tooltip) {
        SendMessageW(st->tooltip, TTM_SETMAXTIPWIDTH, 0, 320);
        SendMessageW(st->tooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 15000);
    }
    ApplyLanguage(dlg, st);

    for (const auto& s : kSliders) {
        SendDlgItemMessageW(dlg, s.id, TBM_SETRANGE, TRUE, MAKELPARAM(s.minValue, s.maxValue));
        SendDlgItemMessageW(dlg, s.id, TBM_SETPAGESIZE, 0, s.maxValue - s.minValue > 10 ? 3 : 1);
    }

    for (int i = 0; i < kMaxMessages; ++i) {
        SendDlgItemMessageW(dlg, IDC_MSG_FIRST + i, EM_LIMITTEXT, kMaxMessageLength, 0);
        SendDlgItemMessageW(dlg, IDC_LARGE_FIRST + i, EM_LIMITTEXT, kMaxMessageLength, 0);
    }

    // Seed the custom colors of the color picker with the presets.
    for (int i = 0; i < kColorPresetCount && i < 16; ++i) st->customColors[i] = kColorPresets[i].color;
}

void ChooseCustomColor(HWND dlg, DialogState* st) {
    const int preset = static_cast<int>(SendDlgItemMessageW(dlg, IDC_COLOR_PRESET, CB_GETCURSEL, 0, 0));
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = dlg;
    cc.rgbResult = (preset >= 0 && preset < kColorPresetCount) ? kColorPresets[preset].color : st->settings.customColor;
    cc.lpCustColors = st->customColors;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT | CC_ANYCOLOR;
    if (ChooseColorW(&cc)) {
        st->settings.customColor = cc.rgbResult;
        SendDlgItemMessageW(dlg, IDC_COLOR_PRESET, CB_SETCURSEL, kColorPresetCount, 0);
        UpdateSwatch(dlg, st);
    }
}

INT_PTR CALLBACK ConfigDlgProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<DialogState*>(GetWindowLongPtrW(dlg, DWLP_USER));

    switch (msg) {
    case WM_INITDIALOG: {
        st = reinterpret_cast<DialogState*>(lp);
        SetWindowLongPtrW(dlg, DWLP_USER, reinterpret_cast<LONG_PTR>(st));
        HICON icon = LoadIconW(st->instance, MAKEINTRESOURCEW(IDI_APPICON));
        SendMessageW(dlg, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
        SendMessageW(dlg, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
        InitControls(dlg, st);
        FillControls(dlg, st);
        return TRUE;
    }

    case WM_NOTIFY: {
        const auto* hdr = reinterpret_cast<const NMHDR*>(lp);
        if (hdr->idFrom == IDC_LINKS && (hdr->code == NM_CLICK || hdr->code == NM_RETURN)) {
            ShellExecuteW(dlg, L"open", reinterpret_cast<const NMLINK*>(lp)->item.szUrl, nullptr, nullptr, SW_SHOWNORMAL);
            return TRUE;
        }
        break;
    }

    case WM_HSCROLL:
        UpdateSliderLabels(dlg);
        return TRUE;

    case WM_CTLCOLORSTATIC:
        if (st && reinterpret_cast<HWND>(lp) == GetDlgItem(dlg, IDC_COLOR_SWATCH) && st->swatchBrush)
            return reinterpret_cast<INT_PTR>(st->swatchBrush);
        break;

    case WM_COMMAND:
        if ((LOWORD(wp) >= IDC_MSG_ON_FIRST && LOWORD(wp) < IDC_MSG_ON_FIRST + kMaxMessages) ||
            (LOWORD(wp) >= IDC_LARGE_ON_FIRST && LOWORD(wp) < IDC_LARGE_ON_FIRST + kMaxMessages)) {
            UpdateMessageControls(dlg);
            return TRUE;
        }
        switch (LOWORD(wp)) {
        case IDC_COLOR_PRESET:
            if (HIWORD(wp) == CBN_SELCHANGE) UpdateSwatch(dlg, st);
            return TRUE;
        case IDC_COLOR_CUSTOM:
            ChooseCustomColor(dlg, st);
            return TRUE;
        case IDC_LANGUAGE:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                const Settings current = ReadControls(dlg, st);
                i18n::SetLanguage(current.language);
                ApplyLanguage(dlg, st);
                UpdateSliderLabels(dlg);
                UpdateSwatch(dlg, st);
                UpdateMessageControls(dlg);
            }
            return TRUE;
        case IDC_MSG_ENABLE:
        case IDC_LARGE_ENABLE:
            UpdateMessageControls(dlg);
            return TRUE;
        case IDC_MSG_TEMPLATES:
        case IDC_LARGE_TEMPLATES: {
            const bool large = LOWORD(wp) == IDC_LARGE_TEMPLATES;
            if (MessageBoxW(dlg, i18n::Tr(S_CONFIRM_TEMPLATES), L"DigitalRainScreenSaver",
                            MB_YESNO | MB_ICONQUESTION) == IDYES) {
                Settings t; // a fresh Settings object holds the templates
                if (large)
                    FillTexts(dlg, IDC_LARGE_ON_FIRST, IDC_LARGE_FIRST, t.largeMessages, t.largeOn);
                else
                    FillTexts(dlg, IDC_MSG_ON_FIRST, IDC_MSG_FIRST, t.messages, t.messageOn);
                UpdateMessageControls(dlg);
            }
            return TRUE;
        }
        case IDC_DEFAULTS: {
            // Keep the message texts - only reset the other options.
            const Settings current = ReadControls(dlg, st);
            st->settings.ResetToDefaults();
            st->settings.messages = current.messages;
            st->settings.messageOn = current.messageOn;
            st->settings.largeMessages = current.largeMessages;
            st->settings.largeOn = current.largeOn;
            st->settings.language = current.language;
            FillControls(dlg, st);
            return TRUE;
        }
        case IDC_TEST: {
            const Settings test = ReadControls(dlg, st);
            ShowWindow(dlg, SW_HIDE);
            RunScreenSaver(st->instance, test, true);
            ShowWindow(dlg, SW_SHOW);
            SetForegroundWindow(dlg);
            return TRUE;
        }
        case IDOK:
            st->settings = ReadControls(dlg, st);
            st->settings.Save();
            EndDialog(dlg, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;

    case WM_DESTROY:
        if (st && st->swatchBrush) {
            DeleteObject(st->swatchBrush);
            st->swatchBrush = nullptr;
        }
        break;
    }
    return FALSE;
}

} // namespace

int ShowConfigDialog(HINSTANCE instance, HWND parent) {
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES | ICC_LINK_CLASS};
    InitCommonControlsEx(&icc);

    DialogState state;
    state.instance = instance;
    state.settings.Load();
    state.monitors = EnumerateMonitors();
    i18n::SetLanguage(state.settings.language);

    const INT_PTR r = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_CONFIG), parent, ConfigDlgProc,
                                      reinterpret_cast<LPARAM>(&state));
    return r == IDOK ? 0 : 1;
}
