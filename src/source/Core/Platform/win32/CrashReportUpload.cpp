#include "Core/Platform/win32/CrashReportUpload.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <memory>
#include <string>

// curl.h brings winsock2.h, which has to come before windows.h.
#include <curl/curl.h>

#include <windows.h>

namespace Core::Platform::CrashReport::Upload
{
namespace
{

// The website's endpoint (server signup/app.py). MU_CRASH_REPORT_URL replaces it for tests, but only
// with an https address or a plain http one on this computer: a dump never travels unencrypted.
constexpr char kDefaultUrl[] = "https://skynet-mu.net/crash-report";
constexpr wchar_t kUrlVariable[] = L"MU_CRASH_REPORT_URL";
constexpr std::size_t kUrlCapacity = 2048;
constexpr char kHttpsScheme[] = "https";
constexpr char kHttpScheme[] = "http";
constexpr char kLocalHost[] = "127.0.0.1";
constexpr char kUserAgent[] = "MuSkynet-CrashReport/1";
// Never through a proxy for the test address (a developer's proxy settings would catch it).
constexpr char kNoProxyHosts[] = "127.0.0.1";
// No "Expect: 100-continue" round trip before a body of several MB; the server answers at once.
constexpr char kNoExpectHeader[] = "Expect:";

// The server's limits: a larger text makes the whole report useless, a larger dump goes unsent.
constexpr std::size_t kTextLimitBytes = 64 * 1024;
constexpr std::size_t kDumpLimitBytes = 16 * 1024 * 1024;
constexpr char kTextField[] = "txt";
constexpr char kDumpField[] = "dmp";
constexpr char kTextType[] = "text/plain";
constexpr char kDumpType[] = "application/octet-stream";

constexpr long kConnectTimeoutMs = 10 * 1000;
constexpr long kTransferTimeoutMs = 60 * 1000;
constexpr std::size_t kResponseLimitBytes = 4096;
constexpr std::size_t kIdLimit = 64;

constexpr long kHttpOk = 200;
// A final answer from 300 up (a redirect or an error): the server did not keep the report.
constexpr long kHttpLowestRefusal = 300;
constexpr long kHttpTooLarge = 413;
constexpr long kHttpTooManyRequests = 429;
constexpr long kHttpUnavailable = 503;
constexpr char kStorageFullToken[] = "full";
// The answer's JSON: {"ok": true, "id": "..."}.
constexpr char kOkKey[] = "ok";
constexpr char kIdKey[] = "id";
constexpr char kTrue[] = "true";
constexpr char kBlank[] = " \t\r\n";

enum class FileRead
{
    Ok,
    Missing,
    TooLarge,
};

struct Part
{
    const char* field;
    std::string fileName;
    const char* type;
    const std::string* data;
};

struct CurlCleanup
{
    void operator()(CURL* curl) const { curl_easy_cleanup(curl); }
};
struct MimeCleanup
{
    void operator()(curl_mime* mime) const { curl_mime_free(mime); }
};
struct HeaderCleanup
{
    void operator()(curl_slist* headers) const { curl_slist_free_all(headers); }
};
struct UrlCleanup
{
    void operator()(CURLU* url) const { curl_url_cleanup(url); }
};

// Where the report goes, as libcurl parsed it.
struct Address
{
    std::string url;     // put back together by libcurl
    std::string scheme;  // "https" or "http"
};

std::string ToUtf8(const wchar_t* text)
{
    const int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (length <= 1)
        return std::string();
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), length, nullptr, nullptr);
    result.resize(static_cast<std::size_t>(length - 1));
    return result;
}

std::string FileNameOf(const std::wstring& path)
{
    const std::size_t slash = path.find_last_of(L'\\');
    return ToUtf8(path.c_str() + (slash == std::wstring::npos ? 0 : slash + 1));
}

// Whether the parsed address has `part`; its value goes to `value`.
bool GetPart(CURLU* url, CURLUPart part, std::string& value)
{
    char* text = nullptr;
    value.clear();
    if (curl_url_get(url, part, &text, 0) != CURLUE_OK || text == nullptr)
        return false;
    value = text;
    curl_free(text);
    return true;
}

