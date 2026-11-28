#include "doctest.h"

#include <string>
#include <vector>

#include "GameLogic/Commands/GmAncientSets.h"

using namespace GameLogic::GmPanel::AncientSets;

namespace
{
Piece MakePiece(int index, int maxLevel, bool skill, bool luck, int optionMaxLevel, std::vector<int> bonusLevels)
{
    Piece piece;
    piece.Index = index;
    piece.MaxLevel = maxLevel;
    piece.Skill = skill;
    piece.Luck = luck;
    piece.OptionMaxLevel = optionMaxLevel;
    piece.BonusLevels = std::move(bonusLevels);
    return piece;
}
} // namespace

TEST_CASE("The ancient sets list comes whole between its header and footer")
{
    Lines lines;
    CHECK_FALSE(lines.SetsReceived());

    CHECK(lines.Take(L"#GMS0|2"));
    CHECK(lines.Take(L"#GMS|1|Anubis|0|1|4"));
    CHECK(lines.Take(L"#GMS|2|Bragi|1|2|5\r\n"));
    CHECK(lines.SetsVersion() == 0);
    CHECK(lines.Take(L"#GMS.|"));

    REQUIRE(lines.SetsReceived());
    CHECK(lines.SetsVersion() == 1);
    REQUIRE(lines.Sets().size() == 2);
    CHECK(lines.Sets()[0] == Set{1, L"Anubis", false, 1, 4});
    CHECK(lines.Sets()[1] == Set{2, L"Bragi", true, 2, 5});

    // A new list replaces the old one only once it is complete.
    CHECK(lines.Take(L"#GMS0|1"));
    CHECK(lines.Take(L"#GMS|1|Warrior|0|2|5"));
    CHECK(lines.Sets().size() == 2);
    CHECK(lines.Take(L"#GMS.|"));
    REQUIRE(lines.Sets().size() == 1);
    CHECK(lines.Sets()[0].Name == L"Warrior");
    CHECK(lines.SetsVersion() == 2);
}

TEST_CASE("Bad set lines are skipped and other lines are left alone")
{
    Lines lines;
    CHECK_FALSE(lines.Take(L"#GMI0|1|2|Sword|15|1|1|0|50"));
    CHECK_FALSE(lines.Take(L"#GMP|Name|acc|DK|400|10|0|1|1|5|"));
    CHECK_FALSE(lines.Take(L"hello"));

    // A set before the header: its list's start was lost.
    CHECK(lines.Take(L"#GMS|1|Anubis|0|1|4"));
    CHECK(lines.Take(L"#GMS0|5"));
    CHECK(lines.Take(L"#GMS|x|Anubis|0|1|4"));
    CHECK(lines.Take(L"#GMS|2||0|1|4"));
    CHECK(lines.Take(L"#GMS|3|Gaia|0|4|0"));
    CHECK(lines.Take(L"#GMS|4|Gaia|0|4"));
    CHECK(lines.Take(L"#GMS|5|Gaia|0|4|3|more"));
    CHECK(lines.Take(L"#GMS.|"));
    REQUIRE(lines.Sets().size() == 1);
    CHECK(lines.Sets()[0].Index == 5);
}

