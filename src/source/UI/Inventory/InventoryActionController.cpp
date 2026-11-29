// NewUIInventoryActionController.cpp
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "UI/Inventory/InventoryActionController.h"
#include "UI/Inventory/MyInventory.h"
#include "UI/Inventory/InventoryCtrl.h"
#include "UI/Inventory/InventorySort.h"
#include "UI/Inventory/EquipSwap.h"
#include "UI/Inventory/HeldItemPlacement.h"
#include "UI/Inventory/JunkSale.h"
#include "UI/Core/WindowSystem.h"
#include "UI/Dialogs/CustomMessageBox.h"
#include "UI/Dialogs/GenericConfirmDialog.h"
#include "UI/Inventory/SellConfirmLines.h"
#include "Engine/Object/ZzzInventory.h"
#include "UI/Inventory/UIJewelHarmony.h"
#include "GameLogic/Items/CSItemOption.h"
#include "World/MapInfra/MapManager.h"
#include "Network/Server/SocketSystem.h"
#include "GameLogic/Social/MonkSystem.h"
#include "Character/CharacterManager.h"
#include "Audio/DSPlaySound.h"
#include "Engine/Object/ZzzInterface.h"
#include "UI/Core/UIManager.h"
#include "GameLogic/Items/ChangeRingManager.h"
#include "GameLogic/Items/ItemCategories.h"
#include "GameLogic/Items/JewelUpgradeResult.h"
#include "GameLogic/Items/SkillBookQuest.h"
#include "World/MapInfra/PortalMgr.h"
#include "GameLogic/Quests/CSQuest.h"
#include "I18N/All.h"
#include "GameLogic/Items/SaleRefusal.h"
#include "GameLogic/Items/ShopRestrictions.h"
#include "GameLogic/Items/TradeRestrictions.h"
#include "UI/HUD/ItemHotKey.h"
#include "UI/Mobile/ClickSource.h"
#include "UI/Mobile/InterfaceMode.h"
#include "UI/Mobile/ItemCard.h"
#include "UI/Chat/CharacterChangeLines.h"
#include "UI/Chat/ItemLinks.h"
#include "UI/Chat/ItemLinkWire.h"

#include <utility>

