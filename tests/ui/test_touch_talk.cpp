#include <doctest.h>

#include "UI/HUD/TouchTalk.h"

using UI::HUD::TouchTalk::Talks;

TEST_CASE("round 34: Attack talks only with an NPC near")
{
    CHECK_FALSE(Talks(true, false, false, false));
    CHECK_FALSE(Talks(false, false, false, false));
}

TEST_CASE("round 34: in a safe zone Attack talks whatever lies around")
{
    CHECK(Talks(true, false, false, true));
    CHECK(Talks(true, true, false, true));
    CHECK(Talks(true, false, true, true));
    CHECK(Talks(true, true, true, true));
}

TEST_CASE("round 34: outside a safe zone a foe or a drop keeps Attack an attack")
{
    CHECK(Talks(false, false, false, true));
    CHECK_FALSE(Talks(false, true, false, true));
    CHECK_FALSE(Talks(false, false, true, true));
    CHECK_FALSE(Talks(false, true, true, true));
}

TEST_CASE("round 34: the NPC is looked for as far as the pad's A looks")
{
    CHECK(UI::HUD::TouchTalk::NpcReach == 6);
}