TEST_CASE("A set's pieces belong to the oldest set asked for")
{
    Lines lines;
    lines.Asked(3);
    lines.Asked(7);

    CHECK(lines.Take(L"#GMSP|0|7|5|1|15|0|1|4|1,2"));
    CHECK(lines.Take(L"#GMSP|1|13|8|2|4|0|0|0|"));
    CHECK(lines.Take(L"#GMS.|"));

    CHECK(lines.PiecesSet() == 3);
    CHECK(lines.PiecesVersion() == 1);
    REQUIRE(lines.Pieces().size() == 2);
    const Piece& armour = lines.Pieces()[0];
    CHECK(armour.Group == 7);
    CHECK(armour.Number == 5);
    CHECK(armour.Discriminator == 1);
    CHECK(armour.MaxLevel == 15);
    CHECK_FALSE(armour.Skill);
    CHECK(armour.Luck);
    CHECK(armour.OptionMaxLevel == 4);
    CHECK(armour.BonusLevels == std::vector<int>{1, 2});
    CHECK(armour.HasBonus(2));
    const Piece& ring = lines.Pieces()[1];
    CHECK(ring.Discriminator == 2);
    CHECK(ring.BonusLevels.empty());
    CHECK_FALSE(ring.HasBonus(1));

    CHECK(lines.Take(L"#GMSP|0|0|1|1|15|1|1|4|1"));
    CHECK(lines.Take(L"#GMS.|"));
    CHECK(lines.PiecesSet() == 7);
    CHECK(lines.PiecesVersion() == 2);
}

TEST_CASE("A refused set gives its place in the queue to the next one")
{
    Lines lines;
    lines.Asked(99);
    lines.Asked(4);
    lines.Refused();

    CHECK(lines.Take(L"#GMSP|0|7|5|1|15|0|1|4|1,2"));
    CHECK(lines.Take(L"#GMS.|"));
    CHECK(lines.PiecesSet() == 4);

    // More refusals than requests change nothing.
    lines.Refused();
    lines.Refused();
    CHECK(lines.PiecesSet() == 4);
}

TEST_CASE("Pieces cut off by a refusal don't go to the next set")
{
    Lines lines;
    lines.Asked(3);
    lines.Asked(4);

    // Set 3's answer fails after one piece: the server sends its refusal and no "#GMS.|".
    CHECK(lines.Take(L"#GMSP|0|7|5|1|15|0|1|4|1,2"));
    lines.Refused();

    CHECK(lines.Take(L"#GMSP|0|8|5|1|15|0|1|4|1,2"));
    CHECK(lines.Take(L"#GMSP|1|9|5|1|15|0|1|4|1,2"));
    CHECK(lines.Take(L"#GMS.|"));
    CHECK(lines.PiecesSet() == 4);
    REQUIRE(lines.Pieces().size() == 2);
    CHECK(lines.Pieces()[0].Group == 8);
    CHECK(lines.Pieces()[1].Group == 9);
}

TEST_CASE("Bad piece lines are skipped, bad bonus levels left out")
{
    Lines lines;
    lines.Asked(1);
    CHECK(lines.Take(L"#GMSP|0|7|5|1|15|0|1|4|1,3,x,2"));
    CHECK(lines.Take(L"#GMSP|1|7|5|1|15|0|1"));
    CHECK(lines.Take(L"#GMSP|31|7|5|1|15|0|1|4|1"));
    CHECK(lines.Take(L"#GMSP|x|7|5|1|15|0|1|4|1"));
    CHECK(lines.Take(L"#GMSP|2|16|5|1|15|0|1|4|1"));
    CHECK(lines.Take(L"#GMSP|3|7|512|1|15|0|1|4|1"));
    CHECK(lines.Take(L"#GMS.|"));
    REQUIRE(lines.Pieces().size() == 1);
    CHECK(lines.Pieces()[0].BonusLevels == std::vector<int>{1, 2});
}

TEST_CASE("Reset forgets the sets and the pieces, the versions keep counting")
{
    Lines lines;
    lines.Asked(1);
    lines.Take(L"#GMS0|1");
    lines.Take(L"#GMS|1|Anubis|0|1|4");
    lines.Take(L"#GMS.|");
    lines.Take(L"#GMSP|0|7|5|1|15|0|1|4|1,2");
    lines.Take(L"#GMS.|");

    lines.Reset();
    CHECK_FALSE(lines.SetsReceived());
    CHECK(lines.Sets().empty());
    CHECK(lines.Pieces().empty());
    CHECK(lines.PiecesSet() == 0);
    CHECK(lines.SetsVersion() == 2);
    CHECK(lines.PiecesVersion() == 2);

    // The queue went with it: pieces without a request belong to no set.
    lines.Take(L"#GMSP|0|7|5|1|15|0|1|4|1,2");
    lines.Take(L"#GMS.|");
    CHECK(lines.PiecesSet() == 0);
}

