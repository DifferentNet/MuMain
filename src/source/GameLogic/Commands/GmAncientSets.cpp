#include "GmAncientSets.h"

#include <algorithm>

namespace GameLogic::GmPanel::AncientSets
{
namespace
{
// At most this many "ancset" answers are waited for; older ones are forgotten.
constexpr size_t MaxAsked = 8;

std::vector<std::wstring_view> Split(std::wstring_view text, wchar_t separator)
{
    std::vector<std::wstring_view> parts;
    size_t start = 0;
    while (true)
    {
        const size_t end = text.find(separator, start);
        if (end == std::wstring_view::npos)
        {
            parts.push_back(text.substr(start));
            return parts;
        }

        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
}

// A whole number of 0 to 9 digits; -1 for anything else.
int ToInt(std::wstring_view text)
{
    if (text.empty() || text.size() > 9)
    {
        return -1;
    }

    int value = 0;
    for (const wchar_t c : text)
    {
        if (c < L'0' || c > L'9')
        {
            return -1;
        }

        value = value * 10 + (c - L'0');
    }

    return value;
}

bool ReadSet(std::wstring_view rest, Set& set)
{
    const auto parts = Split(rest, L'|');
    if (parts.size() < 5)
    {
        return false;
    }

    set.Index = ToInt(parts[0]);
    set.Name = std::wstring(parts[1]);
    set.Top = parts[2] == L"1";
    set.ClassMask = ToInt(parts[3]);
    set.Pieces = ToInt(parts[4]);
    return set.Index > 0 && set.ClassMask >= 0 && set.Pieces > 0 && set.Pieces <= MaxPieces && !set.Name.empty();
}

bool ReadPiece(std::wstring_view rest, Piece& piece)
{
    const auto parts = Split(rest, L'|');
    if (parts.size() < 9)
    {
        return false;
    }

    piece.Index = ToInt(parts[0]);
    piece.Group = ToInt(parts[1]);
    piece.Number = ToInt(parts[2]);
    piece.Discriminator = ToInt(parts[3]);
    piece.MaxLevel = ToInt(parts[4]);
    piece.Skill = parts[5] == L"1";
    piece.Luck = parts[6] == L"1";
    piece.OptionMaxLevel = ToInt(parts[7]);
    piece.BonusLevels.clear();
    if (!parts[8].empty())
    {
        for (const auto level : Split(parts[8], L','))
        {
            const int value = ToInt(level);
            if (value > 0 && value <= MaxBonus)
            {
                piece.BonusLevels.push_back(value);
            }
        }
    }

    return piece.Index >= 0 && piece.Index < MaxPieces && piece.Group >= 0 && piece.Group < ItemGroupCount
           && piece.Number >= 0 && piece.Number < ItemNumberCount
           && piece.Discriminator >= 0 && piece.MaxLevel >= 0 && piece.OptionMaxLevel >= 0;
}
} // namespace

bool Piece::HasBonus(int level) const
{
    return std::find(BonusLevels.begin(), BonusLevels.end(), level) != BonusLevels.end();
}

int FilterBit(int filter)
{
    return filter >= 1 && filter < FilterCount ? 1 << (filter - 1) : 0;
}

bool Fits(const Set& set, int classBit)
{
    return classBit == 0 || (set.ClassMask & classBit) != 0;
}

int AllPieces(int count)
{
    count = std::clamp(count, 0, MaxPieces);
    return count == 0 ? 0 : static_cast<int>((1u << count) - 1u);
}

int PickedCount(int mask, int count)
{
    int picked = 0;
    for (int i = 0; i < std::min(count, MaxPieces); ++i)
    {
        if ((mask & (1 << i)) != 0)
        {
            ++picked;
        }
    }

    return picked;
}

Limits LimitsOf(const std::vector<Piece>& pieces, int mask)
{
    Limits limits;
    for (size_t i = 0; i < pieces.size() && i < static_cast<size_t>(MaxPieces); ++i)
    {
        if ((mask & (1 << i)) == 0)
        {
            continue;
        }

        const Piece& piece = pieces[i];
        limits.MaxLevel = std::max(limits.MaxLevel, std::min(piece.MaxLevel, MaxLevel));
        limits.OptionMaxLevel = std::max(limits.OptionMaxLevel, std::min(piece.OptionMaxLevel, MaxOptionLevel));
        limits.Luck = limits.Luck || piece.Luck;
        limits.Skill = limits.Skill || piece.Skill;
        for (const int level : piece.BonusLevels)
        {
            limits.MaxBonus = std::max(limits.MaxBonus, std::min(level, MaxBonus));
        }
    }

    return limits;
}

Choice Fit(const Choice& choice, const Piece& piece)
{
    Choice fit;
    fit.Level = std::clamp(choice.Level, 0, std::max(piece.MaxLevel, 0));
    fit.OptionLevel = std::clamp(choice.OptionLevel, 0, std::max(piece.OptionMaxLevel, 0));
    fit.Luck = choice.Luck && piece.Luck;
    fit.Skill = choice.Skill && piece.Skill;
    // The highest bonus the piece has up to the chosen one: +10 on a piece with only +5 gives +5 (as the server).
    fit.Bonus = 0;
    for (const int level : piece.BonusLevels)
    {
        if (level <= choice.Bonus)
        {
            fit.Bonus = std::max(fit.Bonus, level);
        }
    }
    return fit;
}

std::wstring MakeRequest(int set, int mask, const Choice& choice, std::wstring_view to)
{
    std::wstring request = L"mkset " + std::to_wstring(set) + L" " + std::to_wstring(mask) + L" "
                           + std::to_wstring(std::clamp(choice.Level, 0, MaxLevel)) + L" "
                           + std::to_wstring(std::clamp(choice.OptionLevel, 0, MaxOptionLevel)) + L" "
                           + (choice.Luck ? L"1" : L"0") + L" " + (choice.Skill ? L"1" : L"0") + L" "
                           + std::to_wstring(std::clamp(choice.Bonus, 0, MaxBonus)) + L" ";
    request.append(to);
    return request;
}

bool Lines::Take(std::wstring_view line)
{
    // A line may come with the line break or spaces after it.
    while (!line.empty()
           && (line.back() == L'\r' || line.back() == L'\n' || line.back() == L' '
               || line.back() == L'\0'))
    {
        line.remove_suffix(1);
    }

    constexpr std::wstring_view header = L"#GMS0|";
    constexpr std::wstring_view footer = L"#GMS.|";
    constexpr std::wstring_view piece = L"#GMSP|";
    constexpr std::wstring_view set = L"#GMS|";

    if (line.starts_with(header))
    {
        m_receiving = Receiving::Sets;
        m_setsIncoming.clear();
        return true;
    }

    if (line.starts_with(footer))
    {
        if (m_receiving == Receiving::Sets)
        {
            m_sets = std::move(m_setsIncoming);
            m_setsReceived = true;
            ++m_setsVersion;
        }
        else if (m_receiving == Receiving::Pieces)
        {
            m_pieces = std::move(m_piecesIncoming);
            m_piecesSet = m_asked.empty() ? 0 : m_asked.front();
            if (!m_asked.empty())
            {
                m_asked.pop_front();
            }

            ++m_piecesVersion;
        }

        m_setsIncoming.clear();
        m_piecesIncoming.clear();
        m_receiving = Receiving::Nothing;
        return true;
    }

    if (line.starts_with(piece))
    {
        if (m_receiving != Receiving::Pieces)
        {
            m_receiving = Receiving::Pieces;
            m_piecesIncoming.clear();
        }

        Piece read;
        if (ReadPiece(line.substr(piece.size()), read) && m_piecesIncoming.size() < static_cast<size_t>(MaxPieces))
        {
            m_piecesIncoming.push_back(std::move(read));
        }

        return true;
    }

    if (line.starts_with(set))
    {
        if (m_receiving != Receiving::Sets)
        {
            // A set without the list's header: the start was lost, so this list isn't whole.
            return true;
        }

        Set read;
        if (ReadSet(line.substr(set.size()), read))
        {
            m_setsIncoming.push_back(std::move(read));
        }

        return true;
    }

    return false;
}

void Lines::Asked(int set)
{
    m_asked.push_back(set);
    while (m_asked.size() > MaxAsked)
    {
        m_asked.pop_front();
    }
}

void Lines::Refused()
{
    if (!m_asked.empty())
    {
        m_asked.pop_front();
    }

    // A refusal after some of the pieces (the server failed in the middle, with no "#GMS.|"): they belong to that
    // answer, not to the next set's.
    if (m_receiving == Receiving::Pieces)
    {
        m_piecesIncoming.clear();
        m_receiving = Receiving::Nothing;
    }
}

void Lines::Reset()
{
    const int setsVersion = m_setsVersion + 1;
    const int piecesVersion = m_piecesVersion + 1;
    *this = Lines{};
    m_setsVersion = setsVersion;
    m_piecesVersion = piecesVersion;
}
} // namespace GameLogic::GmPanel::AncientSets
