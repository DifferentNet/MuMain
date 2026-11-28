#include "GameLogic/Character/GrandStatsWindowState.h"

#include <cstdint>
#include <vector>

namespace GameLogic::GrandStatsWindow
{
namespace
{
// The fields of "#GRW|": open, grand resets, points per GR, total, free, five stats, can command, can change; the
// reason comes after them.
constexpr size_t InfoFields = 12;
// The server's names of the stats, in the order of Stat.
constexpr std::array<const wchar_t*, StatCount> StatWords = {L"str", L"agi", L"vit", L"ene", L"cmd"};

// A whole non-negative decimal number that fits an int (no sign, no spaces, at most 10 digits).
std::optional<int> ParseNumber(std::wstring_view text)
{
    if (text.empty() || text.size() > 10)
        return std::nullopt;
    std::int64_t value = 0;
    for (const wchar_t ch : text)
    {
        if (ch < L'0' || ch > L'9')
            return std::nullopt;
        value = value * 10 + (ch - L'0');
    }
    if (value > INT32_MAX)
        return std::nullopt;
    return static_cast<int>(value);
}

std::optional<bool> ParseFlag(std::wstring_view text)
{
    if (text == L"1")
        return true;
    if (text == L"0")
        return false;
    return std::nullopt;
}

// The line after its tag, without a trailing line break or spaces the chat path may leave.
std::wstring_view Body(std::wstring_view line, std::wstring_view prefix)
{
    line.remove_prefix(prefix.size());
    while (!line.empty() && (line.back() == L' ' || line.back() == L'\r' || line.back() == L'\n'))
        line.remove_suffix(1);
    return line;
}

// The first `count` bar-separated fields; `rest` gets what follows the last of them (bars included). False when the
// line has fewer.
bool SplitFields(std::wstring_view text, size_t count, std::vector<std::wstring_view>& fields, std::wstring_view& rest)
{
    fields.clear();
    while (fields.size() < count)
    {
        const size_t bar = text.find(L'|');
        if (bar == std::wstring_view::npos)
            return false;
        fields.push_back(text.substr(0, bar));
        text.remove_prefix(bar + 1);
    }
    rest = text;
    return true;
}

bool Counts(Stat stat, bool canCommand)
{
    return stat != Command || canCommand;
}
} // namespace

std::optional<Info> ParseInfo(std::wstring_view line)
{
    if (!line.starts_with(InfoPrefix))
        return std::nullopt;

    std::vector<std::wstring_view> fields;
    std::wstring_view reason;
    if (!SplitFields(Body(line, InfoPrefix), InfoFields, fields, reason))
        return std::nullopt;

    const auto open = ParseFlag(fields[0]);
    const auto canCommand = ParseFlag(fields[10]);
    const auto canChange = ParseFlag(fields[11]);
    if (!open || !canCommand || !canChange)
        return std::nullopt;

    std::array<int, 9> numbers{};
    for (size_t i = 0; i < numbers.size(); ++i)
    {
        const auto number = ParseNumber(fields[i + 1]);
        if (!number)
            return std::nullopt;
        numbers[i] = *number;
    }

    Info info;
    info.open = *open;
    info.grandResets = numbers[0];
    info.pointsPerGrandReset = numbers[1];
    info.total = numbers[2];
    info.free = numbers[3];
    for (size_t i = 0; i < StatCount; ++i)
        info.invested[i] = numbers[4 + i];
    info.canCommand = *canCommand;
    info.canChange = *canChange;
    info.whyNot = std::wstring(reason);
    return info;
}

std::optional<Answer> ParseAnswer(std::wstring_view line)
{
    if (!line.starts_with(AnswerPrefix))
        return std::nullopt;

    std::vector<std::wstring_view> fields;
    std::wstring_view text;
    if (!SplitFields(Body(line, AnswerPrefix), 1, fields, text))
        return std::nullopt;

    const auto succeeded = ParseFlag(fields[0]);
    if (!succeeded)
        return std::nullopt;
    return Answer{*succeeded, std::wstring(text)};
}

std::wstring ApplyCommand(const StatValues& add, bool canCommand)
{
    std::wstring command;
    for (size_t i = 0; i < StatCount; ++i)
    {
        if (add[i] <= 0 || !Counts(static_cast<Stat>(i), canCommand))
            continue;
        command += L" ";
        command += StatWords[i];
        command += L" ";
        command += std::to_wstring(add[i]);
    }
    return command.empty() ? std::wstring() : L"/grstats win" + command;
}

AddCheck CheckAdd(const StatValues& add, int freePoints, bool canCommand)
{
    long long sum = 0;
    for (size_t i = 0; i < StatCount; ++i)
    {
        if (add[i] > 0 && Counts(static_cast<Stat>(i), canCommand))
            sum += add[i];
    }
    if (sum == 0)
        return AddCheck::Nothing;
    return sum > freePoints ? AddCheck::TooMany : AddCheck::Ok;
}

int AllFor(const StatValues& add, Stat stat, int freePoints, bool canCommand)
{
    if (!Counts(stat, canCommand))
        return 0;

    long long others = 0;
    for (size_t i = 0; i < StatCount; ++i)
    {
        if (i != static_cast<size_t>(stat) && add[i] > 0 && Counts(static_cast<Stat>(i), canCommand))
            others += add[i];
    }
    const long long left = static_cast<long long>(freePoints) - others;
    return left > 0 ? static_cast<int>(left) : 0;
}

bool State::Take(std::wstring_view line)
{
    if (line.starts_with(InfoPrefix))
    {
        // A malformed line still stays out of the chat.
        if (auto info = ParseInfo(line))
        {
            // The refresh's answer when one was out.
            m_refreshOut = false;
            if (info->open)
                m_openRequested = true;
            m_info = std::move(*info);
            m_hasInfo = true;
            ++m_infos;
        }
        return true;
    }

    if (line.starts_with(AnswerPrefix))
    {
        if (auto answer = ParseAnswer(line))
        {
            if (m_refreshOut && !answer->succeeded)
            {
                // The refresh's refusal (it goes out only while no change is busy, so its answer comes first):
                // nothing the player did, so no hint and the busy state stays; SafeZoneWatch asks again. A success
                // is never the refresh's (it answers with "#GRW"): a change answered late still counts.
                m_refreshOut = false;
                return true;
            }
            m_busy = false;
            m_lastOk = answer->succeeded;
            m_lastText = std::move(answer->text);
            ++m_answers;
        }
        return true;
    }

    return false;
}

bool State::TakeOpenRequest()
{
    const bool requested = m_openRequested;
    m_openRequested = false;
    return requested;
}

void State::RefreshSent(Clock::time_point now)
{
    m_refreshOut = true;
    m_refreshAt = now;
}

void State::Sent(Clock::time_point now)
{
    // A refresh with no answer for that long got none: the change's answer must not be taken for its refusal.
    if (m_refreshOut && now - m_refreshAt >= RefreshAnswerTime)
        m_refreshOut = false;
    m_busy = true;
    m_sentAt = now;
}

bool State::IsBusy(Clock::time_point now) const
{
    return m_busy && now - m_sentAt <= BusyTimeout;
}

void State::Reset()
{
    m_info = {};
    m_hasInfo = false;
    m_openRequested = false;
    m_busy = false;
    m_sentAt = {};
    m_refreshOut = false;
    m_refreshAt = {};
    m_lastOk = false;
    m_lastText.clear();
}

void SafeZoneWatch::Start(bool safe)
{
    *this = SafeZoneWatch{};
    m_seen = safe;
    m_answered = safe;
}

bool SafeZoneWatch::Update(bool safe, bool canAsk, int infos, Clock::time_point now)
{
    if (safe != m_seen)
    {
        m_seen = safe;
        m_seenSince = now;
    }

    if (m_pending)
    {
        if (infos != m_infosAtAsk)
        {
            // A "#GRW" line after the ask answers it, for the flag it was asked with.
            m_pending = false;
            m_answered = m_pendingFlag;
            m_tries = 0;
        }
        else if (now - m_askedAt < RefreshGap)
        {
            // Still out. A step back meanwhile waits for it too: the answer may be for the other side, and the
            // comparison below then asks once more.
            return false;
        }
        else
        {
            // No line (the limit refused it): asked again below while the flag still differs.
            m_pending = false;
        }
    }

    if (m_seen == m_answered)
    {
        m_tries = 0;
        return false;
    }

    if (!canAsk || m_tries >= MaxTries || now - m_seenSince < SettleTime
        || (m_hasAsked && now - m_askedAt < RefreshGap))
        return false;

    m_pending = true;
    m_pendingFlag = m_seen;
    m_infosAtAsk = infos;
    m_hasAsked = true;
    m_askedAt = now;
    ++m_tries;
    return true;
}
} // namespace GameLogic::GrandStatsWindow
