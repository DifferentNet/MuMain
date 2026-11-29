#include <doctest.h>

#include "UI/Mobile/PotionKind.h"

using UI::Mobile::ClassifyPotion;
using UI::Mobile::PotionKind;
using UI::Mobile::ShowsSparePotion;
using UI::Mobile::SpareRowFitsAbove;
using UI::Mobile::SpareRowLiftUnits;

TEST_CASE("an empty potion button has no kind")
{
    CHECK(ClassifyPotion(false, false, false, false, false) == PotionKind::None);
    CHECK(ClassifyPotion(false, true, false, false, false) == PotionKind::None);
}

TEST_CASE("a potion button takes the kind of the potion bound to it")
{
    CHECK(ClassifyPotion(true, true, false, false, false) == PotionKind::Heal);
    CHECK(ClassifyPotion(true, false, true, false, false) == PotionKind::Mana);
    CHECK(ClassifyPotion(true, false, false, true, false) == PotionKind::Shield);
    CHECK(ClassifyPotion(true, false, false, false, true) == PotionKind::Complex);
    CHECK(ClassifyPotion(true, false, false, false, false) == PotionKind::Other);
}

TEST_CASE("a complex potion wins over the single kinds, shield over healing and mana")
{
    CHECK(ClassifyPotion(true, true, false, true, true) == PotionKind::Complex);
    CHECK(ClassifyPotion(true, true, true, true, false) == PotionKind::Shield);
    CHECK(ClassifyPotion(true, true, true, false, false) == PotionKind::Heal);
}

TEST_CASE("the potion kinds keep the numbers the markup tests")
{
    CHECK(static_cast<int>(PotionKind::None) == 0);
    CHECK(static_cast<int>(PotionKind::Heal) == 1);
    CHECK(static_cast<int>(PotionKind::Mana) == 2);
    CHECK(static_cast<int>(PotionKind::Shield) == 3);
    CHECK(static_cast<int>(PotionKind::Complex) == 4);
}

TEST_CASE("round 34: the phone shows the spare potion buttons E and R only while their hotkey holds an item")
{
    CHECK_FALSE(ShowsSparePotion(PotionKind::None, 0));
    CHECK(ShowsSparePotion(PotionKind::Heal, 1));
    CHECK(ShowsSparePotion(PotionKind::Mana, 9));
    CHECK(ShowsSparePotion(PotionKind::Shield, 3));
    CHECK(ShowsSparePotion(PotionKind::Complex, 255));
    // An antidote or an elixir on E: shown, untinted.
    CHECK(ShowsSparePotion(PotionKind::Other, 1));
    // A bound potion run out hides (Q and W stay, dimmed); an empty hotkey too.
    CHECK_FALSE(ShowsSparePotion(ClassifyPotion(true, true, false, false, false), 0));
    CHECK_FALSE(ShowsSparePotion(ClassifyPotion(false, false, false, false, false), 0));
}

TEST_CASE("round 34: the spare row's lift holds Q's count, which keeps its size on the screen below 100 %")
{
    CHECK(SpareRowLiftUnits(100) == doctest::Approx(66.f));
    CHECK(SpareRowLiftUnits(130) == doctest::Approx(66.f));
    CHECK(SpareRowLiftUnits(90) == doctest::Approx(68.f));
    CHECK(SpareRowLiftUnits(80) == doctest::Approx(70.5f));
    CHECK(SpareRowLiftUnits(60) == doctest::Approx(78.f));
    // touch_controls.rcss: E's bottom is Q's (196) plus the lift.
    CHECK(196.f + SpareRowLiftUnits(70) == doctest::Approx(269.71f).epsilon(0.001));
}

TEST_CASE("round 34: E and R go above Q and W where the hero frame leaves room, else beside them")
{
    // 874x402 at 100 %: the hero frame ends 83 px down, Q starts 158 px down (one unit a pixel).
    CHECK(SpareRowFitsAbove(83.f, 158.f, 1.f, 100, 4.f));
    // At 130 % Q already reaches the hero frame.
    CHECK_FALSE(SpareRowFitsAbove(98.f, 95.f, 1.256f, 130, 5.f));
    // Just enough room, and a pixel short of it.
    CHECK(SpareRowFitsAbove(88.f, 158.f, 1.f, 100, 4.f));
    CHECK_FALSE(SpareRowFitsAbove(89.f, 158.f, 1.f, 100, 4.f));
    // Below 100 % the row is taller in units (the count keeps its size), on smaller units.
    CHECK(SpareRowFitsAbove(83.f, 200.f, 0.6f, 60, 2.4f));
}
