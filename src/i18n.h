// SPDX-License-Identifier: GPL-3.0-or-later
// DigitalRainScreenSaver - Copyright (c) 2026 Markus Debus
// See LICENSE and NOTICE for details.
//
// Translations of the settings dialog (the texts shown by the screen saver are not translated).

#pragma once

#include <string>

#include "i18n_ids.inc"

namespace i18n {

// Selects the language: language code ("de", "fr", ...) or empty for the system language.
void SetLanguage(const std::wstring& code);

// Text in the current language.
const wchar_t* Tr(StringId id);

// Available languages (index 0 .. LanguageCount()-1)
int LanguageCount();
const wchar_t* LanguageCode(int index);
const wchar_t* LanguageName(int index); // native name, e.g. "Deutsch"

} // namespace i18n
