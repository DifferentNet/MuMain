#pragma once

#include <string>

#include "Core/Platform/win32/CrashNoticeButtons.h"
#include "Core/Platform/win32/CrashNoticeLanguage.h"
#include "Core/Platform/win32/CrashReportUpload.h"

// The texts of the crash dialog's windows (CrashNotice.cpp), each in one language (CrashNoticeLanguage.h).
namespace Core::Platform::CrashReport::Notice::Text
{

// The report could not be written at all.
std::wstring NotWritten(Language::Code language);

// The command line named files that aren't a report the game writes (CrashReportFiles.h).
std::wstring NotFound(Language::Code language);

// The first window: what happened, what sending means, what each button does (the buttons ButtonLabels names).
std::wstring Question(Language::Code language, const std::wstring& textPath, const std::wstring& dumpPath,
                      bool gpuLost);

// The question's buttons: Yes sends, No opens the report's folder, Cancel closes.
Buttons::Labels ButtonLabels(Language::Code language);

// The small window shown while the report travels (CrashSendingWindow.h).
std::wstring Sending(Language::Code language);

// After the upload: thanks (with the server's report id), or why it failed and that the folder opens.
std::wstring Sent(Language::Code language, const Upload::Result& result);
std::wstring NotSent(Language::Code language, const Upload::Result& result, const std::wstring& textPath,
                     const std::wstring& dumpPath);

} // namespace Core::Platform::CrashReport::Notice::Text
