#pragma once

#include <string>

// Sends one crash report (its .txt and, when it is small enough, its .dmp) to the crash report
// endpoint of the game's website, once the player agreed in the crash dialog (CrashNotice.cpp).
// Runs in the --crash-notice copy of the game, never inside a crashed one.
namespace Core::Platform::CrashReport::Upload
{

enum class Outcome
{
    Sent,                    // HTTP 200 {"ok": true, "id": ...}: the server keeps the report
    ReportUnreadable,        // the .txt can't be read
    ReportTooLarge,          // the .txt is above the server's limit (HTTP 413 says the same)
    BadAddress,              // MU_CRASH_REPORT_URL is neither https nor http://127.0.0.1, or has a user name
    ServerUnreachable,       // no name lookup or no connection
    TimedOut,                // the connection or the whole transfer took too long
    SecureConnectionFailed,  // TLS handshake or certificate check failed
    NetworkError,            // any other transfer failure
    RateLimited,             // HTTP 429 "limit"
    ReceptionOff,            // HTTP 503 "off"
    StorageFull,             // HTTP 503 "full"
    Rejected,                // any other HTTP status ("bad", 411, a redirect, ...), or 200 without ok and id
};

enum class DumpPart
{
    Included,  // sent along with the text
    Missing,   // no dump was written, or it can't be read
    TooLarge,  // above the server's limit: only the text went
};

struct Result
{
    Outcome outcome = Outcome::NetworkError;
    DumpPart dump = DumpPart::Missing;
    long httpStatus = 0;  // 0 when no answer came
    std::string id;       // Sent: the server's id of the report (letters, digits, '-', '_', '.')
    std::string detail;   // for the test log: curl's message, the address refused
};

// Blocks for up to the transfer timeout (60 s). Call from a thread that may wait that long.
Result Send(const std::wstring& textPath, const std::wstring& dumpPath);

// For the test log: the outcome's name ("sent", "rate-limited", ...) and libcurl's version line
// (the TLS backend included).
const char* OutcomeName(Outcome outcome);
std::string TransportName();

} // namespace Core::Platform::CrashReport::Upload
