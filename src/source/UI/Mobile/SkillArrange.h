// Putting skills on the five skill buttons of the touch controls (UI/HUD/TouchControls' skill
// picker): the hotkeys the buttons stand for, a skill moved onto one, and the picker's pages.
//
// The sums only; the picker reads and writes the hotkeys through CSkillList.
#pragma once

#include <array>

namespace UI::Mobile::SkillArrange
{
// The keyboard's ten skill hotkeys, indexed by their digit (1-9, then 0). Each holds what the skill
// list's hotkeys hold: a skill's index in the character's list or a pet command, NoSkill when empty.
inline constexpr int HotKeyCount = 10;
inline constexpr int NoSkill = -1;
using HotKeys = std::array<int, HotKeyCount>;

// The skill buttons stand for five hotkeys: 1-5, or 6-9 and 0 as the upper set (the touch controls
// keep their own set, which the current skill does not switch). A pad alone has four more buttons:
// a sixth (RT + B, pad round 3) for hotkey 6 and the seventh to ninth (RB + X, Y, B, pad round 6)
// for hotkeys 7-9, all in the lower set. The upper set has no hotkey left for them, so there they
// stand for 1 (empty by the set's rule) and the pad hides them.
inline constexpr int TouchSlotCount = 5;
inline constexpr int SlotCount = 9;

[[nodiscard]] constexpr int HotKeyOfSlot(int slot, bool upperSet)
{
    if (slot >= TouchSlotCount)
        return upperSet ? 1 : slot + 1;
    const int hotKey = (upperSet ? 6 : 1) + slot;
    return hotKey == HotKeyCount ? 0 : hotKey;
}

// Round 34: whether the phone's skill buttons show the upper set. While both sets hold a skill they show the
// page the player turned to with the page button (`upperChosen`, kept per character); while one set holds
// nothing the old rule still picks: the upper set only when it alone holds a skill. A page turned to by
// hand this session (`turnedByHand`) stays even while it is empty, so its buttons can be filled.
[[nodiscard]] constexpr bool ShowsUpperSet(bool upperChosen, bool turnedByHand, bool lowerHolds, bool upperHolds)
{
    if (turnedByHand || (lowerHolds && upperHolds))
        return upperChosen;
    return !lowerHolds && upperHolds;
}

// The hotkey that holds a skill, or -1.
[[nodiscard]] int HotKeyOf(const HotKeys& keys, int skill);

// The hotkeys once `skill` goes on hotkey `target`. A skill on another hotkey already leaves it, and
// what `target` held takes its place there (the two swap); with the skill on no hotkey, what `target`
// held comes off. NoSkill empties `target`.
[[nodiscard]] HotKeys Placed(HotKeys keys, int target, int skill);

// The first slot after `from`, round the first `slots` buttons, whose hotkey is empty; `from` when
// the others are all taken.
[[nodiscard]] int NextEmptySlot(const HotKeys& keys, bool upperSet, int from, int slots = TouchSlotCount);

// How many entries fit a box in rows and columns with `gap` between them; at least one.
[[nodiscard]] int PageCapacity(float boxWidth, float boxHeight, float entryWidth, float entryHeight, float gap);

// How many pages `entries` entries fill at `perPage` a page; at least one.
[[nodiscard]] int PageCount(int entries, int perPage);
} // namespace UI::Mobile::SkillArrange