namespace mu::ui::window
{

namespace
{
// The Box of Luck's levels the server opens into prizes: 0 to 13 but 4 (its item drop groups,
// config."ItemDropItemGroup"). Level 14 is used instead (TryConsumeItem).
constexpr int BoxOfLuckLastPrizeLevel = 13;
constexpr int BoxOfLuckLevelWithoutPrizes = 4;
// The chocolate boxes open at levels 0 and 1.
constexpr int ChocolateBoxLastPrizeLevel = 1;

// The potions, food, scrolls and talismans the right click uses at once (TryConsumeItem).
bool IsTakenAtOnce(const ITEM* pItem)
{
    const bool isPotion = (pItem->Type >= ITEM_APPLE && pItem->Type <= ITEM_ALE) ||
                          (pItem->Type >= ITEM_SMALL_SHIELD_POTION && pItem->Type <= ITEM_LARGE_COMPLEX_POTION);
    return isPotion || (pItem->Type == ITEM_REMEDY_OF_LOVE && pItem->Level == 0) ||
           (pItem->Type >= ITEM_JACK_OLANTERN_BLESSINGS && pItem->Type <= ITEM_JACK_OLANTERN_DRINK) ||
           (pItem->Type == ITEM_BOX_OF_LUCK && pItem->Level == 14) || GameLogic::Items::IsElitePotion(pItem) ||
           GameLogic::Items::IsBuffScroll(pItem) || pItem->Type == ITEM_INDULGENCE ||
           pItem->Type == ITEM_MEDIUM_ELITE_HEALING_POTION ||
           (pItem->Type >= ITEM_CHERRY_BLOSSOM_WINE && pItem->Type <= ITEM_CHERRY_BLOSSOM_FLOWER_PETAL) ||
           GameLogic::Items::IsBattleOrStrengthScroll(pItem) || pItem->Type == ITEM_TALISMAN_OF_GUARDIAN ||
           pItem->Type == ITEM_TALISMAN_OF_ITEM_PROTECTION || pItem->Type == ITEM_ELITE_SD_POTION;
}

// The skill books, orbs, scrolls and crystals the right click reads (TryConsumeItem).
bool IsSkillBook(const ITEM* pItem)
{
    return (pItem->Type >= ITEM_SCROLL_OF_POISON && pItem->Type < ITEM_ETC + MAX_ITEM_INDEX) ||
           (pItem->Type >= ITEM_ORB_OF_TWISTING_SLASH && pItem->Type <= ITEM_ORB_OF_GREATER_FORTITUDE) ||
           (pItem->Type >= ITEM_ORB_OF_FIRE_SLASH && pItem->Type <= ITEM_ORB_OF_DEATH_STAB) ||
           (pItem->Type == ITEM_WING + 20) ||
           (pItem->Type >= ITEM_SCROLL_OF_FIREBURST && pItem->Type <= ITEM_SCROLL_OF_ELECTRIC_SPARK) ||
           (pItem->Type == ITEM_SCROLL_OF_FIRE_SCREAM) || (pItem->Type == ITEM_CRYSTAL_OF_DESTRUCTION) ||
           (pItem->Type == ITEM_CRYSTAL_OF_FLAME_STRIKE) || (pItem->Type == ITEM_CRYSTAL_OF_RECOVERY) ||
           (pItem->Type == ITEM_CRYSTAL_OF_MULTI_SHOT) || (pItem->Type == ITEM_SCROLL_OF_CHAOTIC_DISEIER) ||
           (pItem->Type == ITEM_SCROLL_OF_GIGANTIC_STORM) || (pItem->Type == ITEM_SCROLL_OF_WIZARDRY_ENHANCE);
}

// Every item the right click in the bag uses, the ones TryConsumeItem takes: the item card offers Use
// for these only, as for the rest it would do nothing.
bool IsUsedFromBag(const ITEM* pItem)
{
    switch (pItem->Type)
    {
    case ITEM_TOWN_PORTAL_SCROLL:
    case ITEM_SEAL_OF_ASCENSION:
    case ITEM_RESET_FRUIT_CONTROL:
    case ITEM_ARMOR_OF_GUARDSMAN:
    case ITEM_DEVIL_SQUARE_TICKET:
    case ITEM_BLOOD_CASTLE_TICKET:
    case ITEM_KALIMA_TICKET:
    case ITEM_ILLUSION_TEMPLE_TICKET:
    case ITEM_OPEN_ACCESS_TICKET_TO_CHAOS_CASTLE:
    case ITEM_SCROLL_OF_BLOOD:
    case ITEM_DEVILS_INVITATION:
    case ITEM_INVISIBILITY_CLOAK:
    case ITEM_FRUITS:
    case ITEM_LIFE_STONE_ITEM:
    case ITEM_TALISMAN_OF_RESURRECTION:
    case ITEM_TALISMAN_OF_MOBILITY:
    case ITEM_INVITATION_TO_SANTA_VILLAGE:
        return true;
    default:
        return IsTakenAtOnce(pItem) || GameLogic::Items::IsElixir(pItem) ||
               (pItem->Type >= ITEM_RESET_FRUIT_STRENGTH && pItem->Type <= ITEM_RESET_FRUIT_ENERGY) ||
               IsSkillBook(pItem);
    }
}

// The jewels let go onto an item in the bag to work on it (ApplyJewels).
// MU Moldova: 14:160 and 14:161 (Jewels of Extension and Elevation in Season 6) are the Jewels of Ancient and Fate,
// used in the chaos machine only, so they are no longer dropped onto items.
bool IsJewelForItems(const ITEM* pItem)
{
    return pItem->Type == ITEM_JEWEL_OF_BLESS || pItem->Type == ITEM_JEWEL_OF_SOUL ||
           pItem->Type == ITEM_JEWEL_OF_LIFE || pItem->Type == ITEM_JEWEL_OF_HARMONY ||
           pItem->Type == ITEM_BOSS_ESSENCE || GameLogic::Items::IsRefineStone(pItem);
}

// The boxes the server opens where they are dropped: the items with an item drop group
// (config."ItemDropItemGroup"), and MU Moldova's SkyNet Box (add-on SkyNetBox.cs). The right click drops
// them (TryDropItem), so on the item card it is Open.
bool OpensWhenDropped(const ITEM* pItem)
{
    if (GameLogic::Items::IsTieredMedal(pItem))
    {
        return true;
    }
    switch (pItem->Type)
    {
    case ITEM_BOX_OF_LUCK:
        return pItem->Level <= BoxOfLuckLastPrizeLevel && pItem->Level != BoxOfLuckLevelWithoutPrizes;
    case ITEM_PINK_CHOCOLATE_BOX:
    case ITEM_RED_CHOCOLATE_BOX:
    case ITEM_BLUE_CHOCOLATE_BOX:
        return pItem->Level <= ChocolateBoxLastPrizeLevel;
    case ITEM_RED_RIBBON_BOX:
    case ITEM_GREEN_RIBBON_BOX:
    case ITEM_BLUE_RIBBON_BOX:
    case ITEM_PUMPKIN_OF_LUCK:
    case ITEM_CHRISTMAS_STAR:
    case ITEM_FIRECRACKER:
    case ITEM_CHERRY_BLOSSOM_PLAYBOX:
    case ITEM_CHRISTMAS_FIRECRACKER:
        return pItem->Level == 0;
    case ITEM_GOLDEN_BOX:
        return true;
    default:
        return false;
    }
}

// Puts the pointer back where a long press was for the actions that take the item under it, and
// returns it afterwards: the item card runs them later, wherever the finger is by then.
class PointerAt
{
public:
    explicit PointerAt(POINT pointer) : m_savedX(g_fWindowMouseX), m_savedY(g_fWindowMouseY)
    {
        g_fWindowMouseX = static_cast<float>(pointer.x);
        g_fWindowMouseY = static_cast<float>(pointer.y);
    }
    ~PointerAt()
    {
        g_fWindowMouseX = m_savedX;
        g_fWindowMouseY = m_savedY;
    }
    PointerAt(const PointerAt&) = delete;
    PointerAt& operator=(const PointerAt&) = delete;

private:
    float m_savedX;
    float m_savedY;
};

bool IsItemAtPointer(CInventoryCtrl* targetControl, DWORD itemKey)
{
    const ITEM* pItem = targetControl->FindItemAtPointer();
    return pItem != nullptr && pItem->Key == itemKey;
}

bool CanBeDropped(const ITEM* pItem)
{
    return Hero->Dead == 0 && !GameLogic::Items::IsHighValueItem(pItem) && !GameLogic::Items::IsDropBan(pItem);
}

// Lifts the jewel onto the pointer, as a tap on it does, so that the next tap on an item in the bag
// applies it there (ApplyJewels): a finger has no drag that both lifts and aims it.
void LiftJewel(CInventoryCtrl* targetControl, DWORD itemKey)
{
    if (CInventoryCtrl::GetPickedItem() != nullptr)
        return;
    ITEM* pJewel = targetControl->FindItemByKey(itemKey);
    if (pJewel == nullptr || !CInventoryCtrl::CreatePickedItem(targetControl, pJewel))
        return;
    targetControl->RemoveItem(pJewel);
    g_pSystemLogBox->AddText(I18N::Game::TouchItemApplyHint, TYPE_SYSTEM_MESSAGE);
}
} // namespace

CInventoryActionController::CInventoryActionController() : m_pContext(nullptr) {}

void CInventoryActionController::SetContext(SEASON3B::IInventoryActionContext* pContext)
{
    m_pContext = pContext;
}

bool CInventoryActionController::HandleInventoryActions(CInventoryCtrl* targetControl) const
{
    if (m_pContext == nullptr || targetControl == nullptr)
    {
        return false;
    }

    const bool hasPickedItem = CInventoryCtrl::GetPickedItem() != nullptr;
    if (UI::Items::Drag::ShouldConsumePanelPress(hasPickedItem, IsPress(VK_LBUTTON)))
    {
        return true;
    }

    if (hasPickedItem && IsRelease(VK_LBUTTON))
    {
        if (MoveOnDoubleTap(targetControl))
        {
            return true;
        }
        return HandlePickedItemPlacement(targetControl);
    }

    if (m_pContext->GetRepairMode() == SEASON3B::REPAIR_MODE_OFF && IsPress(VK_RBUTTON))
    {
        // Nothing is used or moved from the bag while the server sorts it (UI/Inventory/InventorySort.h).
        if (UI::Inventory::Sort().IsWaiting())
        {
            return true;
        }
        if (AsksWithItemCard(FindRightClickTarget()) && ShowTouchItemCard(targetControl))
        {
            return true;
        }
        return HandleRightClick(targetControl);
    }

    if (m_pContext->GetRepairMode() == SEASON3B::REPAIR_MODE_ON && IsPress(VK_LBUTTON))
    {
        return HandleRepairClick(targetControl);
    }

    return false;
}

// Round 16: a finger's double tap on an item in the bag moves it to the open vault, trade or chaos
// machine, as the right click does. Never in a shop (that would sell) or with the bag alone (use,
// equip or drop). The first tap lifted the item: it goes back to its squares before the move.
bool CInventoryActionController::MoveOnDoubleTap(CInventoryCtrl* targetControl) const
{
    if (!UI::Mobile::ClickSource::IsFingerDoubleTap() || UI::Inventory::Sort().IsWaiting())
    {
        return false;
    }

    const RightClickTarget target = FindRightClickTarget();
    if (target != RightClickTarget::Storage && target != RightClickTarget::Mix && target != RightClickTarget::Trade)
    {
        return false;
    }

    if (!UI::Items::Placement::IsHeldOverItsSquares(targetControl))
    {
        return false;
    }

    const DWORD itemKey = CInventoryCtrl::GetPickedItem()->GetItem()->Key;
    if (!UI::Items::Placement::PutHeldItemBack(targetControl))
    {
        return false;
    }

    if (IsItemAtPointer(targetControl, itemKey))
    {
        RunRightClickAction(targetControl, target, false);
    }
    return true;
}

bool CInventoryActionController::HandlePickedItemPlacement(CInventoryCtrl* targetControl) const
{
    CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
    if (pPickedItem == nullptr)
    {
        return false;
    }

    ITEM* pPickItem = pPickedItem->GetItem();
    if (pPickItem == nullptr)
    {
        return true;
    }

    const int iSourceIndex = pPickedItem->GetSourceLinealPos();
    const int iTargetIndex = pPickedItem->GetTargetLinealPos(targetControl);

    const bool bFromInventorySystem =
        (pPickedItem->GetOwnerInventory() == targetControl) ||
        (g_pMyInventoryExt != nullptr && g_pMyInventoryExt->GetOwnerOf(pPickedItem) != nullptr);

    if (bFromInventorySystem)
    {
        if (ApplyJewels(targetControl, pPickedItem, pPickItem, iSourceIndex, iTargetIndex))
        {
            return true;
        }

        if (iTargetIndex != -1 && TryStackItems(targetControl, pPickItem, iSourceIndex, iTargetIndex))
        {
            return true;
        }
    }

    if (TryMoveItem(targetControl, pPickedItem, pPickItem, iSourceIndex, iTargetIndex))
    {
        return true;
    }

    return false;
}

bool CInventoryActionController::TryApplyJewel(CInventoryCtrl* targetControl, CPickedItem* pPickedItem,
                                                    ITEM* pPickItem, int iSourceIndex, int iTargetIndex) const
{
    return ApplyJewels(targetControl, pPickedItem, pPickItem, iSourceIndex, iTargetIndex);
}

bool CInventoryActionController::TryStackItem(CInventoryCtrl* targetControl, ITEM* pPickItem,
                                                   int iSourceIndex, int iTargetIndex) const
{
    return TryStackItems(targetControl, pPickItem, iSourceIndex, iTargetIndex);
}

bool CInventoryActionController::TryMoveItem(CInventoryCtrl* targetControl, CPickedItem* pPickedItem,
                                                  ITEM* pPickItem, int iSourceIndex, int iTargetIndex) const
{
    if (iTargetIndex < 0 || !targetControl->CanMove(iTargetIndex, pPickItem))
    {
        return false;
    }

    const auto sourceStorageType = pPickedItem->GetSourceStorageType();
    const auto targetStorageType = targetControl->GetStorageType();

    if (iTargetIndex != iSourceIndex)
    {
        return SendRequestEquipmentItem(sourceStorageType, iSourceIndex, pPickItem, targetStorageType, iTargetIndex);
    }

    CInventoryCtrl::BackupPickedItem();
    return false;
}

bool CInventoryActionController::HandleRepairClick(CInventoryCtrl* targetControl) const
{
    return RepairItemAtMousePoint(targetControl);
}

CInventoryActionController::BagRightClick CInventoryActionController::WhatBagRightClickDoes()
{
    // As the item card names it (ShowTouchItemCard).
    const RightClickTarget target = FindRightClickTarget();
    if (target == RightClickTarget::Shop)
        return BagRightClick::Sells;
    if (target != RightClickTarget::Inventory || g_pNewUISystem->IsVisible(INTERFACE_INVENTORY_EXT))
        return BagRightClick::Moves;
    // The shown page's grid under the pointer (page 2 shows the extension grids, BagPages.h).
    CInventoryCtrl* bag = g_pMyInventory != nullptr ? g_pMyInventory->ShownBagGridAtPointer() : nullptr;
    const ITEM* item = bag != nullptr ? bag->FindItemAtPointer() : nullptr;
    if (item == nullptr)
        return BagRightClick::Equips;
    if (IsUsedFromBag(item))
        return BagRightClick::Uses;
#ifdef LJH_ADD_SYSTEM_OF_EQUIPPING_ITEM_FROM_INVENTORY
    if (g_pMyInventory->IsInvenItem(item->Type))
        return BagRightClick::Uses;
#endif
    const int equipmentSlot = ItemAttribute[item->Type].m_byItemSlot;
    return equipmentSlot >= 0 && equipmentSlot < MAX_EQUIPMENT_INDEX ? BagRightClick::Equips : BagRightClick::Keeps;
}

CInventoryActionController::RightClickTarget CInventoryActionController::FindRightClickTarget()
{
    if (g_pNewUISystem->IsVisible(INTERFACE_STORAGE))
    {
        return RightClickTarget::Storage;
    }

    if (g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP) && g_pNewUISystem->IsVisible(INTERFACE_INVENTORY))
    {
        return RightClickTarget::Shop;
    }

