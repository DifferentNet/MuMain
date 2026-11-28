#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "GameLogic/Commands/GmAncientSets.h"

// The game master panel's data (the GM window, key Y).
//
// Our server's add-on (MU Moldova, GmPanel) answers one hidden chat command, "/gm <request>", for characters of
// game master accounts (Account State GameMaster); the rights are checked there on every request, by the account
// and the role in the add-on's settings (admin or moderator). Its answers come as blue server messages, which this
// takes out of the chat:
//   "#GM0|role|character|hidden 0/1|gm mode 0/1"   for "/gm hello" (role admin, mod, or empty: not a GM)
//   "#GMP0|n", "#GMP|name|account|class|level|resets|map|x|y|cp|flags", "#GMP.|"   players in game
//      (flags: g GM, m muted, h hidden, e in an event, t in a Tier Map run; the account only for admins)
//   "#GMF0|n", "#GMF|name|account|class|online 0/1|state|muted until|banned until", "#GMF.|"   a name search
//   "#GMB0|n", "#GMB|name|account|ban/tban/mute|until|gm|reason", "#GMB.|"   bans and mutes
//   "#GMW0|n", "#GMW|warp index|name|map|x|y", "#GMW.|"   the teleport places
//   "#GML0|n", "#GML|utc time|gm|op|target|detail", "#GML.|"   the last actions, the newest first
//   "#GMR|ok/err|op|text"   the answer to an action (kick, ban, warp, ...)
// The Events tab (phase 2, admins only):
//   "#GME0|n", "#GME|key|name|state|seconds left|next start|ops|detail", "#GME.|"   the scheduled events
//      (state idle, soon, open, run, off; ops: s start, k skip a wait, e end; seconds -1 when unknown)
//   "#GMM0|n", "#GMM|number|name|level", "#GMM.|"   monsters found by a part of the name or the number
//   "#GMT0|n", "#GMT|leader|tier|day|map|zone|zones|monsters|alive|roster|seconds left|state", "#GMT.|"   Tier Map runs
// The Items tab (phase 3, admins only), for "/gm iteminfo <group> <number>": what an item can have.
//   "#GMI0|group|number|name|max level|skill 0/1|luck 0/1|stack 0/1|max durability"
//   "#GMI|o|number|max level|name"   a normal option (one of them, with a level from 1)
//   "#GMI|x|index|kind|bit|name"   an extra (any of them; kind x excellent or wing option, f fixed option such as
//      the Dinorant's, r Fenrir's); the index is its bit in "/gm mk"'s mask
//   "#GMI|a|index|discriminator|bonus levels|set name"   an ancient set (index from 1; bonus levels "1,2": +5, +10)
//   "#GMI.|"
// The Items tab's mode Ancient (admins only), for "/gm ancsets" and "/gm ancset <index>" (GmAncientSets.h):
//   "#GMS0|n", "#GMS|index|set name|top 0/1|class mask|pieces", "#GMS.|"   the ancient sets
//   "#GMSP|piece|group|number|set type|max level|skill 0/1|luck 0/1|option max level|bonus levels", "#GMS.|"
//     a set's pieces; "/gm mkset ..." makes the picked ones
// The Character tab (phase 4, admins only), for "/gm char <name>" and "/gm inv <name>":
//   "#GMC0|name|account|where|class number|class name|level|max level|resets|reset limit|free points|zen|max zen|
//     pk state|pk count|map|map name|x|y"   (where: g selected in game, a the account online otherwise, o offline;
//     pk state OpenMU's HeroState, 0 new to 6 murderer, 3 normal)
//   "#GMC|s|key|value|max|name"   a stat of the class (str, agi, vit, ene, cmd)
//   "#GMC|k|number|name"   a class of the character's line (a class change chooses one; offline only)
//   "#GMC.|"
//   "#GMV0|name|where|zen|vault zen|count", "#GMV|i or v|slot|item", "#GMV.|"   the items: i the character's
//     (worn 0-11, the bag, the personal store from 204), v the account's vault; the item in the extended item
//     format the game server sends items in, in hex
// and the log's lines end with "|id|undo" (undo 1: the Character tab can undo it, u: undone already).
// Times are UTC, "yyyy-MM-dd HH:mm".
namespace GameLogic::GmPanel
{
// The most names a search answers with (the add-on's GmPanelStore.FindAsync).
inline constexpr size_t FindLimit = 30;

enum class Role
{
    // Not asked yet (or the character changed).
    Unknown,
    None,
    Moderator,
    Admin,
};

struct OnlinePlayer
{
    std::wstring Name;
    // Empty for moderators.
    std::wstring Account;
    std::wstring ClassName;
    int Level = 0;
    int Resets = 0;
    int Map = -1;
    int X = 0;
    int Y = 0;
    int CombatPower = 0;
    std::wstring Flags;
    // The median round trip to the server in ms (NetworkQuality.cs); -1 before the first answer or from a server
    // that doesn't send it.
    int PingMs = -1;

