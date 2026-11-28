#include "doctest.h"

#include <string>

#include "GameLogic/Character/GrandStatsWindowState.h"

using namespace GameLogic::GrandStatsWindow;

TEST_CASE("The Grand stats window line gives the counts, the points and the flags")
{
    const auto info = ParseInfo(L"#GRW|1|2|5000|10000|6000|3000|1000|0|0|0|0|1|");
    REQUIRE(info.has_value());
    CHECK(info->open);
    CHECK(info->grandResets == 2);
    CHECK(info->pointsPerGrandReset == 5000);
    CHECK(info->total == 10000);
    CHECK(info->free == 6000);
    CHECK(info->invested == StatValues{3000, 1000, 0, 0, 0});
    CHECK_FALSE(info->canCommand);
    CHECK(info->canChange);
    CHECK(info->whyNot.empty());

    const auto lord = ParseInfo(L"#GRW|0|1|6500|6500|0|0|0|0|0|6500|1|0|Change Grand stat points only in a safe zone (town).\r\n");
    REQUIRE(lord.has_value());
    CHECK_FALSE(lord->open);
    CHECK(lord->invested[Command] == 6500);
    CHECK(lord->canCommand);
    CHECK_FALSE(lord->canChange);
    CHECK(lord->whyNot == L"Change Grand stat points only in a safe zone (town).");

    // The reason comes last, so it may hold a bar.
    CHECK(ParseInfo(L"#GRW|1|0|0|0|0|0|0|0|0|0|0|0|a | b")->whyNot == L"a | b");
    CHECK(ParseInfo(L"#GRW|1|0|5000|0|0|0|0|0|0|0|0|1|")->grandResets == 0);
}

TEST_CASE("The Grand stats window line refuses bad lines")
{
    CHECK_FALSE(ParseInfo(L"").has_value());
    CHECK_FALSE(ParseInfo(L"#GRW|").has_value());
    CHECK_FALSE(ParseInfo(L"#GRW|1|2|5000|10000|6000|3000|1000|0|0|0|0|1").has_value());
    CHECK_FALSE(ParseInfo(L"#GRW|2|2|5000|10000|6000|3000|1000|0|0|0|0|1|").has_value());
    CHECK_FALSE(ParseInfo(L"#GRW|1|-2|5000|10000|6000|3000|1000|0|0|0|0|1|").has_value());
    CHECK_FALSE(ParseInfo(L"#GRW|1|2|5000|10000|6000|x|1000|0|0|0|0|1|").has_value());
    CHECK_FALSE(ParseInfo(L"#GRW|1|2|5000|10000|6000|3000|1000|0|0|0|yes|1|").has_value());
    CHECK_FALSE(ParseInfo(L"#GRW|1|2147483648|5000|10000|6000|3000|1000|0|0|0|0|1|").has_value());
    CHECK_FALSE(ParseInfo(L"#GRS|1|2|3|4|5").has_value());
    CHECK_FALSE(ParseInfo(L"#GRWK|1|Done.").has_value());
}

TEST_CASE("The Grand stats window answer gives the result and the text")
{
    const auto good = ParseAnswer(L"#GRWK|1|Grand stat points put in: str 100. 4,900 free.");
    REQUIRE(good.has_value());
    CHECK(good->succeeded);
    CHECK(good->text == L"Grand stat points put in: str 100. 4,900 free.");

    const auto bad = ParseAnswer(L"#GRWK|0|No | bar\r\n");
    REQUIRE(bad.has_value());
    CHECK_FALSE(bad->succeeded);
    CHECK(bad->text == L"No | bar");

    CHECK(ParseAnswer(L"#GRWK|0|")->text.empty());
    CHECK_FALSE(ParseAnswer(L"#GRWK|").has_value());
    CHECK_FALSE(ParseAnswer(L"#GRWK|1").has_value());
    CHECK_FALSE(ParseAnswer(L"#GRWK|2|x").has_value());
    CHECK_FALSE(ParseAnswer(L"#GRW|1|x").has_value());
}