    if (g_pNewUISystem->IsVisible(INTERFACE_MIXINVENTORY) && g_pNewUISystem->IsVisible(INTERFACE_INVENTORY))
    {
        return RightClickTarget::Mix;
    }

    if (g_pNewUISystem->IsVisible(INTERFACE_TRADE) && g_pNewUISystem->IsVisible(INTERFACE_INVENTORY))
    {
        return RightClickTarget::Trade;
    }

    if (g_pNewUISystem->IsVisible(INTERFACE_INVENTORY)
        && !g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP)
        && !g_pNewUISystem->IsVisible(INTERFACE_TRADE)
        && !g_pNewUISystem->IsVisible(INTERFACE_DEVILSQUARE)
        && !g_pNewUISystem->IsVisible(INTERFACE_BLOODCASTLE)
        && !g_pNewUISystem->IsVisible(INTERFACE_LUCKYITEMWND)
        && !g_pNewUISystem->IsVisible(INTERFACE_MIXINVENTORY)
        && !g_pNewUISystem->IsVisible(INTERFACE_MYSHOP_INVENTORY))
    {
        return RightClickTarget::Inventory;
    }

    return RightClickTarget::None;
}

bool CInventoryActionController::HandleRightClick(CInventoryCtrl* targetControl) const
{
    // The pad's X puts on or uses an item, never throws it down: an item with nothing else to do stays.
    const bool mayDrop = !UI::Mobile::ClickSource::IsPadRightClick();
    m_pContext->ResetMouseRButton();
    return RunRightClickAction(targetControl, FindRightClickTarget(), mayDrop);
}

bool CInventoryActionController::RunRightClickAction(CInventoryCtrl* targetControl, RightClickTarget target,
                                                     bool mayDrop) const
{
    switch (target)
    {
    case RightClickTarget::Storage:
        return HandleStorageAutoMove(targetControl);
    case RightClickTarget::Shop:
        return HandleSellToNPC(targetControl);
    case RightClickTarget::Mix:
        return HandleMixAutoMove(targetControl);
    case RightClickTarget::Trade:
        return g_pTrade->ProcessMyInvenItemAutoMove(targetControl);
    case RightClickTarget::Inventory:
        return HandleInventoryRightClickActions(targetControl, mayDrop);
    case RightClickTarget::None:
        break;
    }

    return false;
}

bool CInventoryActionController::AsksWithItemCard(RightClickTarget target)
{
    if (UI::Mobile::ClickSource::IsFingerLongPress())
        return true;
    // The pad's Y asks everywhere (by the vault or the mix the card's answer is Move); its X acts at
    // once, but for a sale.
    if (UI::Mobile::ClickSource::IsPadCardClick())
        return true;
    return UI::Mobile::ClickSource::IsPadRightClick() && target == RightClickTarget::Shop;
}

bool CInventoryActionController::ShowTouchItemCard(CInventoryCtrl* targetControl) const
{
    if (CInventoryCtrl::GetPickedItem() != nullptr)
    {
        return false;
    }

    const ITEM* pItem = targetControl->FindItemAtPointer();
    const RightClickTarget target = FindRightClickTarget();
    if (pItem == nullptr || target == RightClickTarget::None)
    {
        return false;
    }

    m_pContext->ResetMouseRButton();

    const POINT pointer = CInventoryCtrl::PointerPos();
    const DWORD itemKey = pItem->Key;
    const int itemType = pItem->Type;
    const int itemLevel = pItem->Level;

    UI::Mobile::ItemCard::Content card;
    card.item = *pItem;

    // The right click's own action, unless the windows changed while the card was open.
    auto runRightClick = [this, targetControl, pointer, itemKey, target]
    {
        const PointerAt at(pointer);
        if (FindRightClickTarget() == target && IsItemAtPointer(targetControl, itemKey))
        {
            RunRightClickAction(targetControl, target, false);
        }
    };
    if (target == RightClickTarget::Shop)
    {
        card.primaryLabel = I18N::Game::TouchItemSell;
        card.primary = std::move(runRightClick);
    }
    else if (target != RightClickTarget::Inventory || g_pNewUISystem->IsVisible(INTERFACE_INVENTORY_EXT))
    {
        card.primaryLabel = I18N::Game::TouchItemMove;
        card.primary = std::move(runRightClick);
    }
    else
    {
        SetBagItemAction(targetControl, *pItem, std::move(runRightClick), card);
    }

    if (CMyInventory::CanRegisterItemHotKey(itemType))
    {
        card.putOnQ = [itemType, itemLevel] { g_pMainFrame->SetItemHotKey(HOTKEY_Q, itemType, itemLevel); };
        card.putOnW = [itemType, itemLevel] { g_pMainFrame->SetItemHotKey(HOTKEY_W, itemType, itemLevel); };
        if (UI::Mobile::IsGamepadInUse())
        {
            card.putOnE = [itemType, itemLevel] { g_pMainFrame->SetItemHotKey(HOTKEY_E, itemType, itemLevel); };
            card.putOnR = [itemType, itemLevel] { g_pMainFrame->SetItemHotKey(HOTKEY_R, itemType, itemLevel); };
        }
    }

    // A box opens where it is dropped, which its Open does already.
    if (target == RightClickTarget::Inventory && CanBeDropped(pItem) && !OpensWhenDropped(pItem))
    {
        card.drop = [this, targetControl, itemKey]
        {
            if (ITEM* pDropItem = targetControl->FindItemByKey(itemKey))
            {
                TryDropItem(targetControl, pDropItem);
            }
        };
    }

    SetJunkAction(targetControl, *pItem, target, card);
    // MU Moldova: a bag item's name into the chat line (UI/Chat/ItemLinks.h).
    if (targetControl->GetStorageType() == STORAGE_TYPE::INVENTORY && UI::Chat::ItemLinks::IsOffered())
    {
        card.toChat = [targetControl, itemKey]
        {
            UI::Chat::ItemLinks::GridItemToChatByKey(UI::Chat::ItemLinkWire::InventoryStorage, *targetControl, itemKey);
        };
    }
    UI::Mobile::ItemCard::Show(std::move(card));
    return true;
}