std::string LowerCase(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    return text;
}

// https to any host, or plain http only to 127.0.0.1, never with a user name, password or login
// options: text before an @ would otherwise send http://127.0.0.1:1@elsewhere/ to elsewhere. The
// address is parsed the way libcurl will read it, and libcurl gets it back as it put it together.
bool CheckAddress(const std::string& text, Address& address)
{
    std::unique_ptr<CURLU, UrlCleanup> url(curl_url());
    if (!url || curl_url_set(url.get(), CURLUPART_URL, text.c_str(), 0) != CURLUE_OK)
        return false;
    std::string scheme;
    std::string host;
    std::string unwanted;
    if (!GetPart(url.get(), CURLUPART_SCHEME, scheme) || !GetPart(url.get(), CURLUPART_HOST, host))
        return false;
    if (GetPart(url.get(), CURLUPART_USER, unwanted) || GetPart(url.get(), CURLUPART_PASSWORD, unwanted) ||
        GetPart(url.get(), CURLUPART_OPTIONS, unwanted))
        return false;
    scheme = LowerCase(scheme);
    if (scheme != kHttpsScheme && !(scheme == kHttpScheme && host == kLocalHost))
        return false;
    address.scheme = scheme;
    return GetPart(url.get(), CURLUPART_URL, address.url);
}

// Returns false (and the refused address in `refused`) for an override CheckAddress refuses.
bool ChooseAddress(Address& address, std::string& refused)
{
    wchar_t value[kUrlCapacity] = {};
    const DWORD length = GetEnvironmentVariableW(kUrlVariable, value, static_cast<DWORD>(kUrlCapacity));
    if (length >= kUrlCapacity)
    {
        refused = "MU_CRASH_REPORT_URL is too long";
        return false;
    }
    const std::string text = length == 0 ? std::string(kDefaultUrl) : ToUtf8(value);
    if (CheckAddress(text, address))
        return true;
    refused = text;
    return false;
}

FileRead ReadWhole(const std::wstring& path, std::size_t limit, std::string& out)
{
    if (path.empty())
        return FileRead::Missing;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return FileRead::Missing;
    FileRead result = FileRead::Missing;
    LARGE_INTEGER size = {};
    if (GetFileSizeEx(file, &size) && size.QuadPart >= 0)
    {
        if (static_cast<unsigned long long>(size.QuadPart) > limit)
        {
            result = FileRead::TooLarge;
        }
        else
        {
            out.resize(static_cast<std::size_t>(size.QuadPart));
            DWORD read = 0;
            if (ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &read, nullptr) && read == out.size())
                result = FileRead::Ok;
        }
    }
    CloseHandle(file);
    return result;
}

std::size_t CollectResponse(char* data, std::size_t size, std::size_t count, void* user)
{
    auto* body = static_cast<std::string*>(user);
    const std::size_t bytes = size * count;
    const std::size_t room = kResponseLimitBytes - (std::min)(body->size(), kResponseLimitBytes);
    body->append(data, (std::min)(bytes, room));
    return bytes;
}

bool IsIdCharacter(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_' || c == '.';
}

// Where the value of "key" begins in the answer's flat JSON object; npos without the key.
std::size_t ValueStart(const std::string& body, const char* key)
{
    const std::string quoted = std::string("\"") + key + "\"";
    std::size_t at = body.find(quoted);
    if (at == std::string::npos)
        return std::string::npos;
    at = body.find_first_not_of(kBlank, at + quoted.size());
    if (at == std::string::npos || body[at] != ':')
        return std::string::npos;
    return body.find_first_not_of(kBlank, at + 1);
}

// "ok": true
bool SaysOk(const std::string& body)
{
    const std::size_t at = ValueStart(body, kOkKey);
    const std::size_t length = std::char_traits<char>::length(kTrue);
    if (at == std::string::npos || body.compare(at, length, kTrue) != 0)
        return false;
    return at + length == body.size() || !IsIdCharacter(body[at + length]);
}

