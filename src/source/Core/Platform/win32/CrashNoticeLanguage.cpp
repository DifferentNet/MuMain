#include "Core/Platform/win32/CrashNoticeLanguage.h"

#include <array>
#include <cwctype>

#include <windows.h>

#include "Core/Platform/FirstVisitLocale.h"
#include "Data/GameConfig/GameConfigConstants.h"

namespace Core::Platform::CrashReport::Notice::Language
{
namespace
{

struct Named
{
    Code code;
    std::string_view name;
};

// In the order of Code, so a Code is its own index.
constexpr std::array<Named, kCount> kNames = {{
    {Code::English, "en"},
    {Code::German, "de"},
    {Code::Spanish, "es"},
    {Code::Indonesian, "id"},
    {Code::Japanese, "ja"},
    {Code::Polish, "pl"},
    {Code::Portuguese, "pt"},
    {Code::Russian, "ru"},
    {Code::Tagalog, "tl"},
    {Code::Ukrainian, "uk"},
    {Code::ChineseTraditional, "zh-TW"},
    {Code::Romanian, "ro"},
}};

// A name left out leaves its entry {English, ""}, so this also finds a Code without one.
constexpr bool InCodeOrder()
{
    for (std::size_t i = 0; i < kNames.size(); ++i)
    {
        if (kNames[i].code != static_cast<Code>(i) || kNames[i].name.empty())
            return false;
    }
    return true;
}
static_assert(InCodeOrder(), "kNames must name every Code once, in the order of Code");
// Romanian, and Moldovan as old systems name it.
constexpr std::array<std::wstring_view, 2> kRomanianTags = {L"ro", L"mo"};
// As GameConfig.cpp: next to the game.
constexpr wchar_t kConfigFileName[] = L"config.ini";
constexpr std::size_t kPathCapacity = MAX_PATH * 2;
constexpr DWORD kLocaleCapacity = LOCALE_NAME_MAX_LENGTH;
constexpr char kNotAscii = '?';

// The tag's first part ("ro" of "ro-MD"), lower case.
std::wstring PrimaryTag(std::wstring_view tag)
{
    std::wstring primary(tag.substr(0, tag.find_first_of(L"-_")));
    for (wchar_t& c : primary)
        c = static_cast<wchar_t>(std::towlower(c));
    return primary;
}

bool IsRomanian(std::wstring_view tag)
{
    const std::wstring primary = PrimaryTag(tag);
    for (const std::wstring_view romanian : kRomanianTags)
    {
        if (primary == romanian)
            return true;
    }
    return false;
}

// Language tags are ASCII; anything else matches no language.
std::string Ascii(std::wstring_view text)
{
    std::string ascii;
    ascii.reserve(text.size());
    for (const wchar_t c : text)
        ascii += c < 0x80 ? static_cast<char>(c) : kNotAscii;
    return ascii;
}

std::optional<Code> ForGameLocale(std::string_view locale)
{
    for (const Named& named : kNames)
    {
        if (named.name == locale)
            return named.code;
    }
    return std::nullopt;
}

std::wstring ExeFolder()
{
    wchar_t exePath[kPathCapacity] = {};
    const DWORD length = GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(kPathCapacity));
    if (length == 0 || length >= kPathCapacity)
        return std::wstring();
    const std::wstring path(exePath, length);
    const std::size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
}

// The strings of a list that ends with an empty one (GetUserPreferredUILanguages).
std::vector<std::wstring> SplitMultiString(const std::wstring& list)
{
    std::vector<std::wstring> strings;
    std::size_t start = 0;
    while (start < list.size() && list[start] != L'\0')
    {
        const std::size_t end = list.find(L'\0', start);
        strings.emplace_back(list, start, end == std::wstring::npos ? std::wstring::npos : end - start);
        if (end == std::wstring::npos)
            break;
        start = end + 1;
    }
    return strings;
}

std::vector<std::wstring> PreferredLanguages()
{
    ULONG count = 0;
    ULONG size = 0;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) || size == 0)
        return {};
    std::wstring list(size, L'\0');
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, list.data(), &size))
        return {};
    return SplitMultiString(list);
}

std::vector<std::wstring> DefaultLanguage()
{
    wchar_t name[kLocaleCapacity] = {};
    const LCID locale = MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT);
    if (LCIDToLocaleName(locale, name, static_cast<int>(kLocaleCapacity), 0) <= 0)
        return {};
    return {name};
}

} // namespace

std::string_view Name(Code code)
{
    const auto index = static_cast<std::size_t>(code);
    return index < kNames.size() ? kNames[index].name : kNames[0].name;
}

std::optional<Code> ForTag(std::wstring_view tag)
{
    if (IsRomanian(tag))
        return Code::Romanian;
    return ForGameLocale(GameLocaleForTag(Ascii(tag)));
}

Code Pick(std::wstring_view configLocale, const std::vector<std::wstring>& windowsLanguages)
{
    if (const std::optional<Code> chosen = ForTag(configLocale); chosen && *chosen != Code::English)
        return *chosen;
    for (const std::wstring& tag : windowsLanguages)
    {
        if (const std::optional<Code> language = ForTag(tag))
            return *language;
    }
    return Code::English;
}

std::wstring ConfigLocale()
{
    const std::wstring folder = ExeFolder();
    if (folder.empty())
        return std::wstring();
    const std::wstring path = folder + kConfigFileName;
    wchar_t value[kLocaleCapacity] = {};
    GetPrivateProfileStringW(CfgSections::CfgSectionUI, CfgKeys::CfgKeyUILocale, L"", value, kLocaleCapacity,
                             path.c_str());
    return value;
}

std::vector<std::wstring> WindowsLanguages()
{
    std::vector<std::wstring> languages = PreferredLanguages();
    return languages.empty() ? DefaultLanguage() : languages;
}

} // namespace Core::Platform::CrashReport::Notice::Language
