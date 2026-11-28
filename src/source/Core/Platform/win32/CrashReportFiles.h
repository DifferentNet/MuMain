#pragma once

#include <string>

// Which files the crash dialog (CrashNotice.cpp) may read and send: only a report the game writes
// itself (CrashReportWriter.cpp), whatever the --crash-notice command line names.
namespace Core::Platform::CrashReport::Files
{

// The full path of `path` when it is crash-<name><extension> (extension ".txt" or ".dmp") in the
// CrashReports folder next to the game or in %LOCALAPPDATA%\MuSkynet\CrashReports; empty otherwise.
std::wstring ReportPath(const std::wstring& path, const wchar_t* extension);

} // namespace Core::Platform::CrashReport::Files