TEST_CASE("The Grand stats window's change line names the non-zero stats in the server's order")
{
    CHECK(ApplyCommand({100, 50, 0, 0, 0}, false) == L"/grstats win str 100 agi 50");
    CHECK(ApplyCommand({0, 0, 0, 7, 3}, true) == L"/grstats win ene 7 cmd 3");
    // Command only for a class with it.
    CHECK(ApplyCommand({0, 0, 0, 7, 3}, false) == L"/grstats win ene 7");
    CHECK(ApplyCommand({0, 0, 0, 0, 3}, false).empty());
    CHECK(ApplyCommand({0, 0, 0, 0, 0}, true).empty());
    CHECK(ApplyCommand({1, 2, 3, 4, 5}, true) == L"/grstats win str 1 agi 2 vit 3 ene 4 cmd 5");
}

TEST_CASE("The Grand stats window checks the sum against the free points")
{
    CHECK(CheckAdd({0, 0, 0, 0, 0}, 100, true) == AddCheck::Nothing);
    CHECK(CheckAdd({0, 0, 0, 0, 50}, 100, false) == AddCheck::Nothing);
    CHECK(CheckAdd({60, 40, 0, 0, 0}, 100, false) == AddCheck::Ok);
    CHECK(CheckAdd({60, 41, 0, 0, 0}, 100, false) == AddCheck::TooMany);
    CHECK(CheckAdd({60, 40, 0, 0, 1}, 100, true) == AddCheck::TooMany);
    CHECK(CheckAdd({60, 40, 0, 0, 1}, 100, false) == AddCheck::Ok);
    CHECK(CheckAdd({2147483647, 2147483647, 0, 0, 0}, 2147483647, false) == AddCheck::TooMany);

    CHECK(AllFor({0, 0, 0, 0, 0}, Strength, 6000, false) == 6000);
    CHECK(AllFor({1000, 500, 0, 0, 0}, Vitality, 6000, false) == 4500);
    // The field's own value doesn't count: "all" sets it, it doesn't add to it.
    CHECK(AllFor({1000, 500, 0, 0, 0}, Strength, 6000, false) == 5500);
    CHECK(AllFor({5000, 2000, 0, 0, 0}, Energy, 6000, false) == 0);
    CHECK(AllFor({0, 0, 0, 0, 0}, Command, 6000, false) == 0);
    CHECK(AllFor({0, 0, 0, 0, 100}, Strength, 6000, false) == 6000);
    CHECK(AllFor({0, 0, 0, 0, 100}, Strength, 6000, true) == 5900);
}

TEST_CASE("The Grand stats window state opens, answers and forgets")
{
    using Clock = State::Clock;
    State state;
    const auto now = Clock::now();

    CHECK_FALSE(state.Take(L"Hello"));
    CHECK_FALSE(state.Take(L"#GRS|1|2|3|4|5"));
    CHECK_FALSE(state.HasInfo());

    // An update of a window that isn't open opens nothing.
    CHECK(state.Take(L"#GRW|0|1|5000|5000|5000|0|0|0|0|0|0|1|"));
    CHECK(state.HasInfo());
    CHECK_FALSE(state.TakeOpenRequest());

    CHECK(state.Take(L"#GRW|1|1|5000|5000|4900|100|0|0|0|0|0|1|"));
    CHECK(state.GetInfo().free == 4900);
    CHECK(state.TakeOpenRequest());
    CHECK_FALSE(state.TakeOpenRequest());

    // A malformed line stays out of the chat and changes nothing.
    CHECK(state.Take(L"#GRW|1|x"));
    CHECK(state.GetInfo().free == 4900);
    CHECK_FALSE(state.TakeOpenRequest());

    state.Sent(now);
    CHECK(state.IsBusy(now));
    CHECK(state.IsBusy(now + State::BusyTimeout));
    CHECK_FALSE(state.IsBusy(now + State::BusyTimeout + std::chrono::seconds(1)));
    const int answers = state.Answers();
    CHECK(state.Take(L"#GRWK|0|Not enough free Grand stat points."));
    CHECK_FALSE(state.IsBusy(now));
    CHECK(state.Answers() == answers + 1);
    CHECK_FALSE(state.LastAnswerSucceeded());
    CHECK(state.LastAnswerText() == L"Not enough free Grand stat points.");
    CHECK(state.Take(L"#GRWK|1|Done."));
    CHECK(state.LastAnswerSucceeded());
    CHECK(state.Answers() == answers + 2);

    state.Sent(now);
    CHECK(state.Take(L"#GRW|1|1|5000|5000|4900|100|0|0|0|0|0|1|"));
    state.Reset();
    CHECK_FALSE(state.HasInfo());
    CHECK_FALSE(state.TakeOpenRequest());
    CHECK_FALSE(state.IsBusy(now));
    CHECK(state.LastAnswerText().empty());
}