void CInventoryActionController::SetJunkAction(CInventoryCtrl* targetControl, const ITEM& item,
                                               RightClickTarget target, UI::Mobile::ItemCard::Content& card)
{
    // Junk marks are for bag items, by the bag alone or at a shop (pad round 6, B7).
    const bool bagOrShop = target == RightClickTarget::Inventory || target == RightClickTarget::Shop;
    if (!bagOrShop || targetControl->GetStorageType() != STORAGE_TYPE::INVENTORY
        || !UI::Inventory::JunkSale::OffersMark(item))
        return;
    const int slot = targetControl->GetIndexByItem(const_cast<ITEM*>(&item));
    card.junkLabel = UI::Inventory::JunkSale::IsMarked(slot, item) ? I18N::Game::JunkUnmark : I18N::Game::JunkMark;
    const DWORD itemKey = item.Key;
    card.junk = [targetControl, itemKey]
    {
        // Found again by its key: the card stays open while the bag may change.
        if (ITEM* marked = targetControl->FindItemByKey(itemKey))
            UI::Inventory::JunkSale::ToggleMark(targetControl->GetIndexByItem(marked));
    };
}

void CInventoryActionController::SetBagItemAction(CInventoryCtrl* targetControl, const ITEM& item,
                                                  std::function<void()> runRightClick,
                                                  UI::Mobile::ItemCard::Content& card) const
{
    // Used before worn, in the order the right click tries them (HandleInventoryRightClickActions).
    const int equipmentSlot = ItemAttribute[item.Type].m_byItemSlot;
    const bool canBeWorn = equipmentSlot >= 0 && equipmentSlot < MAX_EQUIPMENT_INDEX;
    const bool isUsed = IsUsedFromBag(&item);
    if (isUsed || canBeWorn)
    {
        card.primaryLabel = isUsed ? I18N::Game::Use : I18N::Game::TouchItemEquip;
        card.primary = std::move(runRightClick);
        return;
    }

    const DWORD itemKey = item.Key;
    if (IsJewelForItems(&item))
    {
        card.primaryLabel = I18N::Game::TouchItemApply;
        card.primary = [this, targetControl, itemKey]
        {
            if (FindRightClickTarget() == RightClickTarget::Inventory)
                LiftJewel(targetControl, itemKey);
        };
        return;
    }

    if (OpensWhenDropped(&item))
    {
        card.primaryLabel = I18N::Game::TouchItemOpen;
        card.primary = [this, targetControl, itemKey]
        {
            ITEM* pBox = targetControl->FindItemByKey(itemKey);
            if (pBox != nullptr && FindRightClickTarget() == RightClickTarget::Inventory)
                TryDropItem(targetControl, pBox);
        };
    }
}

bool CInventoryActionController::HandleStorageAutoMove(CInventoryCtrl* targetControl) const
{
    if (g_pStorageInventory->ProcessMyInvenItemAutoMove(targetControl))
    {
        return true;
    }

    if (g_pNewUISystem->IsVisible(INTERFACE_STORAGE_EXT))
    {
        return g_pStorageInventoryExt->ProcessMyInvenItemAutoMove(targetControl);
    }

    return false;
}

bool CInventoryActionController::HandleMixAutoMove(CInventoryCtrl* targetControl) const
{
    // All crafting NPCs share one mix window, so this covers every crafting NPC at once.
    return g_pMixInventory->ProcessMyInvenItemAutoMove(targetControl);
}

bool CInventoryActionController::HandleSellToNPC(CInventoryCtrl* targetControl) const
{
    if (CInventoryCtrl::GetPickedItem())
    {
        return false;
    }

    if (!targetControl->ContainsPointer())
    {
        return false;
    }

    if (targetControl->GetStorageType() != STORAGE_TYPE::INVENTORY)
    {
        return false;
    }

    ITEM* pItem = targetControl->FindItemAtPointer();
    if (pItem == nullptr)
    {
        return false;
    }

    if (g_pNPCShop->IsSellingItem())
    {
        return false;
    }

    if (GameLogic::Items::IsSellingBan(pItem))
    {
        g_pSystemLogBox->AddText(I18N::Game::TheseItemsCannotBeTraded, TYPE_ERROR_MESSAGE);
        return true;
    }

    // The same refusals as dropping the item on the shop (CNPCShop::InventoryProcess()).
    if (const auto refusal = GameLogic::Items::SaleRefusalText(pItem, CharacterMachine->Gold, ItemValue(pItem)))
    {
        g_pSystemLogBox->AddText(refusal.text, refusal.asError ? TYPE_ERROR_MESSAGE : TYPE_SYSTEM_MESSAGE);
        return true;
    }

    const int iIndex = targetControl->GetIndexByItem(pItem);
    if (iIndex < 0)
    {
        return false;
    }

    if (!CInventoryCtrl::CreatePickedItem(targetControl, pItem))
    {
        return false;
    }

    CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
    if (pPickedItem == nullptr)
    {
        return false;
    }

    targetControl->RemoveItem(pItem);
    pPickedItem->HidePickedItem();

    const int sourceIndex = pPickedItem->GetSourceLinealPos();
    if (sourceIndex < MAX_EQUIPMENT_INDEX || sourceIndex >= MAX_MY_INVENTORY_EX_INDEX)
    {
        CInventoryCtrl::BackupPickedItem();
        return false;
    }

    if (GameLogic::Items::IsHighValueItem(pItem))
    {
        GenericDialogConfig cfg;
        cfg.showCancel = true;
        if (ITEM* pPreviewItem = pPickedItem->GetItem())
        {
            cfg.item3D = *pPreviewItem;
        }
        cfg.lines = {
            { I18N::Game::AnExpensiveItem, true },
            { I18N::Game::CheckTheItemPlease, true },
        };
        const auto priceLines = UI::Inventory::SellPriceLines(pPickedItem->GetItem());
        cfg.lines.insert(cfg.lines.end(), priceLines.begin(), priceLines.end());
        cfg.lines.push_back({ I18N::Game::AreYouSureYouWantToSellIt, true });
        cfg.onPrimary = []
        {
            CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
            int iSourceIndex = pPickedItem ? pPickedItem->GetSourceLinealPos() : -1;
            if (iSourceIndex >= MAX_EQUIPMENT_INDEX && iSourceIndex < MAX_MY_INVENTORY_EX_INDEX)
            {
                UI::Chat::ChangeLines::NoteSaleAsked();
                SocketClient->ToGameServer()->SendSellItemToNpcRequest(iSourceIndex);
                g_pNPCShop->SetSellingItem(true);
            }
            else
            {
                CInventoryCtrl::BackupPickedItem();
            }
        };
        cfg.onCancel = []
        {
            CInventoryCtrl::BackupPickedItem();
        };
        g_pGenericConfirmDialog->Show(std::move(cfg));
        return true;
    }

    UI::Chat::ChangeLines::NoteSaleAsked();
    SocketClient->ToGameServer()->SendSellItemToNpcRequest(sourceIndex);
    g_pNPCShop->SetSellingItem(true);
    return true;
}