    bool Has(wchar_t flag) const { return Flags.find(flag) != std::wstring::npos; }
};

struct FoundCharacter
{
    std::wstring Name;
    std::wstring Account;
    std::wstring ClassName;
    bool Online = false;
    // normal, spectator, gm, ban (forever), tban (timed).
    std::wstring State;
    // Empty when not muted / not banned; "forever" for a ban without an end.
    std::wstring MutedUntil;
    std::wstring BannedUntil;
};

struct Penalty
{
    std::wstring Name;
    std::wstring Account;
    // ban (forever), tban (timed), mute.
    std::wstring Kind;
    std::wstring Until;
    std::wstring GmName;
    std::wstring Reason;
};

struct Warp
{
    int Index = 0;
    std::wstring Name;
    int Map = 0;
    int X = 0;
    int Y = 0;
};

struct LogEntry
{
    std::wstring Time;
    std::wstring GmName;
    std::wstring Op;
    std::wstring Target;
    std::wstring Detail;
    // Its number ("/gm undo <id>"), 0 from an older server; "1" when it can be undone, "u" when it was.
    long long Id = 0;
    std::wstring Undo;

    bool CanUndo() const { return Id > 0 && Undo == L"1"; }
    bool Undone() const { return Undo == L"u"; }
};

struct CharacterStat
{
    // str, agi, vit, ene, cmd: the key "/gm edit" takes.
    std::wstring Key;
    int Value = 0;
    int Max = 0;
    std::wstring Name;
};

struct CharacterClassChoice
{
    int Number = 0;
    std::wstring Name;
};

// The answer to "/gm char <name>".
struct CharacterInfo
{
    std::wstring Name;
    std::wstring Account;
    // g selected in game, a its account online (with another character or choosing one), o offline.
    wchar_t Where = L'o';
    int Class = 0;
    std::wstring ClassName;
    int Level = 0;
    int MaxLevel = 0;
    int Resets = 0;
    int ResetLimit = 0;
    int Points = 0;
    long long Zen = 0;
    long long MaxZen = 0;
    int PkState = 3;
    int PkCount = 0;
    int Map = 0;
    std::wstring MapName;
    int X = 0;
    int Y = 0;
    std::vector<CharacterStat> Stats;
    std::vector<CharacterClassChoice> Classes;

    bool Online() const { return Where != L'o'; }
    const CharacterStat* Stat(const std::wstring& key) const
    {
        for (const auto& stat : Stats)
        {
            if (stat.Key == key)
                return &stat;
        }
        return nullptr;
    }
};

struct StoredItem
{
    // i the character's inventory (worn, bag, personal store), v the vault.
    wchar_t Storage = L'i';
    int Slot = 0;
    // As the game server sends an item (the extended format, ParseItemData).
    std::vector<std::uint8_t> Data;
};

// The answer to "/gm inv <name>".
struct CharacterItems
{
    std::wstring Name;
    wchar_t Where = L'o';
    long long Zen = 0;
    long long VaultZen = 0;
    std::vector<StoredItem> Items;
};

// One of the lists the server sends: the rows of its last complete answer.
template <typename Row> struct List
{
    std::vector<Row> Rows;
    // An answer came since the character joined.
    bool Received = false;
    // Counts up with every complete answer, so a window rebuilds only then.
    int Version = 0;

    std::vector<Row> Incoming;
    bool Receiving = false;
};

struct EventInfo
{
    // What the server knows it by (its plugin), sent back with a request.
    std::wstring Key;
    std::wstring Name;
    // idle, soon (starts when Left is over), open (an entrance is open), run, off (not on this game server).
    std::wstring State;
    int Left = -1;
    // The next start by the timetable, or empty.
    std::wstring Next;
    std::wstring Ops;
    std::wstring Detail;

    bool Can(wchar_t op) const { return Ops.find(op) != std::wstring::npos; }
};

struct MonsterInfo
{
    int Number = 0;
    std::wstring Name;
    int Level = 0;
};

struct TierRun
{
    // The first of the roster: the run's key.
    std::wstring Leader;
    int Tier = 0;
    int Day = 0;
    int Map = 0;
    int Zone = 0;
    int Zones = 0;
    int Monsters = 0;
    int Alive = 0;
    std::wstring Roster;
    int Left = 0;
    std::wstring State;
};

struct ItemOptionInfo
{
    // OpenMU's option number (the option type the client gets).
    int Number = 0;
    int MaxLevel = 0;
    std::wstring Name;
};

struct ItemExtraInfo
{
    // Its bit in the request's mask.
    int Index = 0;
    // x excellent or wing option (Bit = its excellent flag's bit), f fixed option (Bit = its bit of the option
    // level), r Fenrir (Bit = the flag itself: black 1, blue 2, gold 4).
    wchar_t Kind = L'x';
    int Bit = 0;
    std::wstring Name;

