#pragma once

#include <RmlUi/Core/Types.h>

#include <vector>

namespace mu::ui::window
{
// A line of the Grand stat points window's own text: what it says and the size the native renderer would have shrunk
// it to for its box. Where it sits and its colour are the theme's.
struct GrandStatsLine
{
    Rml::String text;
    float textPx = 0.f;

    bool operator==(const GrandStatsLine&) const = default;
};

// A stat's row: its name and the points put in. The add field is the model's addN_text (one per row, grand_stats.rml).
struct GrandStatsRow
{
    GrandStatsLine name;
    GrandStatsLine invested;

    bool operator==(const GrandStatsRow&) const = default;
};

struct GrandStatsRmlModel
{
    GrandStatsLine title;
    // The Grand Resets and the points per Grand Reset, or the "asking" / "no answer" text while there is no data.
    GrandStatsLine counts;
    // The total and the free points.
    GrandStatsLine points;
    bool hasInfo = false;
    // The Dark Lord's command row is shown.
    bool hasCommand = false;
    // The buttons that change the points are on (a safe zone, no answer awaited).
    bool canChange = false;
    // Reset all is on: the points can change and some are put in.
    bool canReset = false;

    GrandStatsLine headStat;
    GrandStatsLine headInvested;
    GrandStatsLine headAdd;
    // Strength, agility, vitality, energy, command.
    std::vector<GrandStatsRow> rows;
    Rml::String add0Text;
    Rml::String add1Text;
    Rml::String add2Text;
    Rml::String add3Text;
    Rml::String add4Text;

    GrandStatsLine plus100Label;
    GrandStatsLine plus1000Label;
    GrandStatsLine allLabel;
    GrandStatsLine applyLabel;
    GrandStatsLine resetLabel;
    GrandStatsLine shopLabel;

    // The last answer, the client's own check or "waiting", on as many lines as it needs (3 at most): 0 info, 1 good,
    // 2 bad.
    std::vector<GrandStatsLine> hint;
    int hintKind = 0;
    // Why the points can't be changed here (the server's reason), on up to 2 lines.
    std::vector<GrandStatsLine> whyNot;

    float fieldPx = 0.f;
    Rml::String exitTooltip;
};
} // namespace mu::ui::window