bool CInventoryActionController::HandleInventoryRightClickActions(CInventoryCtrl* targetControl, bool mayDrop) const
{
    if (g_pNewUISystem->IsVisible(INTERFACE_INVENTORY_EXT))
    {
        return TryTransferBetweenInventorySections(targetControl);
    }

    ITEM* pItem = targetControl->FindItemAtPointer();
    if (pItem == nullptr)
    {
        return false;
    }

    const int iIndex = targetControl->GetIndexByItem(pItem);

    if (iIndex >= 0 && TryConsumeItem(targetControl, pItem, iIndex))
    {
        return true;
    }

#ifdef LJH_ADD_SYSTEM_OF_EQUIPPING_ITEM_FROM_INVENTORY
    if (g_pMyInventory->IsInvenItem(pItem->Type))
    {
#ifdef LJH_FIX_APP_SHUTDOWN_WEQUIPPING_INVENITEM_WITH_CLICKING_MOUSELBTN
        if (MouseLButton || MouseLButtonPop || MouseLButtonPush)
        {
            return false;
        }
#endif
        if (pItem->Durability == 0)
        {
            return false;
        }

        int iChangeInvenItemStatus = 0;
        (pItem->Durability == 255) ? iChangeInvenItemStatus = 254 : iChangeInvenItemStatus = 255;
        SendRequestEquippingInventoryItem(iIndex, iChangeInvenItemStatus);
        return true;
    }
#endif

    if (!IsItemMovePending())
    {
        // The pad and the touch card never drop: they swap a worn item instead (pad round 6, N1).
        if (TryEquipItem(targetControl, pItem, iIndex, !mayDrop))
        {
            return true;
        }
    }

    if (mayDrop && TryDropItem(targetControl, pItem))
    {
        return true;
    }

    return false;
}

int CInventoryActionController::FindAlternateEquipSlot(int nOriginalSlot, ITEM* pItem) const
{
    if (nOriginalSlot == EQUIPMENT_WEAPON_RIGHT)
    {
        const auto baseClass = gCharacterManager.GetBaseClass(Hero->Class);
        if (baseClass == CLASS_KNIGHT || baseClass == CLASS_DARK || baseClass == CLASS_RAGEFIGHTER)
        {
            const ITEM_ATTRIBUTE* pItemAttr = &ItemAttribute[pItem->Type];
            if (!pItemAttr->TwoHand)
            {
                return EQUIPMENT_WEAPON_LEFT;
            }
        }
    }
    else if (nOriginalSlot == EQUIPMENT_RING_RIGHT)
    {
        return EQUIPMENT_RING_LEFT;
    }

    return -1;
}

bool CInventoryActionController::IsSlotOccupied(int nSlot) const
{
    if (nSlot < 0 || nSlot >= MAX_EQUIPMENT_INDEX)
    {
        return true;
    }

    const ITEM* pEquipment = &CharacterMachine->Equipment[nSlot];
    return (pEquipment->Type != -1);
}

void CInventoryActionController::PostEquipRefusal(const wchar_t* text)
{
    // Repeated clicks on the same item give one line.
    if (!g_pSystemLogBox->CheckChatRedundancy(text))
        g_pSystemLogBox->AddText(text, TYPE_ERROR_MESSAGE);
}

bool CInventoryActionController::TryEquipItem(CInventoryCtrl* targetControl, ITEM* pItem, int iSrcIndex,
                                              bool maySwap) const
{
    const ITEM_ATTRIBUTE* pItemAttr = &ItemAttribute[pItem->Type];
    int nDstIndex = pItemAttr->m_byItemSlot;

    if (nDstIndex < 0 || nDstIndex >= MAX_EQUIPMENT_INDEX)
    {
        return false;
    }

    // A right-click (mouse or the pad's X) puts an item on at once: it says why not, as there is no dragging to
    // show it.
    if (!m_pContext->IsEquipable(nDstIndex, pItem))
    {
        PostEquipRefusal(I18N::Game::PadCannotEquip);
        return true;
    }

    if (IsSlotOccupied(nDstIndex))
    {
        const int nAltSlot = FindAlternateEquipSlot(nDstIndex, pItem);

        if (nAltSlot != -1 && !IsSlotOccupied(nAltSlot))
        {
            nDstIndex = nAltSlot;
        }
        else if (maySwap && iSrcIndex >= 0)
        {
            // Says its own refusals.
            UI::Inventory::EquipSwap::PutOn(iSrcIndex);
            return true;
        }
        else
        {
            PostEquipRefusal(I18N::Game::PadSlotTaken);
            return true;
        }
    }

    if (!m_pContext->IsEquipable(nDstIndex, pItem))
    {
        PostEquipRefusal(I18N::Game::PadCannotEquip);
        return true;
    }

    // Owned by its grid, so a refused move puts it back in its cell.
    if (!CInventoryCtrl::CreatePickedItem(targetControl, pItem))
    {
        return false;
    }

    CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
    if (pPickedItem == nullptr)
    {
        return false;
    }

    targetControl->RemoveItem(pItem);
    pPickedItem->HidePickedItem();

    SendRequestEquipmentItem(STORAGE_TYPE::INVENTORY, iSrcIndex, pItem, STORAGE_TYPE::INVENTORY, nDstIndex);
    return true;
}

bool CInventoryActionController::TryDropItem(CInventoryCtrl* targetControl, ITEM* pItem) const
{
    if (Hero->Dead != 0)
    {
        return false;
    }

    if (GameLogic::Items::IsHighValueItem(pItem))
    {
        g_pSystemLogBox->AddText(I18N::Game::YouAreNotAllowedToDropThisExpensiveItem, TYPE_ERROR_MESSAGE);
        return true;
    }

    if (GameLogic::Items::IsDropBan(pItem))
    {
        g_pSystemLogBox->AddText(I18N::Game::ThisItemCannotBeDropped, TYPE_ERROR_MESSAGE);
        return true;
    }

    if (!CInventoryCtrl::CreatePickedItem(targetControl, pItem))
    {
        return false;
    }

    CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
    if (pPickedItem == nullptr)
    {
        return false;
    }

    targetControl->RemoveItem(pItem);
    pPickedItem->HidePickedItem();

    const int tx = Hero->PositionX;
    const int ty = Hero->PositionY;
    const int sourceIndex = pPickedItem->GetSourceLinealPos();

    SocketClient->ToGameServer()->SendDropItemRequest(tx, ty, sourceIndex);
    SendDropItem = sourceIndex;

    return true;
}

bool CInventoryActionController::RepairItemAtMousePoint(CInventoryCtrl* targetControl) const
{
    ITEM* pItem = targetControl->FindItemAtPointer();
    if (pItem == nullptr)
    {
        return true;
    }

    if (GameLogic::Items::IsRepairBan(pItem))
    {
        return true;
    }

    const int iIndex = targetControl->GetIndex(pItem->x, pItem->y);

    if (g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP) && g_pNPCShop->IsRepairShop())
    {
        UI::Chat::ChangeLines::NoteRepairAsked(*pItem);
        SocketClient->ToGameServer()->SendRepairItemRequest(iIndex, 0);
    }
    else
    {
        UI::Chat::ChangeLines::NoteRepairAsked(*pItem);
        SocketClient->ToGameServer()->SendRepairItemRequest(iIndex, 1);
    }

    return true;
}

