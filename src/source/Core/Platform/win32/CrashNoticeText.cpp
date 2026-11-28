#include "Core/Platform/win32/CrashNoticeText.h"

#include <string>

namespace Core::Platform::CrashReport::Notice::Text
{
namespace
{

using Upload::DumpPart;
using Upload::Outcome;

constexpr wchar_t kGpuHint[] = L"Видеокарта перестала отвечать. Обновите драйвер видеокарты.\n"
                               L"The graphics card stopped responding. Please update its driver.\n\n";

struct Reason
{
    std::wstring russian;
    std::wstring english;
};

std::wstring FileName(const std::wstring& path)
{
    const std::size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring FolderOf(const std::wstring& path)
{
    const std::size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? path : path.substr(0, slash);
}

std::wstring DumpName(const std::wstring& dumpPath)
{
    return dumpPath.empty() ? L"-" : FileName(dumpPath);
}

Reason RejectedReason(long httpStatus)
{
    const std::wstring code = std::to_wstring(httpStatus);
    return {L"сервер отклонил отчёт (код " + code + L")", L"the server refused the report (code " + code + L")"};
}

Reason ReasonOf(const Upload::Result& result)
{
    switch (result.outcome)
    {
    case Outcome::ReportUnreadable:
        return {L"файл отчёта не читается", L"the report file can't be read"};
    case Outcome::ReportTooLarge:
        return {L"отчёт слишком большой для сервера", L"the report is too large for the server"};
    case Outcome::BadAddress:
        return {L"адрес в MU_CRASH_REPORT_URL не https", L"MU_CRASH_REPORT_URL is not an https address"};
    case Outcome::ServerUnreachable:
        return {L"нет связи с сервером", L"no connection to the server"};
    case Outcome::TimedOut:
        return {L"сервер не ответил вовремя", L"the server did not answer in time"};
    case Outcome::SecureConnectionFailed:
        return {L"не удалось установить защищённое соединение", L"the secure connection failed"};
    // 429 also when the server is busy with other uploads.
    case Outcome::RateLimited:
        return {L"сервер сейчас занят или с вашего адреса недавно пришло много отчётов; попробуйте позже",
                L"the server is busy right now or many reports came from your address recently; please try again "
                L"later"};
    case Outcome::ReceptionOff:
        return {L"приём отчётов на сервере сейчас выключен", L"the server is not taking reports right now"};
    case Outcome::StorageFull:
        return {L"место для отчётов на сервере закончилось", L"the server has no room for more reports"};
    case Outcome::Rejected:
        return RejectedReason(result.httpStatus);
    case Outcome::Sent:
    case Outcome::NetworkError:
    default:
        return {L"ошибка сети", L"network error"};
    }
}

std::wstring DumpNoteRussian(DumpPart dump)
{
    if (dump == DumpPart::TooLarge)
        return L"Снимок памяти больше 16 МБ и не отправлен: если администратор попросит, пришлите его сами.\n";
    if (dump == DumpPart::Missing)
        return L"Снимка памяти нет, ушло только описание ошибки.\n";
    return std::wstring();
}

std::wstring DumpNoteEnglish(DumpPart dump)
{
    if (dump == DumpPart::TooLarge)
        return L"The memory snapshot is larger than 16 MB and was not sent; send it yourself if an admin asks.\n";
    if (dump == DumpPart::Missing)
        return L"There is no memory snapshot; only the description of the error was sent.\n";
    return std::wstring();
}

} // namespace

std::wstring NotWritten()
{
    return L"MU Skynet закрылась из-за ошибки. Отчёт записать не удалось.\n\n"
           L"MU Skynet closed because of an error. The crash report could not be written.";
}

std::wstring NotFound()
{
    return L"MU Skynet закрылась из-за ошибки. Отчёт не найден.\n\n"
           L"MU Skynet closed because of an error. The crash report was not found.";
}

std::wstring Question(const std::wstring& textPath, const std::wstring& dumpPath, bool gpuLost)
{
    return std::wstring(L"MU Skynet закрылась из-за ошибки.\n\n") + (gpuLost ? kGpuHint : L"") +
           L"Отправить отчёт разработчикам? По нему мы найдём и исправим причину. Уйдут описание ошибки и "
           L"снимок памяти игры; в снимке могут оказаться данные вашего входа. Отчёт хранится 14 дней, его "
           L"видят только админы.\n\n"
           L"Да: отправить.\n"
           L"Нет: открыть папку с отчётом, чтобы самому прислать оба файла администратору в личные сообщения "
           L"Discord, не в общий канал.\n"
           L"Отмена: закрыть.\n\n"
           L"MU Skynet closed because of an error. Send the report to the developers? It helps us find and fix "
           L"the cause. It holds a description of "
           L"the error and a snapshot of the game's memory, which may contain your login details. It is kept "
           L"for 14 days and only admins can see it.\n\n"
           L"Yes: send it.\n"
           L"No: open the folder with the report, to send both files to an admin yourself in a private "
           L"Discord message, not a public channel.\n"
           L"Cancel: close.\n\n" +
           FolderOf(textPath) + L"\n" + FileName(textPath) + L", " + DumpName(dumpPath);
}

std::wstring Sent(const Upload::Result& result)
{
    const std::wstring id(result.id.begin(), result.id.end());  // the id is plain ASCII
    const std::wstring idRussian = id.empty() ? L"" : L" Номер отчёта: " + id + L".";
    const std::wstring idEnglish = id.empty() ? L"" : L" Report number: " + id + L".";
    return L"Отчёт отправлен, спасибо!" + idRussian + L"\n" + DumpNoteRussian(result.dump) + L"\n" +
           L"The report has been sent, thank you!" + idEnglish + L"\n" + DumpNoteEnglish(result.dump);
}

std::wstring NotSent(const Upload::Result& result, const std::wstring& textPath, const std::wstring& dumpPath)
{
    const Reason reason = ReasonOf(result);
    const std::wstring files = FileName(textPath) + L", " + DumpName(dumpPath);
    return L"Не удалось отправить отчёт: " + reason.russian + L".\n\n" +
           L"После этого окна откроется папка с отчётом. Пришлите оба файла (" + files +
           L") администратору в личные сообщения Discord, не в общий канал: в них могут быть данные вашего "
           L"входа.\n\n"
           L"The report could not be sent: " + reason.english + L". The folder with the report opens after this "
           L"window; please send both files to an admin in a private Discord message, not a public channel "
           L"(they may hold your login details).";
}

} // namespace Core::Platform::CrashReport::Notice::Text
