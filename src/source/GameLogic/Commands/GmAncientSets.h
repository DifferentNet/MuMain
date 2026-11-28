#pragma once

#include <deque>
#include <string>
#include <string_view>
#include <vector>

// The GM panel's ancient sets: the Items tab's mode Ancient, for admins only (ghinzuro 2026-11-28, "set and items").
// Without the game, so the tests can read the lines.
//
// The server's add-on (GmPanelAncient.cs) answers, as blue notices the GM panel keeps out of the chat:
//   "/gm ancsets":       "#GMS0|n", "#GMS|index|set name|top 0/1|class mask|pieces" per set, "#GMS.|"
//   "/gm ancset <index>": "#GMSP|piece|group|number|set type|max level|skill 0/1|luck 0/1|option max level|bonus
//                         levels" per piece, "#GMS.|"
//   "/gm mkset <set> <piece mask> <level> <option level> <luck 0/1> <skill 0/1> <bonus 0-2> <to> <reason>"
//     makes the picked pieces, each value cut to what the piece can have; into a bag all of them or none.
// A set's index counts from 1, a piece's from 0 (its bit in mkset's mask). The class mask has a bit per base class:
// 1 Dark Wizard, 2 Dark Knight, 4 Fairy Elf, 8 Magic Gladiator, 16 Dark Lord, 32 Summoner, 64 Rage Fighter. Option
// max level 0: the piece has no normal option. Bonus levels "1,2": the set's +5 and +10 stat bonus.
// Both answers end with the same "#GMS.|" and "#GMSP" names no set, so the pieces belong to the oldest "ancset" the
// server hasn't answered yet (Asked, Refused).
namespace GameLogic::GmPanel::AncientSets
{
inline constexpr int MaxLevel = 15;
inline constexpr int MaxOptionLevel = 15;
// The bonus levels: 1 = +5, 2 = +10.
inline constexpr int MaxBonus = 2;
// The piece mask is an int.
inline constexpr int MaxPieces = 31;
// The item groups and numbers a piece may name (the client's 16 groups of MAX_ITEM_INDEX 512 items).
inline constexpr int ItemGroupCount = 16;
inline constexpr int ItemNumberCount = 512;
// The class filter's choices: all, then Dark Wizard, Dark Knight, Fairy Elf, Magic Gladiator, Dark Lord.
inline constexpr int FilterCount = 6;

struct Set
{
    // From 1, what ancset and mkset send.
    int Index = 0;
    std::wstring Name;
    // One of the high-tier sets.
    bool Top = false;
    int ClassMask = 0;
    int Pieces = 0;

    bool operator==(const Set&) const = default;
};

struct Piece
{
    // From 0: its bit in mkset's mask.
    int Index = 0;
    int Group = 0;
    int Number = 0;
    // The set type the item carries (1 A, 2 B), as the game server sends an ancient item.
    int Discriminator = 0;
    int MaxLevel = 0;
    bool Skill = false;
    bool Luck = false;
    int OptionMaxLevel = 0;
    std::vector<int> BonusLevels;

    bool HasBonus(int level) const;
    bool operator==(const Piece&) const = default;
};

// One choice for every picked piece, or what one piece gets of it.
struct Choice
{
    int Level = 0;
    int OptionLevel = 0;
    bool Luck = false;
    bool Skill = false;
    int Bonus = 0;

    bool operator==(const Choice&) const = default;
};

// The most the picked pieces can have together: the steps' ends and whether luck and skill can be switched on.
struct Limits
{
    int MaxLevel = 0;
    int OptionMaxLevel = 0;
    bool Luck = false;
    bool Skill = false;
    int MaxBonus = 0;

    bool operator==(const Limits&) const = default;
};

// The class mask bit of the filter's choice; 0 for all (and for a choice out of range).
int FilterBit(int filter);
// Whether the set has a piece for the class (classBit 0: any set).
bool Fits(const Set& set, int classBit);
// The mask of a whole set of `count` pieces.
int AllPieces(int count);
// How many of the `count` pieces the mask picks.
int PickedCount(int mask, int count);
// What the picked pieces can have together (nothing when none is picked).
Limits LimitsOf(const std::vector<Piece>& pieces, int mask);
// What one piece gets of the choice, as the server cuts it (GmPanelAncientRules.Fit).
Choice Fit(const Choice& choice, const Piece& piece);
// "mkset <set> <mask> <level> <option level> <luck> <skill> <bonus> <to>": the request without its reason.
std::wstring MakeRequest(int set, int mask, const Choice& choice, std::wstring_view to);

// The answers to "ancsets" and "ancset", as they come.
class Lines
{
public:
    // Takes a "#GMS0|", "#GMS|", "#GMSP|" or "#GMS.|" line; false for any other.
    bool Take(std::wstring_view line);

    // "ancset <set>" was sent: its pieces are the next ones to come.
    void Asked(int set);
    // The server refused the oldest "ancset" (no such set, or it failed): no more pieces come for it, and any it
    // already sent are dropped.
    void Refused();

    const std::vector<Set>& Sets() const { return m_sets; }
    bool SetsReceived() const { return m_setsReceived; }
    // Counts up with every complete list of sets.
    int SetsVersion() const { return m_setsVersion; }

    // The pieces of the set PiecesSet() (0 before any came).
    const std::vector<Piece>& Pieces() const { return m_pieces; }
    int PiecesSet() const { return m_piecesSet; }
    // Counts up with every complete list of pieces.
    int PiecesVersion() const { return m_piecesVersion; }

    // Forgets everything, e.g. when the character changed; the versions keep counting up.
    void Reset();

private:
    enum class Receiving
    {
        Nothing,
        Sets,
        Pieces,
    };

    std::vector<Set> m_sets;
    bool m_setsReceived = false;
    int m_setsVersion = 0;
    std::vector<Piece> m_pieces;
    int m_piecesSet = 0;
    int m_piecesVersion = 0;

    Receiving m_receiving = Receiving::Nothing;
    std::vector<Set> m_setsIncoming;
    std::vector<Piece> m_piecesIncoming;
    // The sets asked for whose pieces haven't come yet, the oldest first.
    std::deque<int> m_asked;
};
} // namespace GameLogic::GmPanel::AncientSets
