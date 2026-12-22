// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.

#include "i18n.h"

#include <windows.h>

namespace {

struct LanguageDef {
    const wchar_t* code;
    const wchar_t* name;
    WORD primaryLang;
    const wchar_t* const* strings;
};

#include "i18n_table.inc"

constexpr int kLanguageCount = static_cast<int>(sizeof(kLanguages) / sizeof(kLanguages[0]));

int IndexOf(const wchar_t* code) {
    for (int i = 0; i < kLanguageCount; ++i)
        if (_wcsicmp(kLanguages[i].code, code) == 0) return i;
    return -1;
}

int g_current = IndexOf(L"en");

int SystemLanguageIndex() {
    const WORD primary = PRIMARYLANGID(GetUserDefaultUILanguage());
    for (int i = 0; i < kLanguageCount; ++i)
        if (kLanguages[i].primaryLang == primary) return i;
    return IndexOf(L"en");
}

} // namespace

namespace i18n {

void SetLanguage(const std::wstring& code) {
    const int index = IndexOf(code.c_str());
    g_current = index >= 0 ? index : SystemLanguageIndex();
}

const wchar_t* Tr(StringId id) {
    if (id < 0 || id >= S_COUNT) return L"";
    return kLanguages[g_current].strings[id];
}

int LanguageCount() { return kLanguageCount; }
const wchar_t* LanguageCode(int index) { return kLanguages[index].code; }
const wchar_t* LanguageName(int index) { return kLanguages[index].name; }

} // namespace i18n