bool CInventoryActionController::ApplyJewels(CInventoryCtrl* targetControl, CPickedItem* pPickedItem,
                                                  ITEM* pPickItem, int iSourceIndex, int iTargetIndex) const
{
    if (!IsJewelForItems(pPickItem))
    {
        return false;
    }

    ITEM* pItem = targetControl->FindItem(iTargetIndex);
    if (!pItem)
    {
        return false;
    }

    const int iType = pItem->Type;
    const int iLevel = pItem->Level;
    const int iDurability = pItem->Durability;

    bool bSuccess = true;

    if (iType > ITEM_WINGS_OF_DARKNESS && !GameLogic::Items::IsWingItem(pItem))
    {
        bSuccess = false;
    }

    if (GameLogic::Items::IsAmmunitionType(iType))
    {
        bSuccess = false;
    }

    if ((pPickItem->Type == ITEM_JEWEL_OF_BLESS && iLevel >= 6) ||
        (pPickItem->Type == ITEM_JEWEL_OF_SOUL && iLevel >= 9))
    {
        bSuccess = false;
    }

    if (pPickItem->Type == ITEM_JEWEL_OF_BLESS && iType == ITEM_HORN_OF_FENRIR && iDurability != 255)
    {
        const int iTargetIndex = targetControl->GetIndex(pItem->x, pItem->y);

        mu::ui::window::GenericDialogConfig cfg;
        cfg.showCancel = true;
        cfg.lines.push_back({ I18N::Game::WouldYouLikeToRepairFenrirSHorn, true });
        cfg.onPrimary = [iSourceIndex, iTargetIndex]
        {
            SendRequestUse(iSourceIndex, iTargetIndex);
            CInventoryCtrl::BackupPickedItem();
        };
        cfg.onCancel = [] { CInventoryCtrl::BackupPickedItem(); };
        mu::ui::window::g_pGenericConfirmDialog->Show(std::move(cfg));

        pPickedItem->HidePickedItem();
        return true;
    }

    if (pPickItem->Type == ITEM_JEWEL_OF_HARMONY)
    {
        if (g_SocketItemMgr.IsSocketItem(pItem))
        {
            bSuccess = false;
        }
        else if (pItem->Jewel_Of_Harmony_Option != 0)
        {
            bSuccess = false;
        }
        else
        {
            const StrengthenItem strengthitem = g_pUIJewelHarmonyinfo->GetItemType(static_cast<int>(pItem->Type));

            if (strengthitem == SI_None)
            {
                bSuccess = false;
            }
        }
    }

    // MU Moldova: the Essence of the Boss (balance 2026-11-29): the client itself refuses an item that can't take it
    // (UIJewelHarmony::TakesBossEssence, as InventoryCtrl's drop check) and sends nothing; the server's blue message
    // explains only refusals the client can't foresee.
    if (pPickItem->Type == ITEM_BOSS_ESSENCE && !g_pUIJewelHarmonyinfo->TakesBossEssence(*pItem))
    {
        bSuccess = false;
    }

    if (GameLogic::Items::IsRefineStone(pPickItem))
    {
        if (g_SocketItemMgr.IsSocketItem(pItem))
        {
            bSuccess = false;
        }
        else if (pItem->Jewel_Of_Harmony_Option == 0)
        {
            bSuccess = false;
        }
    }

    if (GameLogic::Items::IsLuckyItemType(pItem->Type))
    {
        bSuccess = false;
    }

    if (bSuccess)
    {
        const int targetIndex = targetControl->GetIndexByItem(pItem);
        SendRequestUse(iSourceIndex, targetIndex);
        GameLogic::Items::JewelUpgrade::RememberTarget(targetIndex, GetTickCount());
        PlayBuffer(SOUND_GET_ITEM01);
        return true;
    }

    // Only a piece of gear says why: a jewel let go on another jewel or a potion goes on to stack or swap.
    const bool targetIsGear = iType <= ITEM_WINGS_OF_DARKNESS || GameLogic::Items::IsWingItem(pItem);
    if (targetIsGear)
        g_pSystemLogBox->AddText(I18N::Game::JewelCantUseOnItem, mu::ui::window::TYPE_ERROR_MESSAGE);
    return false;
}

bool CInventoryActionController::TryStackItems(CInventoryCtrl* targetControl, ITEM* pPickItem,
                                                    int iSourceIndex, int iTargetIndex) const
{
    if (ITEM* pItem = targetControl->FindItem(iTargetIndex))
    {
        if (targetControl->AreItemsStackable(pPickItem, pItem))
        {
            SendRequestEquipmentItem(STORAGE_TYPE::INVENTORY, iSourceIndex, pPickItem, STORAGE_TYPE::INVENTORY,
                                     iTargetIndex);
            return true;
        }
    }

    return false;
}