TEST_CASE("The Grand stats window asks again after the hero walks into or out of a safe zone")
{
    using namespace std::chrono_literals;
    const auto start = SafeZoneWatch::Clock::time_point{} + 1h;
    State state;
    CHECK(state.Infos() == 0);
    CHECK(state.Take(L"#GRW|0|1|5000|5000|4900|100|0|0|0|0|0|1|"));
    CHECK(state.Take(L"#GRW|1|x"));
    CHECK(state.Infos() == 1);
    constexpr auto settle = SafeZoneWatch::SettleTime;
    constexpr auto gap = SafeZoneWatch::RefreshGap;
    SafeZoneWatch watch;
    watch.Start(true);
    int infos = 0;

    // The same flag never asks.
    CHECK_FALSE(watch.Update(true, true, infos, start));
    CHECK_FALSE(watch.Update(true, true, infos, start + 10s));

    // Out of town: asks once the flag stayed for SettleTime, and once only while the answer comes.
    const auto left = start + 20s;
    CHECK_FALSE(watch.Update(false, true, infos, left));
    CHECK_FALSE(watch.Update(false, true, infos, left + settle - 1ms));
    CHECK(watch.Update(false, true, infos, left + settle));
    CHECK_FALSE(watch.Update(false, true, infos, left + 1s));
    ++infos; // the server's "#GRW|0|..."
    CHECK_FALSE(watch.Update(false, true, infos, left + 2s));
    CHECK_FALSE(watch.Update(false, true, infos, left + 20s));

    // A step back into town and out again before it settles asks nothing.
    const auto edge = left + 30s;
    CHECK_FALSE(watch.Update(true, true, infos, edge));
    CHECK_FALSE(watch.Update(false, true, infos, edge + 100ms));
    CHECK_FALSE(watch.Update(false, true, infos, edge + 2s));

    // Back in town soon after the last ask: waits for RefreshGap.
    SafeZoneWatch quick;
    quick.Start(true);
    int quickInfos = 0;
    CHECK_FALSE(quick.Update(false, true, quickInfos, left));
    CHECK(quick.Update(false, true, quickInfos, left + settle));
    ++quickInfos;
    const auto back = left + settle + 1s;
    CHECK_FALSE(quick.Update(true, true, quickInfos, back));
    CHECK_FALSE(quick.Update(true, true, quickInfos, back + settle));
    CHECK(quick.Update(true, true, quickInfos, left + settle + gap));

    // While a change awaits its answer the ask waits, then goes.
    SafeZoneWatch busy;
    busy.Start(false);
    CHECK_FALSE(busy.Update(true, false, 0, start));
    CHECK_FALSE(busy.Update(true, false, 0, start + 5s));
    CHECK(busy.Update(true, true, 0, start + 6s));

    // No "#GRW" for an ask (the limit refused it): asked again after RefreshGap, MaxTries times at most.
    SafeZoneWatch refused;
    refused.Start(true);
    CHECK_FALSE(refused.Update(false, true, 0, start));
    auto at = start + settle;
    for (int i = 0; i < SafeZoneWatch::MaxTries; ++i, at += gap)
    {
        CHECK(refused.Update(false, true, 0, at));
        CHECK_FALSE(refused.Update(false, true, 0, at + gap - 1ms));
    }
    CHECK_FALSE(refused.Update(false, true, 0, at + 1min));
    // Back in town (what the server last said): nothing to ask; out again asks anew.
    CHECK_FALSE(refused.Update(true, true, 0, at + 2min));
    CHECK_FALSE(refused.Update(false, true, 0, at + 3min));
    CHECK(refused.Update(false, true, 0, at + 3min + settle));

    // Opening again starts from the flag then.
    busy.Start(false);
    CHECK_FALSE(busy.Update(false, true, 0, start + 20s));

    // A step back while the ask is out waits for its answer (which is for the other side), then asks once more.
    SafeZoneWatch flip;
    flip.Start(true);
    int flipInfos = 0;
    CHECK_FALSE(flip.Update(false, true, flipInfos, start));
    CHECK(flip.Update(false, true, flipInfos, start + settle));
    CHECK_FALSE(flip.Update(true, true, flipInfos, start + settle + 100ms));
    CHECK_FALSE(flip.Update(true, true, flipInfos, start + settle + 1s));
    ++flipInfos; // the answer for "out of town"
    CHECK_FALSE(flip.Update(true, true, flipInfos, start + settle + 2s));
    CHECK(flip.Update(true, true, flipInfos, start + settle + gap));
    ++flipInfos; // the answer for the town
    CHECK_FALSE(flip.Update(true, true, flipInfos, start + 10s));
    CHECK_FALSE(flip.Update(true, true, flipInfos, start + 20s));
}