TEST_CASE("The class filter picks the sets with a piece for the class")
{
    CHECK(FilterBit(0) == 0);
    CHECK(FilterBit(1) == 1);
    CHECK(FilterBit(2) == 2);
    CHECK(FilterBit(3) == 4);
    CHECK(FilterBit(4) == 8);
    CHECK(FilterBit(5) == 16);
    CHECK(FilterBit(6) == 0);
    CHECK(FilterBit(-1) == 0);

    const Set knight{1, L"Bragi", true, 2 | 8, 5};
    CHECK(Fits(knight, 0));
    CHECK(Fits(knight, 2));
    CHECK(Fits(knight, 8));
    CHECK_FALSE(Fits(knight, 1));
    CHECK_FALSE(Fits(knight, 16));
}

TEST_CASE("Piece masks")
{
    CHECK(AllPieces(0) == 0);
    CHECK(AllPieces(1) == 1);
    CHECK(AllPieces(5) == 0b11111);
    CHECK(AllPieces(31) == 0x7FFFFFFF);
    CHECK(AllPieces(40) == 0x7FFFFFFF);

    CHECK(PickedCount(0, 5) == 0);
    CHECK(PickedCount(0b10101, 5) == 3);
    CHECK(PickedCount(0b11111, 3) == 3);
}

TEST_CASE("The limits are the most any picked piece can have")
{
    const std::vector<Piece> pieces{
        MakePiece(0, 15, false, true, 4, {1, 2}),
        MakePiece(1, 4, false, false, 0, {1, 2}),
        MakePiece(2, 15, true, true, 3, {1}),
    };

    CHECK(LimitsOf(pieces, 0) == Limits{});
    CHECK(LimitsOf(pieces, 0b010) == Limits{4, 0, false, false, 2});
    CHECK(LimitsOf(pieces, 0b100) == Limits{15, 3, true, true, 1});
    CHECK(LimitsOf(pieces, 0b111) == Limits{15, 4, true, true, 2});
    // Bits beyond the set pick nothing.
    CHECK(LimitsOf(pieces, 0b1000) == Limits{});
}

TEST_CASE("One choice is cut to what each piece can have, as on the server")
{
    const Choice all{15, 4, true, true, 2};
    CHECK(Fit(all, MakePiece(0, 15, false, true, 4, {1, 2})) == Choice{15, 4, true, false, 2});
    CHECK(Fit(all, MakePiece(1, 4, false, false, 0, {1, 2})) == Choice{4, 0, false, false, 2});
    CHECK(Fit(all, MakePiece(2, 15, true, true, 3, {1})) == Choice{15, 3, true, true, 1});
    CHECK(Fit(Choice{15, 4, true, true, 1}, MakePiece(2, 15, true, true, 3, {1})) == Choice{15, 3, true, true, 1});
    CHECK(Fit(all, MakePiece(3, 0, false, false, 0, {})) == Choice{});
    CHECK(Fit(Choice{7, 2, false, false, 0}, MakePiece(2, 15, true, true, 3, {1})) == Choice{7, 2, false, false, 0});
}

TEST_CASE("The make request carries every value, without the reason")
{
    CHECK(MakeRequest(3, 31, Choice{15, 4, true, true, 2}, L"@me") == L"mkset 3 31 15 4 1 1 2 @me");
    CHECK(MakeRequest(1, 1, Choice{}, L"Hexfire") == L"mkset 1 1 0 0 0 0 0 Hexfire");
    // Out of range values go out at their ends.
    CHECK(MakeRequest(2, 5, Choice{20, -1, false, true, 3}, L"@ground") == L"mkset 2 5 15 0 0 1 2 @ground");
}
