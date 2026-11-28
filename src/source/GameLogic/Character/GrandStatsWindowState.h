#pragma once

#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>

// The Grand stat points window's lines (MU Skynet, ghinzuro 2026-11-28: the /grstats window, opened only by the
// command; the chat commands stay). A client that asked "/grstats sync win" (GameLogic/Items/GrandStats.cpp) gets from
// our server's add-on (MU Moldova, GrandStats), as blue server messages kept out of the chat:
//   "#GRW|open 1/0|grand resets|points per GR|total|free|str|agi|vit|ene|cmd|can command 1/0|can change 1/0|why not"
//       the answer to /grstats (open 1: the window opens) and, after every change or Grand Reset, an update (open 0);
//       the reason comes last, so it may hold a bar
//   "#GRWK|1 or 0|text"
//       the answer to the window's "/grstats win str 100 agi 50 ..." and "/grstats win reset"; a fresh #GRW follows
// This part has no game or UI in it (tests/gamelogic/test_grand_stats_window_state.cpp); GrandStatsWindowLink.h holds
// the instance, sends the commands and keeps the lines out of the chat; UI/Events/GrandStatsWindow.h draws it.
namespace GameLogic::GrandStatsWindow
{
inline constexpr std::wstring_view InfoPrefix = L"#GRW|";
inline constexpr std::wstring_view AnswerPrefix = L"#GRWK|";
inline constexpr std::wstring_view ResetCommand = L"/grstats win reset";
// The open window asks again (SafeZoneWatch): the answer is "#GRW|0|...", or "#GRWK|0|..." for a refused limit.
inline constexpr std::wstring_view RefreshCommand = L"/grstats win";
inline constexpr std::wstring_view ShopCommand = L"/grshop";

// The stats in the server's order; command only for a class with it (the Dark Lord).
enum Stat
{
    Strength = 0,
    Agility,
    Vitality,
    Energy,
    Command,
    StatCount,
};

using StatValues = std::array<int, StatCount>;

struct Info
{
    // The window opens (an answer to /grstats), or an open window only follows.
    bool open = false;
    int grandResets = 0;
    int pointsPerGrandReset = 0;
    int total = 0;
    int free = 0;
    StatValues invested{};
    bool canCommand = false;
    // False with the reason: not in a safe zone, in an event, the Grand Reset off, the points not loaded.
    bool canChange = false;
    std::wstring whyNot;

    bool operator==(const Info&) const = default;
};

struct Answer
{
    bool succeeded = false;
    std::wstring text;

    bool operator==(const Answer&) const = default;
};

// The line's values, or nothing when it is not "#GRW|" with whole numbers from 0 to 2147483647 and flags 0 or 1.
[[nodiscard]] std::optional<Info> ParseInfo(std::wstring_view line);

// The answer's values, or nothing when it is not "#GRWK|" with a flag 0 or 1.
[[nodiscard]] std::optional<Answer> ParseAnswer(std::wstring_view line);

// The window's change, "/grstats win str 100 agi 50", with the stats to add in the server's order (command only when
// the class has it); empty when nothing is added.
[[nodiscard]] std::wstring ApplyCommand(const StatValues& add, bool canCommand);

enum class AddCheck
{
    Ok,
    // Every field is 0 (or empty).
    Nothing,
    // More than the free points; the server would refuse it as well.
    TooMany,
};

// The client's own check before sending; the server checks again and decides.
[[nodiscard]] AddCheck CheckAdd(const StatValues& add, int freePoints, bool canCommand);

// What the "all" button puts into a stat: the free points less what the other fields hold, at least 0.
[[nodiscard]] int AllFor(const StatValues& add, Stat stat, int freePoints, bool canCommand);

class State
{
public:
    using Clock = std::chrono::steady_clock;

    // An action the server did not answer counts as answered after this time, so the buttons come back.
    static constexpr auto BusyTimeout = std::chrono::seconds(8);

    // Takes a server message. True when it was one of the window's lines (also a malformed one), which then stays out
    // of the chat.
    bool Take(std::wstring_view line);

    // True once after the server asked the client to open the window.
    bool TakeOpenRequest();

    bool HasInfo() const { return m_hasInfo; }
    const Info& GetInfo() const { return m_info; }

    // A change went out at `now`: busy until its answer or the timeout.
    void Sent(Clock::time_point now);
    // The open window's refresh ("/grstats win", SafeZoneWatch) went out at `now`. Its answer is the next window line;
    // its refusal ("#GRWK|0|...", never a success) is swallowed: no hint, no answer counted, the busy state untouched.
    void RefreshSent(Clock::time_point now);
    static constexpr auto RefreshAnswerTime = std::chrono::seconds(3);
    bool IsBusy(Clock::time_point now) const;

    bool LastAnswerSucceeded() const { return m_lastOk; }
    const std::wstring& LastAnswerText() const { return m_lastText; }
    // Counts up on every answer, so the window notices a new one.
    int Answers() const { return m_answers; }
    // Counts up on every "#GRW" line, so SafeZoneWatch sees its ask answered.
    int Infos() const { return m_infos; }

    // Forgets everything, e.g. when the character changed.
    void Reset();

private:
    Info m_info;
    bool m_hasInfo = false;
    bool m_openRequested = false;
    bool m_busy = false;
    Clock::time_point m_sentAt{};
    bool m_lastOk = false;
    std::wstring m_lastText;
    int m_answers = 0;
    int m_infos = 0;
    bool m_refreshOut = false;
    Clock::time_point m_refreshAt{};
};

// Tells an open window when to ask the server again because the hero walked into or out of a safe zone, so its
// buttons and reason follow (the server decides; the client's flag only says when to ask). It asks once the new flag
// stayed for SettleTime, and RefreshGap at least after the last ask, so walking along a town's edge asks rarely. An
// ask with no "#GRW" line RefreshGap after it (the limit refused it) is asked again, MaxTries times at most.
class SafeZoneWatch
{
public:
    using Clock = std::chrono::steady_clock;

    static constexpr auto SettleTime = std::chrono::milliseconds(500);
    static constexpr auto RefreshGap = std::chrono::seconds(3);
    static constexpr int MaxTries = 3;

    // The window opened with the hero's flag: the server's next answer is about it.
    void Start(bool safe);

    // True when the window should ask now. canAsk is false while a change awaits its answer (which brings a fresh
    // line anyway); the ask then waits. infos is State::Infos().
    [[nodiscard]] bool Update(bool safe, bool canAsk, int infos, Clock::time_point now);

private:
    // The flag now and since when, and the flag the server last answered for.
    bool m_seen = false;
    Clock::time_point m_seenSince{};
    bool m_answered = false;
    // The ask out: for which flag, the info lines before it, when, and how many times for this flag.
    bool m_pending = false;
    bool m_pendingFlag = false;
    int m_infosAtAsk = 0;
    bool m_hasAsked = false;
    Clock::time_point m_askedAt{};
    int m_tries = 0;
};
} // namespace GameLogic::GrandStatsWindow
