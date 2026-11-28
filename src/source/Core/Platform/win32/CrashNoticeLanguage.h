#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The language of the crash dialog's windows (CrashNotice.cpp): the one chosen in the game's Options, else the first
// of Windows' display languages the dialog has texts in, else English.
namespace Core::Platform::CrashReport::Notice::Language
{

// The game's languages (Options -> Language) and Romanian, which the game's menu doesn't have but many players
// from Moldova read.
enum class Code
{
    English,
    German,
    Spanish,
    Indonesian,
    Japanese,
    Polish,
    Portuguese,
    Russian,
    Tagalog,
    Ukrainian,
    ChineseTraditional,
    Romanian,
    Count,  // not a language: how many there are
};
inline constexpr std::size_t kCount = static_cast<std::size_t>(Code::Count);

// As config.ini and the test log write it: "en", "zh-TW", "ro".
std::string_view Name(Code code);

// The language of one tag ("ru", "ro-MD", "pt-BR", "zh-Hant-TW", "fil-PH"), none when the dialog has no texts in it.
// "ro", "ro-*" and the old "mo" are Romanian; otherwise as the game's first visit to /play reads a tag
// (Core/Platform/FirstVisitLocale.h GameLocaleForTag).
std::optional<Code> ForTag(std::wstring_view tag);

// configLocale: [UI] Locale of config.ini, empty when there is none. It decides unless it is "en", which the game
// ships with (so the player may never have chosen it), or a language without texts. Then the first of
// windowsLanguages (most wanted first) with texts decides, else English.
Code Pick(std::wstring_view configLocale, const std::vector<std::wstring>& windowsLanguages);

// [UI] Locale of the config.ini next to the game, empty when there is none. Read on its own: the dialog doesn't
// start the game's settings.
std::wstring ConfigLocale();

// This user's Windows display languages, most wanted first ("ru-RU", "en-US").
std::vector<std::wstring> WindowsLanguages();

} // namespace Core::Platform::CrashReport::Notice::Language