// IsUsedFromBag names every item this takes: an item added here goes there too, or the phone's item card
// offers no Use for it.
bool CInventoryActionController::TryConsumeItem(CInventoryCtrl* targetControl, ITEM* pItem, int iIndex) const
{
    if (pItem == nullptr)
    {
        return false;
    }

    // MU Moldova: the Seal of Ascension (battle pass) is used, not worn (server add-on SealOfAscension.cs).
    if (pItem->Type == ITEM_TOWN_PORTAL_SCROLL || pItem->Type == ITEM_SEAL_OF_ASCENSION)
    {
        SendRequestUse(iIndex, 0);
        return true;
    }

    const auto isApple = pItem->Type == ITEM_APPLE;
    const auto isPotion = (pItem->Type >= ITEM_APPLE && pItem->Type <= ITEM_ALE) ||
                          (pItem->Type >= ITEM_SMALL_SHIELD_POTION && pItem->Type <= ITEM_LARGE_COMPLEX_POTION);

    if (IsTakenAtOnce(pItem))
    {
        SendRequestUse(iIndex, 0);
        if (isApple)
        {
            PlayBuffer(SOUND_EAT_APPLE01);
        }
        else if (isPotion)
        {
            PlayBuffer(SOUND_DRINK01);
        }

        return true;
    }

    if (GameLogic::Items::IsElixir(pItem))
    {
        std::list<eBuffState> secretPotionbufflist;
        secretPotionbufflist.push_back(eBuff_SecretPotion1);
        secretPotionbufflist.push_back(eBuff_SecretPotion2);
        secretPotionbufflist.push_back(eBuff_SecretPotion3);
        secretPotionbufflist.push_back(eBuff_SecretPotion4);
        secretPotionbufflist.push_back(eBuff_SecretPotion5);

        if (g_isCharacterBufflist((&Hero->Object), secretPotionbufflist) == eBuffNone)
        {
            SendRequestUse(iIndex, 0);
            return true;
        }

        CreateOkMessageBox(I18N::Game::YouCannotUseThisItemWhileThePotionEffectsRemainActive, RGBA(255, 30, 0, 255));
        return false;
    }

    if ((pItem->Type >= ITEM_RESET_FRUIT_STRENGTH && pItem->Type <= ITEM_RESET_FRUIT_ENERGY) ||
        (pItem->Type == ITEM_RESET_FRUIT_CONTROL && gCharacterManager.GetBaseClass(Hero->Class) == CLASS_DARK_LORD))
    {
        WORD point[5] = {
            0,
        };
        point[0] = CharacterAttribute->Strength + CharacterAttribute->AddStrength;
        point[1] = CharacterAttribute->Dexterity + CharacterAttribute->AddDexterity;
        point[2] = CharacterAttribute->Vitality + CharacterAttribute->AddVitality;
        point[3] = CharacterAttribute->Energy + CharacterAttribute->AddEnergy;
        point[4] = CharacterAttribute->Charisma + CharacterAttribute->AddCharisma;

        const unsigned char nStat[MAX_CLASS][5] = {
            18, 18, 15, 30, 0,  28, 20, 25, 10, 0,  22, 25, 20, 15, 0,  26, 26, 26,
            26, 0,  26, 20, 20, 15, 25, 21, 21, 18, 23, 0,  32, 27, 25, 20, 0,
        };

        const int attributeType = pItem->Type - (ITEM_RESET_FRUIT_STRENGTH);
        const int characterClass = gCharacterManager.GetBaseClass(Hero->Class);
        point[attributeType] -= nStat[characterClass][attributeType];

        if (point[attributeType] < (pItem->Durability * 10))
        {
            g_pMyInventory->SetStandbyItemKey(pItem->Key);

            wchar_t strName[50] = { 0, };
            if (pItem->Type == ITEM_RESET_FRUIT_STRENGTH)
                mu_swprintf(strName, L"%ls", I18N::Game::STR);
            else if (pItem->Type == ITEM_RESET_FRUIT_QUICKNESS)
                mu_swprintf(strName, L"%ls", I18N::Game::AGI);
            else if (pItem->Type == ITEM_RESET_FRUIT_HEALTH)
                mu_swprintf(strName, L"%ls", I18N::Game::STA);
            else if (pItem->Type == ITEM_RESET_FRUIT_ENERGY)
                mu_swprintf(strName, L"%ls", I18N::Game::ENG);
            else if (pItem->Type == ITEM_RESET_FRUIT_CONTROL)
                mu_swprintf(strName, L"%ls", I18N::Game::Command);

            GenericDialogConfig cfg;
            cfg.showCancel = true;
            cfg.item3D = *pItem;
            cfg.lines = {
                { strName, true },
                { I18N::Game::ThisIsMoreThanTheValueOfYourResettablePoints, true },
                { I18N::Game::WouldYouLikeToReset, true },
            };
            cfg.onPrimary = []
            {
                BYTE srcIndex = g_pMyInventory->GetStandbyItemIndex();
                SendRequestUse(srcIndex, 0);
            };
            g_pGenericConfirmDialog->Show(std::move(cfg));
            return false;
        }

        SendRequestUse(iIndex, 0);
        return true;
    }

    if (pItem->Type == ITEM_RESET_FRUIT_CONTROL && gCharacterManager.GetBaseClass(Hero->Class) != CLASS_DARK_LORD)
    {
        CreateOkMessageBox(I18N::Game::OnlyDarklordCanUseIt);
        return true;
    }

    if (pItem->Type == ITEM_ARMOR_OF_GUARDSMAN)
    {
        if (IsUnitedMarketPlace())
        {
            wchar_t szOutputText[512];
            mu_swprintf(szOutputText, L"%ls %ls", I18N::Game::YouCannotEnterChaosCastle, I18N::Game::FromTheMarketInLorencia);
            CreateOkMessageBox(szOutputText);
            return true;
        }

        if (Hero->SafeZone == false)
        {
            CreateOkMessageBox(I18N::Game::YouCanOnlyUseThisInASafeZone);
            return false;
        }

        SocketClient->ToGameServer()->SendMiniGameOpeningStateRequest(MiniGameType::ChaosCastle, pItem->Level);
        g_pMyInventory->SetStandbyItemKey(pItem->Key);
        return true;
    }

    if (pItem->Type == ITEM_DEVIL_SQUARE_TICKET)
    {
        const BYTE byPossibleLevel = CaculateFreeTicketLevel(FREETICKET_TYPE_DEVILSQUARE);
        SocketClient->ToGameServer()->SendMiniGameOpeningStateRequest(MiniGameType::DevilSquare, byPossibleLevel);
        return false;
    }

    if (pItem->Type == ITEM_BLOOD_CASTLE_TICKET)
    {
        const BYTE byPossibleLevel = CaculateFreeTicketLevel(FREETICKET_TYPE_BLOODCASTLE);
        SocketClient->ToGameServer()->SendMiniGameOpeningStateRequest(MiniGameType::BloodCastle, byPossibleLevel);
        return false;
    }

    if (pItem->Type == ITEM_KALIMA_TICKET)
    {
        if (Hero->SafeZone || gMapManager.InHellas())
        {
            g_pSystemLogBox->AddText(I18N::Game::CanTBeUsedInTheSafeZone, TYPE_ERROR_MESSAGE);
            return false;
        }

        SendRequestUse(iIndex, 0);
        return true;
    }

    if (pItem->Type == ITEM_ILLUSION_TEMPLE_TICKET)
    {
        const BYTE byPossibleLevel = CaculateFreeTicketLevel(FREETICKET_TYPE_CURSEDTEMPLE);
        SocketClient->ToGameServer()->SendMiniGameOpeningStateRequest(MiniGameType::CursedTemple, byPossibleLevel);
        return true;
    }

    if (pItem->Type == ITEM_OPEN_ACCESS_TICKET_TO_CHAOS_CASTLE)
    {
        if (Hero->SafeZone == false)
        {
            CreateOkMessageBox(I18N::Game::YouCanOnlyUseThisInASafeZone);
            return false;
        }

        SocketClient->ToGameServer()->SendMiniGameOpeningStateRequest(MiniGameType::ChaosCastle, pItem->Level);
        g_pMyInventory->SetStandbyItemKey(pItem->Key);
        return true;
    }

    if (pItem->Type == ITEM_SCROLL_OF_BLOOD)
    {
        SocketClient->ToGameServer()->SendMiniGameOpeningStateRequest(MiniGameType::CursedTemple, pItem->Level);
        return true;
    }

    if (pItem->Type == ITEM_DEVILS_INVITATION)
    {
        SocketClient->ToGameServer()->SendMiniGameOpeningStateRequest(MiniGameType::DevilSquare, pItem->Level);
        return true;
    }

    if (pItem->Type == ITEM_INVISIBILITY_CLOAK)
    {
        if (pItem->Level == 0)
        {
            g_pSystemLogBox->AddText(I18N::Game::IncorrectItem, TYPE_ERROR_MESSAGE);
        }
        else
        {
            SocketClient->ToGameServer()->SendMiniGameOpeningStateRequest(MiniGameType::BloodCastle, pItem->Level - 1);
        }

        return true;
    }

    if (IsSkillBook(pItem))
    {
        // MU Moldova: the client asks only what the server asks (OpenMU's item requirements). 12:44 Crystal of
        // Destruction is the one book with a quest requirement, Marlon's "Gain Hero Status"; Nova, Wizardry
        // Enhance, Multi-Shot and Recovery go to the level and stat check as the other books do.
        if (GameLogic::Items::SkillBookNeedsHeroStatusQuest(pItem->Type) &&
            g_csQuest.getQuestState2(QUEST_CHANGE_UP_3) != QUEST_END)
        {
            PostEquipRefusal(I18N::Game::SkillBookNeedsHeroQuest);
            return true;
        }

        bool bReadBookGem = true;

        if (pItem->Type == ITEM_SCROLL_OF_CHAOTIC_DISEIER)
        {
            if (CharacterAttribute->Level < 220)
            {
                bReadBookGem = false;
            }
        }

        if (bReadBookGem)
        {
            const WORD wStrength = CharacterAttribute->Strength + CharacterAttribute->AddStrength;
            const WORD wEnergy = CharacterAttribute->Energy + CharacterAttribute->AddEnergy;

            if (CharacterAttribute->Level >= ItemAttribute[pItem->Type].RequireLevel &&
                wEnergy >= pItem->RequireEnergy && wStrength >= pItem->RequireStrength)
            {
                SendRequestUse(iIndex, 0);
                return true;
            }
        }

        // Not learnable yet: say so, and the right-click never goes on to drop the book on the ground.
        PostEquipRefusal(I18N::Game::SkillBookNotLearnable);
        return true;
    }

    if (pItem->Type == ITEM_FRUITS)
    {
        if (CharacterAttribute->Level < 10)
        {
            CreateOkMessageBox(I18N::Game::MustBeOverLevel10ToUseFruits);
            return true;
        }

        bool bEquipmentEmpty = true;
        for (int i = 0; i < MAX_EQUIPMENT; i++)
        {
            if (CharacterMachine->Equipment[i].Type != -1)
            {
                bEquipmentEmpty = false;
                break;
            }
        }

        if (!bEquipmentEmpty)
        {
            CreateOkMessageBox(I18N::Game::ToDecreaseTheFruitWeaponsArmorsAndOthersMustBeRemoved);
            return true;
        }

        if (pItem->Level == 4) // Command Fruit
        {
            if (gCharacterManager.GetBaseClass(CharacterAttribute->Class) != CLASS_DARK_LORD)
            {
                CreateOkMessageBox(I18N::Game::OnlyDarklordCanUseIt);
                return true;
            }
        }

        g_pMyInventory->SetStandbyItemKey(pItem->Key);

        wchar_t strName[50] = { 0, };
        switch (pItem->Level)
        {
        case 0: mu_swprintf(strName, L"%ls", I18N::Game::ENG); break;
        case 1: mu_swprintf(strName, L"%ls", I18N::Game::STA); break;
        case 2: mu_swprintf(strName, L"%ls", I18N::Game::AGI); break;
        case 3: mu_swprintf(strName, L"%ls", I18N::Game::STR); break;
        case 4: mu_swprintf(strName, L"%ls", I18N::Game::Command); break;
        }

        GenericDialogConfig cfg;
        cfg.showCancel = true;
        cfg.item3D = *pItem;
        cfg.lines = {
            { strName, true },
            { I18N::Game::DoYouWantToUseTheFruit, true },
        };
        cfg.onPrimary = [item3D = *cfg.item3D, itemName = std::wstring(strName)]
        {
            // Chained follow-up confirm -- Create/Decrease/Cancel, matching native
            // CUseFruitCheckMsgBox exactly. item3D/itemName are the same values already computed
            // above (not re-read from pItem, which may not outlive this callback). byIndex is
            // looked up fresh in each callback (not captured here), same as native's own
            // AddBtnDown/MinusBtnDown -- the standby item key was already latched via
            // SetStandbyItemKey() above.
            wchar_t strText[128] = { 0, };
            mu_swprintf(strText, I18N::Game::FruitCaption, itemName.c_str());

            GenericDialogConfig fruitCfg;
            fruitCfg.item3D = item3D;
            fruitCfg.lines = {
                { strText, true },
                { I18N::Game::Choose, true },
            };
            fruitCfg.primaryLabel = I18N::Game::Create;
            fruitCfg.onPrimary = []
            {
                BYTE byIndex = g_pMyInventory->GetStandbyItemIndex();
                SendRequestUse(byIndex, 0, true);
            };
            fruitCfg.secondaryLabel = I18N::Game::Decrease;
            fruitCfg.onSecondary = []
            {
                BYTE byIndex = g_pMyInventory->GetStandbyItemIndex();
                SendRequestUse(byIndex, 0, false);
            };
            fruitCfg.showCancel = true;
            g_pGenericConfirmDialog->Show(std::move(fruitCfg));
        };
        g_pGenericConfirmDialog->Show(std::move(cfg));
        return true;
    }

    if (pItem->Type == ITEM_LIFE_STONE_ITEM)
    {
        bool bUse = false;
        switch (pItem->Level)
        {
        case 0:
            bUse = true;
            break;
        case 1:
            if (Hero->GuildStatus != G_MASTER)
                bUse = true;
            break;
        }

        if (bUse)
        {
            SendRequestUse(iIndex, 0);
            return true;
        }

        return false;
    }

    if (pItem->Type == ITEM_TALISMAN_OF_RESURRECTION)
    {
        if (g_PortalMgr.IsRevivePositionSaved())
        {
            if (g_PortalMgr.IsPortalUsable())
            {
                g_pMyInventory->SetStandbyItemKey(pItem->Key);
                mu::ui::window::GenericDialogConfig cfg;
                cfg.showCancel = true;
                cfg.lines.push_back({ I18N::Game::WouldYouLikeToSaveTheLocation, false });
                cfg.onPrimary = []
                {
                    BYTE srcIndex = g_pMyInventory->GetStandbyItemIndex();
                    SendRequestUse(srcIndex, 0);
                };
                mu::ui::window::g_pGenericConfirmDialog->Show(std::move(cfg));
            }
            else
            {
                CreateOkMessageBox(I18N::Game::YouCannotUseTheItemAtCertainApplicableLocations);
            }
        }

        return false;
    }

    if (pItem->Type == ITEM_TALISMAN_OF_MOBILITY)
    {
        if (g_PortalMgr.IsPortalUsable())
        {
            if (pItem->Durability == 2)
            {
                if (g_PortalMgr.IsPortalPositionSaved())
                {
                    CreateOkMessageBox(I18N::Game::ThisItemCannotBeUsedAlongWithAnItemThatSAlreadyInUse);
                }
                else
                {
                    g_pMyInventory->SetStandbyItemKey(pItem->Key);
                    mu::ui::window::GenericDialogConfig cfg;
                    cfg.showCancel = true;
                    cfg.lines.push_back({ I18N::Game::WouldYouLikeToSaveTheLocation, false });
                    cfg.onPrimary = []
                    {
                        g_PortalMgr.SavePortalPosition();
                        BYTE srcIndex = g_pMyInventory->GetStandbyItemIndex();
                        SendRequestUse(srcIndex, 0);
                    };
                    mu::ui::window::g_pGenericConfirmDialog->Show(std::move(cfg));
                }
            }
            else if (pItem->Durability == 1)
            {
                g_pMyInventory->SetStandbyItemKey(pItem->Key);
                mu::ui::window::GenericDialogConfig cfg;
                cfg.showCancel = true;
                cfg.lines.push_back({ I18N::Game::WouldYouLikeToSaveTheLocation, false });
                cfg.onPrimary = []
                {
                    BYTE srcIndex = g_pMyInventory->GetStandbyItemIndex();
                    SendRequestUse(srcIndex, 0);
                };
                mu::ui::window::g_pGenericConfirmDialog->Show(std::move(cfg));
            }
        }
        else
        {
            CreateOkMessageBox(I18N::Game::YouCannotUseTheItemAtCertainApplicableLocations);
        }

        return false;
    }

    if (pItem->Type == ITEM_INVITATION_TO_SANTA_VILLAGE)
    {
        g_pMyInventory->SetStandbyItemKey(pItem->Key);
        mu::ui::window::GenericDialogConfig cfg;
        cfg.showCancel = true;
        cfg.lines.push_back({ I18N::Game::WouldYouLikeToMoveToTheSantaSVillage, false });
        cfg.onPrimary = []
        {
            if (ITEM* pStandbyItem = g_pMyInventory->GetStandbyItem())
            {
                int iSrcIndex = g_pMyInventory->GetStandbyItemIndex();
                SendRequestUse(iSrcIndex, 0);
            }
        };
        mu::ui::window::g_pGenericConfirmDialog->Show(std::move(cfg));
    }

    return false;
}

