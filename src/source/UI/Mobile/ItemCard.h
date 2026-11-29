#pragma once

// MU Moldova: the card a finger's long press on an item opens instead of the right click, which
// may drop the item on the ground (docs/touch-controls.md). The inventory decides what the item
// can do here (CInventoryActionController); the card only shows it.

#include <functional>
#include <string>

namespace UI::Mobile::ItemCard
{
// What the card offers for one item. An empty action is left off the card.
struct Content
{
    // The item as it was pressed: its name heads the card, and the drop question shows it.
    ITEM item{};
    // What the right click does with it here (Equip, Use, Sell, Move), and that action.
    std::wstring primaryLabel;
    std::function<void()> primary;
    // Puts it on the potion buttons Q and W.
    std::function<void()> putOnQ;
    std::function<void()> putOnW;
    // E and R: a pad drinks them with RT held and LB / LT; on a phone their buttons show above Q and W
    // (or beside them) while they hold an item (round 34).
    std::function<void()> putOnE;
    std::function<void()> putOnR;
    // Marks it as junk or takes the mark off (pad and touch, a bag item: UI/Inventory/JunkSale), and its label.
    std::wstring junkLabel;
    std::function<void()> junk;
    // MU Moldova: puts its name into the chat line (UI/Chat/ItemLinks.h), as Shift + click does on a PC.
    std::function<void()> toChat;
    // Drops it on the ground, after asking.
    std::function<void()> drop;
};

void Show(Content content);
} // namespace UI::Mobile::ItemCard