// The "id" of {"ok": true, "id": "..."}; empty when missing or not a plain token.
std::string ParseId(const std::string& body)
{
    const std::size_t at = ValueStart(body, kIdKey);
    if (at == std::string::npos || body[at] != '"')
        return std::string();
    const std::size_t end = body.find('"', at + 1);
    if (end == std::string::npos || end - at - 1 > kIdLimit)
        return std::string();
    std::string id = body.substr(at + 1, end - at - 1);
    return std::all_of(id.begin(), id.end(), IsIdCharacter) ? id : std::string();
}

// The server names the reason in its answer: "full" as a JSON string or as the whole plain body.
bool BodyNames(const std::string& body, const char* token)
{
    const std::string quoted = std::string("\"") + token + "\"";
    if (body.find(quoted) != std::string::npos)
        return true;
    const std::size_t first = body.find_first_not_of(kBlank);
    const std::size_t last = body.find_last_not_of(kBlank);
    return first != std::string::npos && body.compare(first, last - first + 1, token) == 0;
}

// A 200 counts only with the server's own answer: something else on the way (a portal, a proxy's
// page) that answers 200 has not kept the report.
Outcome AnswerOutcome(long status, const std::string& body)
{
    if (status == kHttpOk)
        return SaysOk(body) && !ParseId(body).empty() ? Outcome::Sent : Outcome::Rejected;
    if (status == kHttpTooManyRequests)
        return Outcome::RateLimited;
    if (status == kHttpTooLarge)
        return Outcome::ReportTooLarge;
    if (status == kHttpUnavailable)
        return BodyNames(body, kStorageFullToken) ? Outcome::StorageFull : Outcome::ReceptionOff;
    return Outcome::Rejected;
}

Outcome TransferFailure(CURLcode code)
{
    switch (code)
    {
    case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_COULDNT_RESOLVE_PROXY:
    case CURLE_COULDNT_CONNECT:
        return Outcome::ServerUnreachable;
    case CURLE_OPERATION_TIMEDOUT:
        return Outcome::TimedOut;
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_SSL_CERTPROBLEM:
    case CURLE_SSL_CACERT_BADFILE:
    case CURLE_SSL_ISSUER_ERROR:
    case CURLE_SSL_INVALIDCERTSTATUS:
        return Outcome::SecureConnectionFailed;
    default:
        return Outcome::NetworkError;
    }
}

// The server may refuse a large report (429, 503, 400) before the dump has all arrived and then close
// the connection; libcurl stops sending and reads the answer, but the connection can break before the
// answer's end. A send or receive error after a refusal's status line still carries the server's
// reason, as far as the body came. A 200 cut short is no proof the report was kept: without the
// whole {"ok": true, "id": ...} it stays a network error.
void TakeTransferFailure(CURL* curl, CURLcode code, const std::string& response, const char* errorText,
                         Result& result)
{
    const std::string curlText = errorText[0] != '\0' ? errorText : curl_easy_strerror(code);
    result.outcome = TransferFailure(code);
    result.detail = curlText;
    if (code != CURLE_SEND_ERROR && code != CURLE_RECV_ERROR)
        return;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &result.httpStatus);
    result.detail += " (curl " + std::to_string(code) + ", HTTP " + std::to_string(result.httpStatus) + ")";
    if (result.httpStatus >= kHttpLowestRefusal)
        result.outcome = AnswerOutcome(result.httpStatus, response);
}

bool AddPart(curl_mime* mime, const Part& part)
{
    curl_mimepart* field = curl_mime_addpart(mime);
    return field != nullptr && curl_mime_name(field, part.field) == CURLE_OK &&
           curl_mime_filename(field, part.fileName.c_str()) == CURLE_OK &&
           curl_mime_type(field, part.type) == CURLE_OK &&
           curl_mime_data(field, part.data->data(), part.data->size()) == CURLE_OK;
}