TEST_CASE("The Grand stats window keeps the refresh's refusal out of the hint")
{
    using namespace std::chrono_literals;
    const auto start = State::Clock::time_point{} + 1h;
    State state;
    CHECK(state.Take(L"#GRW|0|1|5000|5000|5000|0|0|0|0|0|0|1|"));
    const int answers = state.Answers();

    // Refused: no answer counted, no hint.
    state.RefreshSent(start);
    CHECK(state.Take(L"#GRWK|0|Too many requests, try again in 5 s."));
    CHECK(state.Answers() == answers);
    CHECK(state.LastAnswerText().empty());

    // A change sent after the refresh: the refresh's refusal comes first and leaves the change busy.
    state.RefreshSent(start + 10s);
    state.Sent(start + 10s + 100ms);
    CHECK(state.Take(L"#GRWK|0|Too many requests, try again in 5 s."));
    CHECK(state.IsBusy(start + 11s));
    CHECK(state.Answers() == answers);
    CHECK(state.Take(L"#GRWK|1|Done."));
    CHECK_FALSE(state.IsBusy(start + 11s));
    CHECK(state.Answers() == answers + 1);

    // Answered by its "#GRW": the next answer is the change's.
    state.RefreshSent(start + 20s);
    CHECK(state.Take(L"#GRW|0|1|5000|5000|5000|0|0|0|0|0|0|1|"));
    state.Sent(start + 21s);
    CHECK(state.Take(L"#GRWK|0|No."));
    CHECK(state.Answers() == answers + 2);

    // No answer at all: a change RefreshAnswerTime later is not taken for its refusal.
    state.RefreshSent(start + 30s);
    state.Sent(start + 30s + State::RefreshAnswerTime);
    CHECK(state.Take(L"#GRWK|0|No."));
    CHECK(state.Answers() == answers + 3);

    // A change answered late (after BusyTimeout) while a refresh is out: its success still counts.
    state.RefreshSent(start + 35s);
    CHECK(state.Take(L"#GRWK|1|Done."));
    CHECK(state.Answers() == answers + 4);
    CHECK(state.LastAnswerSucceeded());
    CHECK(state.Take(L"#GRW|0|1|5000|5000|5000|0|0|0|0|0|0|1|"));

    // Reset forgets it.
    state.RefreshSent(start + 40s);
    state.Reset();
    state.Sent(start + 40s);
    CHECK(state.Take(L"#GRWK|1|Done."));
    CHECK(state.Answers() == answers + 5);
}