bool CInventoryActionController::TryTransferBetweenInventorySections(CInventoryCtrl* sourceControl) const
{
    if (sourceControl == nullptr || g_pMyInventoryExt == nullptr)
    {
        return false;
    }

    ITEM* pItem = sourceControl->FindItemAtPointer();
    if (pItem == nullptr)
    {
        return false;
    }

    const int sourceIndex = sourceControl->GetIndexByItem(pItem);
    if (sourceIndex < 0)
    {
        return false;
    }

    const ITEM_ATTRIBUTE* itemAttribute = &ItemAttribute[pItem->Type];
    int destinationIndex = -1;

    if (sourceControl == g_pMyInventory->GetInventoryCtrl())
    {
        destinationIndex = g_pMyInventoryExt->FindEmptySlot(itemAttribute->Width, itemAttribute->Height);
    }
    else
    {
        destinationIndex = m_pContext->FindEmptySlot(pItem);
    }

    if (destinationIndex == -1 || destinationIndex == sourceIndex)
    {
        return true;
    }

    if (!CInventoryCtrl::CreatePickedItem(sourceControl, pItem))
    {
        return false;
    }

    sourceControl->RemoveItem(pItem);

    CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
    if (pPickedItem == nullptr || pPickedItem->GetItem() == nullptr)
    {
        CInventoryCtrl::BackupPickedItem();
        return false;
    }

    pPickedItem->HidePickedItem();

    if (!SendRequestEquipmentItem(STORAGE_TYPE::INVENTORY, sourceIndex, pPickedItem->GetItem(), STORAGE_TYPE::INVENTORY,
                                  destinationIndex))
    {
        CInventoryCtrl::BackupPickedItem();
        return false;
    }

    return true;
}

} // namespace mu::ui::window
