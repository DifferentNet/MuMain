#include "Core/Platform/win32/CrashNotice.h"

#include <cstring>
#include <string>
#include <vector>

#include <windows.h>

#include "Core/Platform/CrashReport.h"
#include "Core/Platform/win32/CrashNoticeButtons.h"
#include "Core/Platform/win32/CrashNoticeLanguage.h"
#include "Core/Platform/win32/CrashNoticeText.h"
#include "Core/Platform/win32/CrashReportFiles.h"
#include "Core/Platform/win32/CrashReportUpload.h"
#include "Core/Platform/win32/CrashSendingWindow.h"

namespace Core::Platform::CrashReport::Notice
{
namespace
{

constexpr wchar_t kTitle[] = L"MU Skynet";
constexpr std::size_t kPathCapacity = MAX_PATH * 2;
// Tests: with a log file named here nothing is shown and Explorer is not started. The language, the
// windows' texts and buttons, the answer, the upload's result and the folder that would open go to
// that file (UTF-16), written once at the end. The answer comes from MU_CRASH_REPORT_NOTICE_ANSWER:
// yes, no or cancel (the default). MU_CRASH_REPORT_NOTICE_LANGUAGES ("ro-MD;fr-FR") stands for
// Windows' display languages.
constexpr wchar_t kLogVariable[] = L"MU_CRASH_REPORT_NOTICE_LOG";
constexpr wchar_t kAnswerVariable[] = L"MU_CRASH_REPORT_NOTICE_ANSWER";
constexpr std::size_t kAnswerCapacity = 16;
constexpr wchar_t kLanguagesVariable[] = L"MU_CRASH_REPORT_NOTICE_LANGUAGES";
constexpr std::size_t kLanguagesCapacity = 256;
constexpr wchar_t kLanguageSeparator = L';';
constexpr wchar_t kButtonSeparator[] = L" | ";
constexpr wchar_t kLogPartSuffix[] = L".part";
// The report's start (ASCII, a few KB) names the cause.
constexpr DWORD kReportHeadBytes = 4096;
constexpr wchar_t kTextExtension[] = L".txt";
constexpr wchar_t kDumpExtension[] = L".dmp";

enum class Answer
{
    Send,
    OpenFolder,
    Close,
};

std::wstring s_logPath;
std::wstring s_log;

bool Testing()
{
    return !s_logPath.empty();
}

std::wstring EnvironmentValue(const wchar_t* name, std::size_t capacity)
{
    std::wstring value(capacity, L'\0');
    const DWORD length = GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(capacity));
    if (length == 0 || length >= capacity)
        return std::wstring();
    value.resize(length);
    return value;
}

void Log(const wchar_t* label, const std::wstring& value)
{
    if (Testing())
        s_log += L"[" + std::wstring(label) + L"]\n" + value + L"\n";
}

std::wstring FromUtf8(const std::string& text)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(length > 0 ? length : 0), L'\0');
    if (length > 0)
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length);
    return result;
}

