#pragma once

#include <array>

// The Grand Reset shop's class filter (MU Skynet, ghinzuro 2026-11-28: All, DW, DK, Elf, MG, DL): which pieces a class
// can wear, by the item's class requirements (ITEM_ATTRIBUTE::RequireClass; 0: not that class), as wearing is checked
// (IsRequireEquipItem): the Magic Gladiator also wears what both the Dark Wizard and the Dark Knight can.
// No game in it (tests/gamelogic/test_grand_shop_class_filter.cpp); UI/Events/GrandShopWindow.cpp uses it.
namespace GameLogic::GrandShop
{
enum class ClassFilter
{
    All = 0,
    Wizard,
    Knight,
    Elf,
    MagicGladiator,
    DarkLord,
    Count,
};

inline constexpr int ClassFilterCount = static_cast<int>(ClassFilter::Count);

// RequireClass by the game's base class: 0 Dark Wizard, 1 Dark Knight, 2 Elf, 3 Magic Gladiator, 4 Dark Lord, 5 Summoner,
// 6 Rage Fighter.
using ClassRequirements = std::array<unsigned char, 7>;

// The class of the filter can wear the item; every item fits All.
[[nodiscard]] bool Fits(const ClassRequirements& required, ClassFilter filter);
} // namespace GameLogic::GrandShop
