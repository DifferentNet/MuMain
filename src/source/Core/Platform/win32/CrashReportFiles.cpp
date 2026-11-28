#include "Core/Platform/win32/CrashReportFiles.h"

#include <algorithm>
#include <cstddef>

#include <windows.h>

namespace Core::Platform::CrashReport::Files
{
namespace
{

constexpr std::size_t kPathCapacity = MAX_PATH * 2;
// As CrashReportWriter.cpp names them: <folder>\crash-YYYYMMDD-HHMMSS.txt and .dmp.
constexpr wchar_t kFolderName[] = L"CrashReports";
constexpr wchar_t kFallbackParent[] = L"MuSkynet";
constexpr wchar_t kFilePrefix[] = L"crash-";

// Absolute, with "." and ".." resolved and '/' turned into '\'.
std::wstring FullPath(const std::wstring& path)
{
    wchar_t buffer[kPathCapacity] = {};
    const DWORD length = GetFullPathNameW(path.c_str(), static_cast<DWORD>(kPathCapacity), buffer, nullptr);
    if (length == 0 || length >= kPathCapacity)
        return std::wstring();
    return std::wstring(buffer, length);
}

// Short (8.3) names spelled out, so both sides of a comparison look alike; as it was when the
// folder is gone.
std::wstring LongPath(const std::wstring& path)
{
    wchar_t buffer[kPathCapacity] = {};
    const DWORD length = GetLongPathNameW(path.c_str(), buffer, static_cast<DWORD>(kPathCapacity));
    if (length == 0 || length >= kPathCapacity)
        return path;
    return std::wstring(buffer, length);
}

std::wstring ExeFolder()
{
    wchar_t exePath[kPathCapacity] = {};
    const DWORD length = GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(kPathCapacity));
    if (length == 0 || length >= kPathCapacity)
        return std::wstring();
    const std::wstring path(exePath, length);
    const std::size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring LocalAppData()
{
    wchar_t value[kPathCapacity] = {};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", value, static_cast<DWORD>(kPathCapacity));
    if (length == 0 || length >= kPathCapacity)
        return std::wstring();
    return std::wstring(value, length);
}

// Windows paths ignore case.
bool SameFolder(const std::wstring& folder, const std::wstring& expected)
{
    if (folder.empty() || expected.empty())
        return false;
    const std::wstring a = LongPath(folder);
    const std::wstring b = LongPath(FullPath(expected));
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) ==
           CSTR_EQUAL;
}

bool IsReportFolder(const std::wstring& folder)
{
    const std::wstring exeFolder = ExeFolder();
    if (!exeFolder.empty() && SameFolder(folder, exeFolder + L"\\" + kFolderName))
        return true;
    const std::wstring localAppData = LocalAppData();
    return !localAppData.empty() &&
           SameFolder(folder, localAppData + L"\\" + kFallbackParent + L"\\" + kFolderName);
}

bool IsNameCharacter(wchar_t c)
{
    return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'-';
}

// crash-<letters, digits, '-'><extension>: no stream name (':'), no second extension.
bool IsReportName(const std::wstring& name, const wchar_t* extension)
{
    const std::wstring prefix(kFilePrefix);
    const std::wstring suffix(extension);
    if (name.size() <= prefix.size() + suffix.size() || name.compare(0, prefix.size(), prefix) != 0 ||
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0)
        return false;
    return std::all_of(name.begin() + static_cast<std::ptrdiff_t>(prefix.size()),
                       name.end() - static_cast<std::ptrdiff_t>(suffix.size()), IsNameCharacter);
}

} // namespace

std::wstring ReportPath(const std::wstring& path, const wchar_t* extension)
{
    const std::wstring full = FullPath(path);
    const std::size_t slash = full.find_last_of(L'\\');
    if (slash == std::wstring::npos || !IsReportName(full.substr(slash + 1), extension) ||
        !IsReportFolder(full.substr(0, slash)))
        return std::wstring();
    return full;
}

} // namespace Core::Platform::CrashReport::Files