// Written beside the log, then renamed: a test that sees the log sees all of it.
void SaveLog()
{
    if (!Testing())
        return;
    const std::wstring partPath = s_logPath + kLogPartSuffix;
    HANDLE file = CreateFileW(partPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    const BOOL ok = WriteFile(file, s_log.data(), static_cast<DWORD>(s_log.size() * sizeof(wchar_t)), &written, nullptr);
    CloseHandle(file);
    if (ok)
        MoveFileExW(partPath.c_str(), s_logPath.c_str(), MOVEFILE_REPLACE_EXISTING);
}

void Show(const std::wstring& text, UINT icon)
{
    Log(L"window", text);
    if (!Testing())
        MessageBoxW(nullptr, text.c_str(), kTitle, MB_OK | icon | MB_TOPMOST | MB_SETFOREGROUND);
}

Answer TestAnswer()
{
    const std::wstring value = EnvironmentValue(kAnswerVariable, kAnswerCapacity);
    if (value == L"yes")
        return Answer::Send;
    if (value == L"no")
        return Answer::OpenFolder;
    return Answer::Close;
}

const wchar_t* AnswerName(Answer answer)
{
    if (answer == Answer::Send)
        return L"yes";
    return answer == Answer::OpenFolder ? L"no" : L"cancel";
}

std::wstring JoinLabels(const Buttons::Labels& labels)
{
    std::wstring joined;
    for (const std::wstring& label : labels)
        joined += (joined.empty() ? L"" : kButtonSeparator) + label;
    return joined;
}

// No (opening the folder, the old answer) is the default button: a key pressed by chance while the
// game closed never sends the dump. Esc and the window's close box answer Cancel.
Answer Ask(const std::wstring& text, const Buttons::Labels& labels)
{
    Log(L"window", text);
    Log(L"buttons", JoinLabels(labels));
    Answer answer = Answer::Close;
    if (Testing())
    {
        answer = TestAnswer();
    }
    else
    {
        const int pressed = Buttons::Ask(text, kTitle,
                                         MB_YESNOCANCEL | MB_DEFBUTTON2 | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND,
                                         labels);
        if (pressed == IDYES)
            answer = Answer::Send;
        else if (pressed == IDNO)
            answer = Answer::OpenFolder;
    }
    Log(L"answer", AnswerName(answer));
    return answer;
}

void OpenFolderAt(const std::wstring& path)
{
    Log(L"open folder", path);
    if (Testing())
        return;
    std::wstring commandLine = L"explorer.exe /select,\"" + path + L"\"";
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
    {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}

// Whether the start of the report's text contains `needle`.
bool ReportMentions(const std::wstring& textPath, const char* needle)
{
    HANDLE file = CreateFileW(textPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    char buffer[kReportHeadBytes + 1] = {};
    DWORD read = 0;
    const BOOL ok = ReadFile(file, buffer, kReportHeadBytes, &read, nullptr);
    CloseHandle(file);
    return ok && read > 0 && std::strstr(buffer, needle) != nullptr;
}

void LogUpload(const Upload::Result& result)
{
    if (!Testing())
        return;
    const char* dump = result.dump == Upload::DumpPart::Included
                           ? "included"
                           : (result.dump == Upload::DumpPart::TooLarge ? "too large" : "missing");
    const std::string line = std::string(Upload::OutcomeName(result.outcome)) + ", HTTP " +
                             std::to_string(result.httpStatus) + ", id " + result.id + ", dump " + dump + "\n" +
                             result.detail + "\n" + Upload::TransportName();
    Log(L"upload", FromUtf8(line));
}

// The game's own window is gone; a small one with the wait cursor shows while the report travels.
void SendAndTell(Language::Code language, const std::wstring& textPath, const std::wstring& dumpPath)
{
    Upload::Result result;
    const auto send = [&] { result = Upload::Send(textPath, dumpPath); };
    const std::wstring sending = Text::Sending(language);
    Log(L"sending", sending);
    if (Testing())
        send();
    else
        SendingWindow::RunWhileShown(sending, send);
    LogUpload(result);
    if (result.outcome == Upload::Outcome::Sent)
    {
        Show(Text::Sent(language, result), MB_ICONINFORMATION);
        return;
    }
    Show(Text::NotSent(language, result, textPath, dumpPath), MB_ICONWARNING);
    OpenFolderAt(textPath);
}

std::vector<std::wstring> SplitLanguages(const std::wstring& list)
{
    std::vector<std::wstring> languages;
    std::size_t start = 0;
    while (start <= list.size())
    {
        const std::size_t end = list.find(kLanguageSeparator, start);
        const std::wstring language = list.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
        if (!language.empty())
            languages.push_back(language);
        if (end == std::wstring::npos)
            break;
        start = end + 1;
    }
    return languages;
}

// Tests name Windows' languages themselves, so the result doesn't depend on the computer.
std::vector<std::wstring> WindowsLanguages()
{
    const std::wstring stand = Testing() ? EnvironmentValue(kLanguagesVariable, kLanguagesCapacity) : std::wstring();
    return stand.empty() ? Language::WindowsLanguages() : SplitLanguages(stand);
}

Language::Code PickLanguage()
{
    const Language::Code language = Language::Pick(Language::ConfigLocale(), WindowsLanguages());
    const std::string_view name = Language::Name(language);
    Log(L"language", std::wstring(name.begin(), name.end()));  // the names are plain ASCII
    return language;
}

} // namespace

void Run(const wchar_t* textPath, const wchar_t* dumpPath)
{
    s_logPath = EnvironmentValue(kLogVariable, kPathCapacity);
    const Language::Code language = PickLanguage();
    if (textPath[0] == L'\0')
    {
        Show(Text::NotWritten(language), MB_ICONERROR);
        SaveLog();
        return;
    }
    // Only the game's own report folder and file names: the command line could name any file.
    const std::wstring text = Files::ReportPath(textPath, kTextExtension);
    const std::wstring dump = dumpPath[0] == L'\0' ? std::wstring() : Files::ReportPath(dumpPath, kDumpExtension);
    if (text.empty() || (dumpPath[0] != L'\0' && dump.empty()))
    {
        Show(Text::NotFound(language), MB_ICONERROR);
        SaveLog();
        return;
    }
    const std::wstring question = Text::Question(language, text, dump, ReportMentions(text, kGpuLostMarker));
    const Answer answer = Ask(question, Text::ButtonLabels(language));
    if (answer == Answer::Send)
        SendAndTell(language, text, dump);
    else if (answer == Answer::OpenFolder)
        OpenFolderAt(text);
    SaveLog();
}

} // namespace Core::Platform::CrashReport::Notice