// HTTPS with the certificate and host name checked against Windows' certificate store (libcurl
// uses Schannel here). A revocation server that can't be reached doesn't fail the upload; a
// certificate it lists as revoked does. A redirect is not followed: it counts as a refusal.
void SetTransferOptions(CURL* curl, const Address& address, curl_mime* mime, curl_slist* headers,
                        std::string& response, char* errorText)
{
    curl_easy_setopt(curl, CURLOPT_URL, address.url.c_str());
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, address.scheme.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT));
    curl_easy_setopt(curl, CURLOPT_NOPROXY, kNoProxyHosts);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, kUserAgent);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);
    // An answer of 300 or more while the body is still going out: stop sending and read the answer.
    // libcurl's default too; set here so it stays in sight.
    curl_easy_setopt(curl, CURLOPT_KEEP_SENDING_ON_ERROR, 0L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, kConnectTimeoutMs);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, kTransferTimeoutMs);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &CollectResponse);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errorText);
}

// Every part has a known size, so libcurl sends a Content-Length, never a chunked body.
void Post(const Address& address, const Part& text, const Part* dump, Result& result)
{
    static const CURLcode globalInit = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (globalInit != CURLE_OK)
    {
        result.detail = curl_easy_strerror(globalInit);
        return;
    }
    std::unique_ptr<CURL, CurlCleanup> curl(curl_easy_init());
    if (!curl)
    {
        result.detail = "curl_easy_init failed";
        return;
    }
    std::unique_ptr<curl_mime, MimeCleanup> mime(curl_mime_init(curl.get()));
    std::unique_ptr<curl_slist, HeaderCleanup> headers(curl_slist_append(nullptr, kNoExpectHeader));
    if (!mime || !headers || !AddPart(mime.get(), text) || (dump != nullptr && !AddPart(mime.get(), *dump)))
    {
        result.detail = "the request could not be built";
        return;
    }
    std::string response;
    char errorText[CURL_ERROR_SIZE] = {};
    SetTransferOptions(curl.get(), address, mime.get(), headers.get(), response, errorText);
    const CURLcode code = curl_easy_perform(curl.get());
    if (code != CURLE_OK)
    {
        TakeTransferFailure(curl.get(), code, response, errorText, result);
        return;
    }
    curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &result.httpStatus);
    result.outcome = AnswerOutcome(result.httpStatus, response);
    result.detail = response;
    if (result.outcome == Outcome::Sent)
        result.id = ParseId(response);
}

} // namespace

Result Send(const std::wstring& textPath, const std::wstring& dumpPath)
{
    Result result;
    Address address;
    if (!ChooseAddress(address, result.detail))
    {
        result.outcome = Outcome::BadAddress;
        return result;
    }
    std::string text;
    const FileRead textRead = ReadWhole(textPath, kTextLimitBytes, text);
    if (textRead != FileRead::Ok || text.empty())
    {
        result.outcome = textRead == FileRead::TooLarge ? Outcome::ReportTooLarge : Outcome::ReportUnreadable;
        return result;
    }
    std::string dump;
    const FileRead dumpRead = ReadWhole(dumpPath, kDumpLimitBytes, dump);
    if (dumpRead == FileRead::Ok && !dump.empty())
        result.dump = DumpPart::Included;
    else if (dumpRead == FileRead::TooLarge)
        result.dump = DumpPart::TooLarge;

    const Part textPart = {kTextField, FileNameOf(textPath), kTextType, &text};
    const Part dumpPart = {kDumpField, FileNameOf(dumpPath), kDumpType, &dump};
    Post(address, textPart, result.dump == DumpPart::Included ? &dumpPart : nullptr, result);
    return result;
}

const char* OutcomeName(Outcome outcome)
{
    switch (outcome)
    {
    case Outcome::Sent:
        return "sent";
    case Outcome::ReportUnreadable:
        return "report-unreadable";
    case Outcome::ReportTooLarge:
        return "report-too-large";
    case Outcome::BadAddress:
        return "bad-address";
    case Outcome::ServerUnreachable:
        return "server-unreachable";
    case Outcome::TimedOut:
        return "timed-out";
    case Outcome::SecureConnectionFailed:
        return "secure-connection-failed";
    case Outcome::NetworkError:
        return "network-error";
    case Outcome::RateLimited:
        return "rate-limited";
    case Outcome::ReceptionOff:
        return "reception-off";
    case Outcome::StorageFull:
        return "storage-full";
    case Outcome::Rejected:
        return "rejected";
    }
    return "unknown";
}

std::string TransportName()
{
    return curl_version();
}

} // namespace Core::Platform::CrashReport::Upload