    bool IsExcellent() const { return Kind == L'x'; }
};

struct ItemSetInfo
{
    // From 1, what the request sends.
    int Index = 0;
    int Discriminator = 0;
    // The bonus option's levels (1 = +5, 2 = +10); empty for a set without one.
    std::vector<int> BonusLevels;
    std::wstring Name;
};

// What the server says one item can have.
struct ItemInfo
{
    int Group = -1;
    int Number = -1;
    std::wstring Name;
    int MaxLevel = 0;
    bool Skill = false;
    bool Luck = false;
    // A stack: its durability is the count of pieces.
    bool Stack = false;
    int MaxDurability = 0;
    std::vector<ItemOptionInfo> Options;
    std::vector<ItemExtraInfo> Extras;
    std::vector<ItemSetInfo> Sets;

    bool Is(int group, int number) const { return Group == group && Number == number; }
};

struct Result
{
    bool Ok = false;
    std::wstring Op;
    std::wstring Text;
};

class Store
{
public:
    static Store& Instance();

    // Takes a server message. True when it was one of the GM panel's lines, which then stays out of the chat.
    bool TakeMessage(const std::wstring& text);

    // Asks the server whether this character may use the panel ("/gm hello"); at most once every few seconds.
    // With openWhenGm, TakeOpenRequest() says so once the answer says yes.
    void Hello(bool openWhenGm);
    // True once after a Hello(true) whose answer gave a role.
    bool TakeOpenRequest();

    // Sends "/gm <request>", e.g. L"players" or L"kick Name reason".
    void Send(const std::wstring& request);

    Role GetRole() const { return m_role; }
    bool IsGm() const { return m_role == Role::Admin || m_role == Role::Moderator; }
    bool IsAdmin() const { return m_role == Role::Admin; }
    bool Hidden() const { return m_hidden; }
    bool GmMode() const { return m_gmMode; }
    // Counts up with every answer to Hello.
    int HelloVersion() const { return m_helloVersion; }

    const List<OnlinePlayer>& Players() const { return m_players; }
    const List<FoundCharacter>& Found() const { return m_found; }
    const List<Penalty>& Penalties() const { return m_penalties; }
    const List<Warp>& Warps() const { return m_warps; }
    const List<LogEntry>& Log() const { return m_log; }
    const List<EventInfo>& Events() const { return m_events; }
    const List<MonsterInfo>& Monsters() const { return m_monsters; }
    const List<TierRun>& Tiers() const { return m_tiers; }
    // The last complete answer to "iteminfo", and a count of them.
    const ItemInfo& Item() const { return m_item; }
    int ItemVersion() const { return m_itemVersion; }
    // The last complete answers to "char" and "inv", and counts of them.
    const CharacterInfo& Character() const { return m_character; }
    int CharacterVersion() const { return m_characterVersion; }
    const CharacterItems& Inventory() const { return m_inventory; }
    int InventoryVersion() const { return m_inventoryVersion; }
    // The answers to "ancsets" and "ancset".
    const AncientSets::Lines& Ancient() const { return m_ancient; }
    // Sends "/gm ancset <set>" and waits for its pieces.
    void AskAncientSet(int set);

    // The answer to the last action, and a count of them, so a window notices a new one.
    const Result& LastResult() const { return m_result; }
    int ResultVersion() const { return m_resultVersion; }

    // Forgets everything, e.g. when the character changed.
    void Reset();

private:
    // A line of the answer to "iteminfo": its header ('0'), a choice (no suffix) or its footer ('.').
    void TakeItemLine(wchar_t suffix, const std::vector<std::wstring>& fields);
    // The same for "char" and "inv".
    void TakeCharacterLine(wchar_t suffix, const std::vector<std::wstring>& fields);
    void TakeInventoryLine(wchar_t suffix, const std::vector<std::wstring>& fields);

    Role m_role = Role::Unknown;
    bool m_hidden = false;
    bool m_gmMode = false;
    int m_helloVersion = 0;
    bool m_openWhenGm = false;
    bool m_openRequested = false;
    std::chrono::steady_clock::time_point m_lastHello{};

    List<OnlinePlayer> m_players;
    List<FoundCharacter> m_found;
    List<Penalty> m_penalties;
    List<Warp> m_warps;
    List<LogEntry> m_log;
    List<EventInfo> m_events;
    List<MonsterInfo> m_monsters;
    List<TierRun> m_tiers;

    ItemInfo m_item;
    ItemInfo m_itemIncoming;
    bool m_itemReceiving = false;
    int m_itemVersion = 0;

    CharacterInfo m_character;
    CharacterInfo m_characterIncoming;
    bool m_characterReceiving = false;
    int m_characterVersion = 0;
    CharacterItems m_inventory;
    CharacterItems m_inventoryIncoming;
    bool m_inventoryReceiving = false;
    int m_inventoryVersion = 0;

    AncientSets::Lines m_ancient;

    Result m_result;
    int m_resultVersion = 0;
};

inline Store& Panel()
{
    return Store::Instance();
}
} // namespace GameLogic::GmPanel
