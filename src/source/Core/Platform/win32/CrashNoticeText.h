#pragma once

#include <string>

#include "Core/Platform/win32/CrashReportUpload.h"

// The texts of the crash dialog's windows (CrashNotice.cpp), in Russian and English.
namespace Core::Platform::CrashReport::Notice::Text
{

// The report could not be written at all.
std::wstring NotWritten();

// The command line named files that aren't a report the game writes (CrashReportFiles.h).
std::wstring NotFound();

// The first window: what happened, what sending means, what Yes, No and Cancel do.
std::wstring Question(const std::wstring& textPath, const std::wstring& dumpPath, bool gpuLost);

// After the upload: thanks (with the server's report id), or why it failed and that the folder opens.
std::wstring Sent(const Upload::Result& result);
std::wstring NotSent(const Upload::Result& result, const std::wstring& textPath, const std::wstring& dumpPath);

} // namespace Core::Platform::CrashReport::Notice::Text
