#include "doctest.h"

#include "GameLogic/Events/GrandShopClassFilter.h"

using namespace GameLogic::GrandShop;

TEST_CASE("The Grand Reset shop's class filter shows what the class wears")
{
    // A Dark Knight set piece, a Dark Wizard one, an Elf one, a Dark Lord one.
    const ClassRequirements knight{0, 1, 0, 0, 0, 0, 0};
    const ClassRequirements wizard{1, 0, 0, 0, 0, 0, 0};
    const ClassRequirements elf{0, 0, 1, 0, 0, 0, 0};
    const ClassRequirements lord{0, 0, 0, 0, 1, 0, 0};

    CHECK(Fits(knight, ClassFilter::Knight));
    CHECK_FALSE(Fits(knight, ClassFilter::Wizard));
    CHECK_FALSE(Fits(knight, ClassFilter::MagicGladiator));
    CHECK(Fits(wizard, ClassFilter::Wizard));
    CHECK_FALSE(Fits(wizard, ClassFilter::MagicGladiator));
    CHECK(Fits(elf, ClassFilter::Elf));
    CHECK_FALSE(Fits(elf, ClassFilter::DarkLord));
    CHECK(Fits(lord, ClassFilter::DarkLord));
    CHECK_FALSE(Fits(lord, ClassFilter::Knight));

    // Every piece fits All, also one no class wears.
    CHECK(Fits(knight, ClassFilter::All));
    CHECK(Fits(ClassRequirements{}, ClassFilter::All));
    CHECK_FALSE(Fits(ClassRequirements{}, ClassFilter::Knight));
    CHECK_FALSE(Fits(knight, ClassFilter::Count));
}

TEST_CASE("The Magic Gladiator wears its own pieces and what both the Dark Wizard and the Dark Knight wear")
{
    CHECK(Fits(ClassRequirements{0, 0, 0, 1, 0, 0, 0}, ClassFilter::MagicGladiator));
    // A second-class requirement (2) counts like the first.
    CHECK(Fits(ClassRequirements{2, 2, 0, 0, 0, 0, 0}, ClassFilter::MagicGladiator));
    CHECK(Fits(ClassRequirements{1, 1, 1, 0, 1, 0, 0}, ClassFilter::MagicGladiator));
    CHECK_FALSE(Fits(ClassRequirements{1, 0, 1, 0, 0, 0, 0}, ClassFilter::MagicGladiator));
    // A Summoner or Rage Fighter piece fits none of the filters but All.
    CHECK_FALSE(Fits(ClassRequirements{0, 0, 0, 0, 0, 1, 1}, ClassFilter::MagicGladiator));
    CHECK_FALSE(Fits(ClassRequirements{0, 0, 0, 0, 0, 1, 1}, ClassFilter::DarkLord));
}
