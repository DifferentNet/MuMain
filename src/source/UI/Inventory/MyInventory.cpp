
#include "stdafx.h"
#include "UI/Inventory/MyInventory.h"
#include "Core/Input/KeyBindingsRuntime.h"
#include "UI/HUD/KeyHint.h"
#include "UI/Core/WindowSystem.h"
#include "I18N/All.h"
extern bool SelectFlag;
#ifdef _EDITOR
#include "UI/Console/MuEditorConsoleUI.h"
#endif
#include "UI/Dialogs/CustomMessageBox.h"
#include "Engine/AI/GOBoid.h"
#include "Render/Effects/ZzzEffect.h"
#include "GameLogic/Pets/GIPetManager.h"
#include "GameLogic/Pets/w_PetProcess.h"
#include "Character/CSParts.h"
#include "UI/Inventory/UIJewelHarmony.h"
#include "GameLogic/Events/Cinematic/CDirection.h"
#include "Engine/Object/ZzzInventory.h"
#include "Render/Terrain/ZzzLodTerrain.h"
#include "GameLogic/Quests/CSQuest.h"
#include "Guild/GuildTypes.h"
#include "UI/Core/UIManager.h"
#include "GameLogic/Items/CSItemOption.h"
#include "World/MapInfra/MapManager.h"
#include "Network/Server/SocketSystem.h"
#include "World/MapInfra/PortalMgr.h"
#ifdef CSK_FIX_BLUELUCKYBAG_MOVECOMMAND
#include "GameLogic/Events/Event.h"
#endif // CSK_FIX_BLUELUCKYBAG_MOVECOMMAND
#include "GameLogic/Items/ChangeRingManager.h"
#include "GameLogic/Items/EquipmentRestrictions.h"
#include "GameLogic/Social/MonkSystem.h"
#include "Character/CharacterManager.h"
#include "GameLogic/Items/ItemCategories.h"
#include "Data/GameData/ItemData/ItemDatabase.h"
#include "Audio/DSPlaySound.h"
#include "Engine/Object/ZzzInterface.h"
#include "UI/Scaling/UITransform.h"
#include "GameLogic/Items/ShopRestrictions.h"
#include "GameLogic/Items/TradeRestrictions.h"
#include "UI/Inventory/BagPages.h"
#include "UI/Inventory/InventorySort.h"
#include "UI/Inventory/ItemCellRarityClass.h"
#include "UI/Inventory/JunkSale.h"
#include "UI/Mobile/InterfaceMode.h"
#include "UI/Inventory/InventoryExtension.h"
#include "UI/Dialogs/GenericConfirmDialog.h"
#include "GameLogic/Items/FieldRepair.h"
#include "UI/Chat/ChatMessages.h"
#include "UI/Chat/ItemLinks.h"
#include "UI/Chat/ItemLinkWire.h"

// RmlUi migration -- see this class's header comment.
#include "Render/RmlUi/RmlUiRuntime.h"
#include "UI/RmlBridge/RmlTheme.h"
#include "UI/RmlBridge/RmlStyleKeys.h"
#include "UI/RmlBridge/RmlDraggable.h"
#include "UI/RmlBridge/RmlElementBox.h"
#include "UI/RmlBridge/RmlPointer.h"
#include "UI/RmlBridge/RmlWindowClose.h"
#include "UI/RmlBridge/RmlDocumentVisibility.h"
#include "UI/RmlBridge/RmlNativeTextSize.h"
#include "UI/RmlBridge/RmlTooltip.h"
#include "UI/Placement/WindowPlacement.h"
#include "UI/Tooltip/LegacyTextListTooltip.h"
#include "UI/Inventory/ItemOptionTooltipModel.h"
#include "Core/Utilities/StringUtils.h"
#include "Core/Input/TouchInput.h"
#include "UI/Mobile/ClickSource.h"
#include "UI/Mobile/ItemCard.h"
#include "Engine/Object/ZzzOpenData.h"
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <cmath>
#include <string_view>
#include <utility>
#include "UI/Chat/CharacterChangeLines.h"
#ifdef __EMSCRIPTEN__
#include "Core/Utilities/FirstOpenTiming.h"
#endif

namespace
{
// Text-area width the original client gave the set option tooltip (CSItemOption::RenderSetOptionList() passes
// RenderTipTextList() a Tab of 120 reference pixels, doubled into the width).
constexpr float kSetOptionTooltipWidth = 240.0f;
} // namespace

using namespace SEASON3B;
using namespace mu::ui::window;

namespace
{
// The paperdoll's slots, the theme's element for each and its item box (#<id>_item).
struct SlotAnchor
{
    int slot;
    const char* id;
    const char* itemId;
};
constexpr SlotAnchor SlotAnchors[] = {
    {EQUIPMENT_HELPER, "slot_helper", "slot_helper_item"},
    {EQUIPMENT_HELM, "slot_helm", "slot_helm_item"},
    {EQUIPMENT_WING, "slot_wing", "slot_wing_item"},
    {EQUIPMENT_WEAPON_LEFT, "slot_weapon_left", "slot_weapon_left_item"},
    {EQUIPMENT_ARMOR, "slot_armor", "slot_armor_item"},
    {EQUIPMENT_WEAPON_RIGHT, "slot_weapon_right", "slot_weapon_right_item"},
    {EQUIPMENT_GLOVES, "slot_gloves", "slot_gloves_item"},
    {EQUIPMENT_PANTS, "slot_pants", "slot_pants_item"},
    {EQUIPMENT_BOOTS, "slot_boots", "slot_boots_item"},
    {EQUIPMENT_RING_LEFT, "slot_ring_left", "slot_ring_left_item"},
    {EQUIPMENT_AMULET, "slot_amulet", "slot_amulet_item"},
    {EQUIPMENT_RING_RIGHT, "slot_ring_right", "slot_ring_right_item"},
};
// This window's slot in the workspace (WindowSystem.cpp), and #panel's class beside a neighbour there.
constexpr const char* PlacementSlotName = "inventory";
constexpr const char* BesideClass = "beside";

// An element's drawn border box, or an empty one while it is hidden: RmlUi keeps a hidden element's
// last box, so a slot the theme hides would still take clicks and draw its item there.
void ShownBox(Rml::Element* element, Rml::Vector2f& offset, Rml::Vector2f& size)
{
    if (element == nullptr || !element->IsVisible(true) ||
        !UI::RmlBridge::DrawnBox(*element, Rml::BoxArea::Border, offset, size))
        offset = size = Rml::Vector2f(0.f, 0.f);
}

// Core::Input::Touch's question: an item on the mouse turns no finger held still into a right click.
bool IsCarryingItem()
{
    return CInventoryCtrl::GetPickedItem() != nullptr;
}

// A window that takes the item on the mouse (a shop, the storage, a trade, the chaos machine...): an
// item let go over the world is meant for it, not for the ground, and worn gear tapped is lifted for it.
bool IsWindowTakingHeldItemOpen()
{
    return g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP) || g_pNewUISystem->IsVisible(INTERFACE_TRADE) ||
           g_pNewUISystem->IsVisible(INTERFACE_DEVILSQUARE) || g_pNewUISystem->IsVisible(INTERFACE_BLOODCASTLE) ||
           g_pNewUISystem->IsVisible(INTERFACE_MIXINVENTORY) || g_pNewUISystem->IsVisible(INTERFACE_STORAGE) ||
           g_pNewUISystem->IsVisible(INTERFACE_MYSHOP_INVENTORY) ||
           g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_LUCKYITEMWND) ||
           g_pNewUISystem->IsVisible(INTERFACE_PURCHASESHOP_INVENTORY);
}
} // namespace

CMyInventory::CMyInventory()
{
    m_pNewUIMng = nullptr;
    m_pNewInventoryCtrl = nullptr;

    memset(&m_EquipmentSlots, 0, sizeof(EQUIPMENT_ITEM) * MAX_EQUIPMENT_INDEX);
    m_iPointedSlot = -1;

    m_MyShopMode = MYSHOP_MODE_OPEN;
    m_RepairMode = SEASON3B::REPAIR_MODE_OFF;
    m_dwStandbyItemKey = 0;

    m_bRepairEnableLevel = false;
    m_bMyShopOpen = false;
}

CMyInventory::~CMyInventory()
{
    Release();
}

bool CMyInventory::Create(CManager* pNewUIMng)
{
    if (nullptr == pNewUIMng || nullptr == g_pNewItemMng)
        return false;

    m_pNewUIMng = pNewUIMng;
    m_pNewUIMng->AddUIObj(INTERFACE_INVENTORY, this);

    m_pNewInventoryCtrl = new CInventoryCtrl;
    if (false == m_pNewInventoryCtrl->Create(STORAGE_TYPE::INVENTORY, g_pNewItemMng, this, 8, 8, MAX_EQUIPMENT))
    {
        SAFE_DELETE(m_pNewInventoryCtrl);
        return false;
    }

    m_ActionController.SetContext(this);
    Core::Input::Touch::SetCarryQuery(&IsCarryingItem);
    LoadImages();
    SetEquipmentSlotInfo();

    BuildRmlUi();

    Show(false);
    return true;
}

void CMyInventory::BindRmlModel(Rml::DataModelConstructor& c, MyInventoryRmlModel& model)
{
    UI::RmlBridge::BindWindowClose(c, INTERFACE_INVENTORY);
    model.textPx = UI::RmlBridge::NativeTextPx(UI::Scaling::FontRole::Normal);
    c.Bind("text_px", &model.textPx);

    c.Bind("title", &model.title);
    c.Bind("gold_text", &model.goldText);
    c.Bind("zen_caption", &model.zenCaption);
    c.Bind("gold_tier", &model.goldTier);

    c.Bind("repair_visible", &model.repairVisible);
    c.Bind("repair_tooltip", &model.repairTooltip);
    c.Bind("repair_all_visible", &model.repairAllVisible);
    c.Bind("repair_all_tooltip", &model.repairAllTooltip);
    c.Bind("repair_all_count", &model.repairAllCount);

    c.Bind("myshop_visible", &model.myShopVisible);
    c.Bind("myshop_mode_open", &model.myShopModeOpen);
    c.Bind("myshop_locked", &model.myShopLocked);
    c.Bind("myshop_tooltip", &model.myShopTooltip);

    c.Bind("exit_tooltip", &model.exitTooltip);
    c.Bind("jewel_bank_tooltip", &model.jewelBankTooltip);

    c.Bind("set_option_label", &model.setOptionLabel);
    c.Bind("set_option_active", &model.setOptionActive);
    c.Bind("combat_power_known", &model.combatPowerKnown);
    c.Bind("combat_power_label", &model.combatPowerLabel);
    c.Bind("combat_power_hint", &model.combatPowerHint);
    c.RegisterArray<std::vector<Rml::String>>();
    c.Bind("slot_states", &model.slotStates);
    UI::Items::RegisterItemGridCells(c);
    c.Bind("grid_cells", &model.gridCells);
    c.Bind("pages_visible", &model.pagesVisible);
    c.Bind("bag_page", &model.bagPage);
    c.Bind("bag_page2_locked", &model.bagPage2Locked);
    c.Bind("bag_locked", &model.bagLocked);
    c.Bind("bag_buying", &model.bagBuying);
    c.Bind("bag_locked_text", &model.bagLockedText);
    c.Bind("bag_cells_text", &model.bagCellsText);
    c.Bind("bag_price_text", &model.bagPriceText);
    c.Bind("bag_buy_label", &model.bagBuyLabel);
    c.Bind("bag_sort_busy", &model.bagSortBusy);
    c.Bind("bag_sort_tooltip", &model.bagSortTooltip);
    c.Bind("junk_mark_shown", &model.junkMarkShown);
    c.Bind("junk_mark_tooltip", &model.junkMarkTooltip);

    c.BindEventCallback("my_inventory_bag_page",
        [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args)
        {
            if (!args.empty())
                SetBagPage(args[0].Get<int>());
        });
    c.BindEventCallback("my_inventory_bag_buy",
        [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { AskBagPageBuy(); });
    c.BindEventCallback("my_inventory_bag_sort",
        [](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&)
        {
            UI::Inventory::Sort().Request(UI::Inventory::InventorySort::Target::Bag);
        });
    c.BindEventCallback("my_inventory_mark_junk",
        [](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { UI::Inventory::JunkSale::MarkPlainGear(); });

    c.BindEventCallback("my_inventory_set_option_hover",
        [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&)
        {
            m_RmlView.GetModel().setOptionHovered = true;
        });
    c.BindEventCallback("my_inventory_set_option_unhover",
        [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&)
        {
            m_RmlView.GetModel().setOptionHovered = false;
        });

    c.BindEventCallback("my_inventory_exit_click",
        [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&)
        {
            if (g_pNewUISystem->IsVisible(INTERFACE_MYSHOP_INVENTORY))
                g_pNewUISystem->Hide(INTERFACE_MYSHOP_INVENTORY);
            g_pNewUISystem->Hide(INTERFACE_INVENTORY);
        });
    c.BindEventCallback("my_inventory_repair_click",
        [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { ToggleRepairMode(); });
    c.BindEventCallback("my_inventory_repair_all_click",
        [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { RequestFieldRepairAll(); });
    c.BindEventCallback("my_inventory_myshop_click",
        [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&)
        {
            if (m_bMyShopLocked) return;
            if (m_MyShopMode == MYSHOP_MODE_OPEN)
            {
                ChangeMyShopButtonStateClose();
                g_pNewUISystem->Show(INTERFACE_MYSHOP_INVENTORY);
            }
            else if (m_MyShopMode == MYSHOP_MODE_CLOSE)
            {
                ChangeMyShopButtonStateOpen();
                g_pNewUISystem->Hide(INTERFACE_MYSHOP_INVENTORY);
                g_pNewUISystem->Hide(INTERFACE_PURCHASESHOP_INVENTORY);
            }
        });
    c.BindEventCallback("my_inventory_jewel_bank_click",
        [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&)
        {
            PlayBuffer(SOUND_CLICK01);
            g_pNewUISystem->Toggle(INTERFACE_JEWEL_BANK);
        });
}

// #title is the drag handle (MakeDraggable). The paperdoll and grid follow their drawn boxes, so
// they move with it. The position lasts until the workspace places it again.
void CMyInventory::OnRmlBuilt()
{
    // A fresh document formats its texts on the next sync.
    m_SyncedTextInputs.reset();
    m_SyncedCombatPower.reset();
    Rml::Element* panelEl = m_RmlView.Document()->GetElementById("panel");
    Rml::Element* titleEl = m_RmlView.Document()->GetElementById("title");
    if (panelEl && titleEl)
        UI::RmlBridge::MakeDraggable(titleEl, panelEl);
}

void CMyInventory::BuildRmlUi()
{
    m_RmlView.Ensure();
}

void CMyInventory::Release()
{
    Core::Input::Touch::SetCarryQuery(nullptr);
    m_ItemTarget.Disable();
    UnequipAllItems();
    DeleteAllItems();

    UnloadImages();

    SAFE_DELETE(m_pNewInventoryCtrl);

    if (m_pNewUIMng)
    {
        m_pNewUIMng->RemoveUIObj(this);
        m_pNewUIMng = nullptr;
    }

    m_RmlView.Release();
}

bool CMyInventory::EquipItem(int iIndex, std::span<const BYTE> pbyItemPacket)
{
    if (iIndex < 0 || iIndex >= MAX_EQUIPMENT_INDEX || !g_pNewItemMng || !CharacterMachine)
    {
        return false;
    }

    ITEM* pTargetItemSlot = &CharacterMachine->Equipment[iIndex];
    if (pTargetItemSlot->Type > 0)
    {
        UnequipItem(iIndex);
    }

    ITEM* pTempItem = g_pNewItemMng->CreateItem(pbyItemPacket);

    if (nullptr == pTempItem)
    {
        return false;
    }

    if (pTempItem->Type == ITEM_DARK_HORSE_ITEM)
    {
        SocketClient->ToGameServer()->SendPetInfoRequest(PetType::DarkHorse, StorageType::Inventory, iIndex);
    }

    if (pTempItem->Type == ITEM_DARK_RAVEN_ITEM)
    {
        CreatePetDarkSpirit(Hero);
        SocketClient->ToGameServer()->SendPetInfoRequest(PetType::DarkRaven, StorageType::Inventory, iIndex);
    }

    pTempItem->lineal_pos = iIndex;
    pTempItem->ex_src_type = ITEM_EX_SRC_EQUIPMENT;
    memcpy(pTargetItemSlot, pTempItem, sizeof(ITEM));
    g_pNewItemMng->DeleteItem(pTempItem);

    CreateEquippingEffect(pTargetItemSlot);

    return true;
}

void CMyInventory::UnequipItem(int iIndex)
{
    if (iIndex >= 0 && iIndex < MAX_EQUIPMENT_INDEX && g_pNewItemMng && CharacterMachine)
    {
        ITEM* pEquippedItem = &CharacterMachine->Equipment[iIndex];

        if (pEquippedItem && pEquippedItem->Type != -1)
        {
            if (pEquippedItem->Type == ITEM_DARK_HORSE_ITEM)
            {
                Hero->InitPetInfo(PET_TYPE_DARK_HORSE);
            }
            else if (pEquippedItem->Type == ITEM_DARK_RAVEN_ITEM)
            {
                DeletePet(Hero);
                Hero->InitPetInfo(PET_TYPE_DARK_SPIRIT);
            }

            if (pEquippedItem->Type != ITEM_DARK_RAVEN_ITEM)
                DeleteEquippingEffectBug(pEquippedItem);

            pEquippedItem->Type = -1;
            pEquippedItem->Level = 0;
            pEquippedItem->Number = -1;
            pEquippedItem->ExcellentFlags = 0;
            pEquippedItem->Durability = 0;
            pEquippedItem->AncientDiscriminator = 0;
            pEquippedItem->AncientBonusOption = 0;
            pEquippedItem->SocketCount = 0;
            for (int i = 0; i < MAX_SOCKETS; ++i)
            {
                pEquippedItem->SocketSeedID[i] = SOCKET_EMPTY;
                pEquippedItem->SocketSphereLv[i] = 0;
            }
            pEquippedItem->SocketSeedSetOption = 0;
            DeleteEquippingEffect();
        }
    }
}

void CMyInventory::UnequipAllItems()
{
    if (CharacterMachine)
    {
        for (int i = 0; i < MAX_EQUIPMENT_INDEX; i++)
        {
            UnequipItem(i);
        }
    }
}

bool CMyInventory::IsEquipable(int iIndex, ITEM* pItem) const
{
    if (pItem == nullptr)
        return false;

    const ITEM_ATTRIBUTE* pItemAttr = &ItemAttribute[pItem->Type];
    bool bEquipable = false;
    if (pItemAttr->RequireClass[gCharacterManager.GetBaseClass(Hero->Class)])
        bEquipable = true;

    else if (gCharacterManager.GetBaseClass(Hero->Class) == CLASS_DARK && pItemAttr->RequireClass[CLASS_WIZARD]
        && pItemAttr->RequireClass[CLASS_KNIGHT])
        bEquipable = true;

    const BYTE byFirstClass = gCharacterManager.GetBaseClass(Hero->Class);
    const BYTE byStepClass = gCharacterManager.GetStepClass(Hero->Class);
    if (pItemAttr->RequireClass[byFirstClass] > byStepClass)
    {
        return false;
    }

    if (bEquipable == false)
        return false;

    bEquipable = false;
    if (pItemAttr->m_byItemSlot == iIndex)
        bEquipable = true;

    else if (pItemAttr->m_byItemSlot == EQUIPMENT_WEAPON_RIGHT && iIndex == EQUIPMENT_WEAPON_LEFT)
    {
        if (gCharacterManager.GetBaseClass(Hero->Class) == CLASS_KNIGHT || gCharacterManager.GetBaseClass(Hero->Class) == CLASS_DARK
            || gCharacterManager.GetBaseClass(Hero->Class) == CLASS_RAGEFIGHTER)
        {
            if (!pItemAttr->TwoHand)
                bEquipable = true;
#ifdef PBG_FIX_EQUIP_TWOHANDSWORD
            else
            {
                bEquipable = false;
                return false;
            }
#endif //PBG_FIX_EQUIP_TWOHANDSWORD
        }
        else if (gCharacterManager.GetBaseClass(Hero->Class) == CLASS_SUMMONER &&
                 !GameLogic::Items::IsStaffOrBookType(pItem->Type))
            bEquipable = true;
    }
    else if (pItemAttr->m_byItemSlot == EQUIPMENT_RING_RIGHT && iIndex == EQUIPMENT_RING_LEFT)
        bEquipable = true;

    if (gCharacterManager.GetBaseClass(Hero->Class) == CLASS_ELF)
    {
        const ITEM* l = &CharacterMachine->Equipment[EQUIPMENT_WEAPON_LEFT];
        // With a bow in the left hand only arrows go in the right. As before, a crossbow or arrows
        // there count too, though only the server could put them in an elf's left hand.
        if (iIndex == EQUIPMENT_WEAPON_RIGHT && l->Type != ITEM_BOLT && GameLogic::Items::IsBowCrossbowOrAmmunition(l))
        {
            if (pItem->Type != ITEM_ARROWS)
                bEquipable = false;
        }
    }

    if (gCharacterManager.GetBaseClass(Hero->Class) == CLASS_RAGEFIGHTER)
    {
        if (iIndex == EQUIPMENT_GLOVES)
            bEquipable = false;
        else if (pItemAttr->m_byItemSlot == EQUIPMENT_WEAPON_RIGHT)
            bEquipable = g_CMonkSystem.RageEquipmentWeapon(iIndex, pItem->Type);
    }

    if (bEquipable == false)
        return false;

    const WORD wStrength = CharacterAttribute->Strength + CharacterAttribute->AddStrength;
    const WORD wDexterity = CharacterAttribute->Dexterity + CharacterAttribute->AddDexterity;
    const WORD wEnergy = CharacterAttribute->Energy + CharacterAttribute->AddEnergy;
    const WORD wVitality = CharacterAttribute->Vitality + CharacterAttribute->AddVitality;
    const WORD wCharisma = CharacterAttribute->Charisma + CharacterAttribute->AddCharisma;
    const WORD wLevel = CharacterAttribute->Level;

    const int iItemLevel = pItem->Level;

    int iDecNeedStrength = 0, iDecNeedDex = 0;

    extern JewelHarmonyInfo* g_pUIJewelHarmonyinfo;
    if (IsHarmonyOptionActive(iItemLevel, pItem->Jewel_Of_Harmony_OptionLevel))
    {
        StrengthenCapability SC;
        g_pUIJewelHarmonyinfo->GetStrengthenCapability(&SC, pItem, 0);

        if (SC.SI_isNB)
        {
            iDecNeedStrength = SC.SI_NB.SI_force;
            iDecNeedDex = SC.SI_NB.SI_activity;
        }
    }
    if (pItem->SocketCount > 0)
    {
        for (int i = 0; i < pItem->SocketCount; ++i)
        {
            if (pItem->SocketSeedID[i] == 38)
            {
                const int iReqStrengthDown = g_SocketItemMgr.GetSocketOptionValue(pItem, i);
                iDecNeedStrength += iReqStrengthDown;
            }
            else if (pItem->SocketSeedID[i] == 39)
            {
                const int iReqDexterityDown = g_SocketItemMgr.GetSocketOptionValue(pItem, i);
                iDecNeedDex += iReqDexterityDown;
            }
        }
    }

    if (pItem->RequireStrength - iDecNeedStrength > wStrength)
        return false;
    if (pItem->RequireDexterity - iDecNeedDex > wDexterity)
        return false;
    if (pItem->RequireEnergy > wEnergy)
        return false;
    if (pItem->RequireVitality > wVitality)
        return false;
    if (pItem->RequireCharisma > wCharisma)
        return false;
    if (pItem->RequireLevel > wLevel)
        return false;

    if (pItem->Type == ITEM_DARK_RAVEN_ITEM)
    {
        const auto pPetInfo = GetPetInfo(pItem);
        if (pPetInfo->m_dwPetType == PET_TYPE_NONE)
        {
            return false;
        }

        const auto requiredCharisma = (185 + (pPetInfo->m_wLevel * 15));
        if (requiredCharisma > wCharisma)
        {
            return false;
        }
    }

    if (gMapManager.WorldActive == WD_7ATLANSE && (pItem->Type >= ITEM_HORN_OF_UNIRIA && pItem->Type <= ITEM_HORN_OF_DINORANT))
    {
        return false;
    }
    if (pItem->Type == ITEM_HORN_OF_UNIRIA && gMapManager.WorldActive == WD_10HEAVEN)
    {
        return false;
    }
    if (pItem->Type == ITEM_HORN_OF_UNIRIA && g_Direction.m_CKanturu.IsMayaScene())
    {
        return false;
    }
    if (gMapManager.InChaosCastle() || (Get_State_Only_Elf()
        && g_isCharacterBuff((&Hero->Object), eBuff_CrywolfHeroContracted)))
    {
        if (GameLogic::Items::IsRideableMount(pItem) || GameLogic::Items::IsDarkLordPet(pItem))
            return false;
    }
    else if (GameLogic::Items::IsRideableMount(pItem)
        && Hero->Object.CurrentAction >= PLAYER_SIT1 && Hero->Object.CurrentAction <= PLAYER_SIT_FEMALE2)
    {
        return false;
    }

    return bEquipable;
}

bool CMyInventory::InsertItem(int iIndex, std::span<const BYTE> pbyItemPacket) const
{
    if (m_pNewInventoryCtrl)
    {
        return m_pNewInventoryCtrl->AddItem(iIndex, pbyItemPacket);
    }

    return false;
}

void CMyInventory::DeleteItem(int iIndex) const
{
    if (m_pNewInventoryCtrl)
    {
        if (m_pNewInventoryCtrl->RemoveItemAt(iIndex))
        {
            return;
        }

        CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
        if (pPickedItem)
        {
            if (pPickedItem->GetOwnerInventory() == m_pNewInventoryCtrl)
            {
                if (pPickedItem->GetSourceLinealPos() == iIndex)
                {
                    CInventoryCtrl::DeletePickedItem();
                }
            }
        }
    }
}

void CMyInventory::DeleteAllItems() const
{
    if (m_pNewInventoryCtrl)
        m_pNewInventoryCtrl->RemoveAllItems();
}

// The paperdoll's slots and their items' boxes where the theme draws them, in window pixels.
void CMyInventory::SyncNativeLayout()
{
    static_assert(std::size(SlotAnchors) == SlotAnchorCount);
    Rml::ElementDocument* document = m_RmlView.Document();
    for (int i = 0; i < SlotAnchorCount; ++i)
    {
        const SlotAnchor& anchor = SlotAnchors[i];
        auto& slot = m_EquipmentSlots[anchor.slot];
        Rml::Element* box = m_SlotBoxes[i].Find(document, anchor.id);
        Rml::Vector2f offset;
        Rml::Vector2f size;
        ShownBox(box, offset, size);
        slot.x = offset.x;
        slot.y = offset.y;
        slot.width = size.x;
        slot.height = size.y;

        // A slot the theme hides (the phone view's bag-only inventory) takes no click and draws no item.
        ShownBox(m_SlotItemBoxes[i].Find(document, anchor.itemId), offset, size);
        slot.itemX = offset.x;
        slot.itemY = offset.y;
        slot.itemWidth = size.x;
        slot.itemHeight = size.y;
    }

    if (m_pNewInventoryCtrl)
    {
        if (m_BagPage == 1)
            m_pNewInventoryCtrl->FollowGridPx(document, "item_grid");
        else
            m_pNewInventoryCtrl->ParkOffScreen();
    }
    // Page 2's two 8x4 grids fill the bag's 8x8 grid, the second from its fifth row.
    if (CInventoryCtrl* first = BagGrid(0); first != nullptr && first != m_pNewInventoryCtrl)
        first->FollowGridPx(document, "item_grid", 0);
    if (CInventoryCtrl* second = BagGrid(1))
        second->FollowGridPx(document, "item_grid", ROW_INVENTORY_EXT);
}

CInventoryCtrl* CMyInventory::BagGrid(int i) const
{
    if (m_BagPage == 1)
        return i == 0 ? m_pNewInventoryCtrl : nullptr;
    if (IsBagPageLocked() || g_pMyInventoryExt == nullptr || i < 0 || i > 1)
        return nullptr;
    return g_pMyInventoryExt->GetExtension(i);
}

CInventoryCtrl* CMyInventory::PointedBagGrid() const
{
    for (int i = 0; i < 2; i++)
    {
        if (CInventoryCtrl* grid = BagGrid(i); grid != nullptr && grid->ContainsPointer())
            return grid;
    }
    return BagGrid(0);
}

bool CMyInventory::IsBagPageLocked() const
{
    return m_BagPage > UI::Inventory::Bag().OwnedPages();
}

void CMyInventory::SetBagPage(int page)
{
    const int maxPages = UI::Inventory::Bag().MaxPages();
    if (page < 1 || page > maxPages || page == m_BagPage)
        return;

    PlayBuffer(SOUND_CLICK01);
    m_BagPage = page;
    SyncBagPageGrids();
}

void CMyInventory::SyncBagPageGrids()
{
    if (g_pMyInventoryExt == nullptr)
        return;

    // Page 2's grids draw and take clicks only while this window has them; given back, they leave the screen
    // (the extension window, hidden, never lays them out).
    const bool lent = m_BagPage == 2 && !IsBagPageLocked();
    for (int i = 0; i < 2; i++)
    {
        CInventoryCtrl* grid = g_pMyInventoryExt->GetExtension(i);
        if (grid == nullptr)
            continue;
        if (lent)
        {
            grid->SetOwner(this);
            grid->ShowInventory();
            grid->SetRepairMode(m_RepairMode == SEASON3B::REPAIR_MODE_ON);
        }
        else if (grid->GetOwner() == this)
        {
            grid->SetOwner(g_pMyInventoryExt);
            grid->ParkOffScreen();
            grid->SetRepairMode(false);
        }
    }
}

void CMyInventory::AskBagPageBuy()
{
    auto& bag = UI::Inventory::Bag();
    if (!IsBagPageLocked() || bag.IsBuying() || CInventoryCtrl::GetPickedItem() != nullptr
        || g_pGenericConfirmDialog == nullptr)
        return;

    PlayBuffer(SOUND_CLICK01);
    wchar_t price[64] = {};
    ConvertGold(static_cast<double>(bag.Price()), price);
    wchar_t question[256] = {};
    mu_swprintf(question, I18N::Game::BagPageBuyQuestion, price);

    GenericDialogConfig cfg;
    cfg.lines = {{question, true}, {I18N::Game::BagPageBuyFrom, false}};
    cfg.primaryLabel = I18N::Game::BagPageBuyConfirm;
    cfg.showCancel = true;
    cfg.cancelLabel = I18N::Game::Cancel;
    cfg.onPrimary = [] { UI::Inventory::Bag().Buy(); };
    g_pGenericConfirmDialog->Show(std::move(cfg));
}

void CMyInventory::SyncBesideNeighbour()
{
    Rml::ElementDocument* document = m_RmlView.Document();
    Rml::Element* panel = m_PanelElement.Find(document, "panel");
    const bool beside = UI::Placement::HasOpenNeighbour(PlacementSlotName);
    if (panel == nullptr || panel->IsClassSet(BesideClass) == beside)
        return;
    panel->SetClass(BesideClass, beside);
    // The panel's size may change with it: lay it out now, then let the workspace re-place it.
    document->UpdateDocument();
    UI::Placement::Invalidate();
}

bool CMyInventory::GetEquipmentSlotCenter(int slot, POINT& center) const
{
    if (slot < 0 || slot >= MAX_EQUIPMENT_INDEX)
        return false;

    const EQUIPMENT_ITEM& equipmentSlot = m_EquipmentSlots[slot];
    if (equipmentSlot.width <= 0.f || equipmentSlot.height <= 0.f)
        return false;
    center.x = static_cast<LONG>(equipmentSlot.x + equipmentSlot.width / 2.f);
    center.y = static_cast<LONG>(equipmentSlot.y + equipmentSlot.height / 2.f);
    return true;
}

SEASON3B::REPAIR_MODE CMyInventory::GetRepairMode() const
{
    return m_RepairMode;
}

void CMyInventory::SetRepairMode(bool bRepair)
{
    if (bRepair)
    {
        m_RepairMode = SEASON3B::REPAIR_MODE_ON;
        if (m_pNewInventoryCtrl)
        {
            m_pNewInventoryCtrl->SetRepairMode(true);
        }
    }
    else
    {
        m_RepairMode = SEASON3B::REPAIR_MODE_OFF;
        if (m_pNewInventoryCtrl)
        {
            m_pNewInventoryCtrl->SetRepairMode(false);
        }
    }
    // Page 2's grids take clicks while lent to this window; in repair mode a click there must repair, not lift.
    SyncBagPageGrids();
}

bool CMyInventory::UpdateMouseEvent()
{
    if (PutClickedItemOnHotKey())
        return false;
    if (PutClickedItemInChat())
        return false;
    for (int i = 0; i < 2; i++)
    {
        if (CInventoryCtrl* grid = BagGrid(i); grid != nullptr && !grid->UpdateMouseEvent())
            return false;
    }

    if (true == EquipmentWindowProcess())
        return false;
    if (true == InventoryProcess())
        return false;

    CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
    // A held item over the locked page 2 stays held: the click there is no drop on the ground.
    if (pPickedItem && IsBagPageLocked() && IsPointerOverPanel() && IsPress(VK_LBUTTON))
    {
        ResetMouseLButton();
        return false;
    }
    if (pPickedItem && IsPress(VK_LBUTTON)
        && !(g_pMainFrame != nullptr && g_pMainFrame->IsMouseOverHud()))
    {
        if (IsWindowTakingHeldItemOpen())
        {
            // Not a ground-drop -- one of these other windows is the real target, and dispatched
            // after us, so `true` (not `false`) lets CManager keep going instead of eating its drop.
            ResetMouseLButton();
            return true;
        }

        if (!MayDropPickedItem(pPickedItem))
        {
            ResetMouseLButton();
            return false;
        }
        RenderTerrain(true);
#ifdef _EDITOR
        {
            char dbg[256];
            sprintf_s(dbg, "[DROP] SelectFlag=%d SelectXF=%.1f SelectYF=%.1f "
                           "CollisionPos=(%.0f,%.0f,%.0f)",
                      (int)SelectFlag, SelectXF, SelectYF,
                      CollisionPosition[0], CollisionPosition[1], CollisionPosition[2]);
            g_MuEditorConsoleUI.LogEditor(dbg);
        }
#endif
        if (SelectFlag)
        {
            SendPickedItemDrop(pPickedItem, (int)(CollisionPosition[0] / TERRAIN_SCALE),
                               (int)(CollisionPosition[1] / TERRAIN_SCALE));
            MouseUpdateTime = 0;
            MouseUpdateTimeMax = 6;

            ResetMouseLButton();
            return false;
        }
    }

    if (WindowProcess())
        return false;

    return true;
}

bool CMyInventory::MayDropPickedItem(CPickedItem* pPickedItem) const
{
    ITEM* pItemObj = pPickedItem->GetItem();
    if (pItemObj && pItemObj->Jewel_Of_Harmony_Option != 0)
    {
        g_pSystemLogBox->AddText(I18N::Game::ReinforcedItemCanTBeDropped, TYPE_ERROR_MESSAGE);

        return false;
    }
    if (pItemObj && GameLogic::Items::IsHighValueItem(pItemObj) == true)
    {
        g_pSystemLogBox->AddText(I18N::Game::YouAreNotAllowedToDropThisExpensiveItem, TYPE_ERROR_MESSAGE);
        CInventoryCtrl::BackupPickedItem();

        return false;
    }
    if (pItemObj && GameLogic::Items::IsDropBan(pItemObj))
    {
        g_pSystemLogBox->AddText(I18N::Game::ThisItemCannotBeDropped, TYPE_ERROR_MESSAGE);
        CInventoryCtrl::BackupPickedItem();

        return false;
    }
    if (pItemObj && pItemObj->Type == ITEM_LOST_MAP && gMapManager.IsCursedTemple() == true)
    {
        return false;
    }
    return true;
}

void CMyInventory::SendPickedItemDrop(CPickedItem* pPickedItem, int tx, int ty) const
{
    const ITEM* pItemObj = pPickedItem->GetItem();
    const int iSourceIndex = pPickedItem->GetSourceLinealPos();
    if (pPickedItem->GetOwnerInventory() == m_pNewInventoryCtrl || g_pMyInventoryExt->GetOwnerOf(pPickedItem) != nullptr)
    {
        if (Hero->Dead == 0)
        {
            SocketClient->ToGameServer()->SendDropItemRequest(tx, ty, iSourceIndex);
            SendDropItem = iSourceIndex;
        }
    }
    else if (pItemObj && pItemObj->ex_src_type == ITEM_EX_SRC_EQUIPMENT)
    {
        SocketClient->ToGameServer()->SendDropItemRequest(tx, ty, iSourceIndex);
        SendDropItem = iSourceIndex;
    }
}

bool CMyInventory::DropHeldItemAtFeet()
{
    CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
    if (pPickedItem == nullptr || Hero == nullptr)
        return false;
    if (MayDropPickedItem(pPickedItem))
        SendPickedItemDrop(pPickedItem, Hero->PositionX, Hero->PositionY);
    return true;
}

// Ctrl + click on a potion puts it on the first quick slot (Q, W, E, R) that shows no item, as hovering
// it and pressing Ctrl+Q does on Q (2026-10-30, ghinzuro). The grid picks an item up when the button comes
// up, so this takes that release before the grid sees it.
bool CMyInventory::PutClickedItemOnHotKey()
{
    if (!IsVisible() || PointedBagGrid() == nullptr || !IsRepeat(VK_CONTROL) || !IsRelease(VK_LBUTTON)
        || CInventoryCtrl::GetPickedItem() != nullptr || m_RepairMode == SEASON3B::REPAIR_MODE_ON
        || PointedBagGrid()->IsLocked())
    {
        return false;
    }

    const ITEM* pItem = PointedBagGrid()->FindItemAtPointer();
    if (pItem == nullptr || !CanRegisterItemHotKey(pItem->Type))
    {
        return false;
    }

    bool bAlreadyThere = false;
    const int iHotKey = g_pMainFrame->PutItemOnFreeHotKey(pItem->Type, pItem->Level, bAlreadyThere);
    if (iHotKey == -1)
    {
        g_pSystemLogBox->AddText(I18N::Game::InventoryNoFreeQuickSlot, TYPE_ERROR_MESSAGE);
    }
    else if (bAlreadyThere)
    {
        wchar_t text[128];
        mu_swprintf_s(text, I18N::Game::InventoryAlreadyOnQuickSlot,
                      UI::KeyHint::KeyLabel(Core::Input::KeyBindings::PotionAction(iHotKey)).c_str());
        g_pSystemLogBox->AddText(text, TYPE_SYSTEM_MESSAGE);
    }
    else
    {
        SaveOptions(); // as Ctrl+Q does
        PlayBuffer(SOUND_CLICK01);
    }

    ResetMouseLButton();
    return true;
}

// MU Moldova, items in the chat (UI/Chat/ItemLinks.h): Shift + click on an item in the bag or on a worn one puts its
// name into the chat line. Taken on the release, before the grid or the slot picks the item up.
bool CMyInventory::PutClickedItemInChat()
{
    if (!IsVisible() || m_RepairMode == SEASON3B::REPAIR_MODE_ON || !UI::Chat::ItemLinks::IsLinkClick())
        return false;

    if (m_iPointedSlot == -1)
    {
        CInventoryCtrl* grid = PointedBagGrid();
        return grid != nullptr && UI::Chat::ItemLinks::GridItemToChat(UI::Chat::ItemLinkWire::InventoryStorage, *grid);
    }

    // The worn items' slots are the server's slots 0 to 11.
    const ITEM& worn = CharacterMachine->Equipment[m_iPointedSlot];
    if (worn.Type < 0 || !UI::Chat::ItemLinks::ToChat(UI::Chat::ItemLinkWire::InventoryStorage, m_iPointedSlot, worn))
        return false;
    m_iLeftPressSlot = -1;
    ResetMouseLButton();
    return true;
}

bool CMyInventory::IsPointerOverPanel() const
{
    // #panel takes no pointer events, so the grid's clicks stay native; its drawn box still holds
    // the pointer.
    Rml::ElementDocument* document = m_RmlView.Document();
    return UI::RmlBridge::IsPointerWithin(document != nullptr ? document->GetElementById("panel") : nullptr);
}

bool CMyInventory::UpdateKeyEvent()
{
    if (!g_pNewUISystem->IsVisible(INTERFACE_INVENTORY))
    {
        return true;
    }

    if (IsPress(VK_ESCAPE) == true)
    {
        if (g_pNPCShop->IsSellingItem() == false)
        {
            g_pNewUISystem->Hide(INTERFACE_INVENTORY);
            PlayBuffer(SOUND_CLICK01);
        }
        return false;
    }

    if (IsPress('L') == true)
    {
        if (m_bRepairEnableLevel == true && g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP) == false
            && g_pNewUISystem->IsVisible(INTERFACE_MIXINVENTORY) == false
            && g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_LUCKYITEMWND) == false
            )
        {
            ToggleRepairMode();

            return false;
        }
    }

    // A is a reserved letter (KeyBindings::IsAssignable); still, a key the player gave an action stays that action's.
    if (IsPress('A') == true && m_RepairMode == SEASON3B::REPAIR_MODE_ON
        && g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP) == false
        && Core::Input::KeyBindings::Runtime::Current().ActionOf('A') == Core::Input::KeyBindings::Action::None)
    {
        RequestFieldRepairAll();
        return false;
    }

    if (CanOpenMyShopInterface() == true && IsPress('S'))
    {
        if (m_bMyShopOpen)
        {
            if (m_MyShopMode == MYSHOP_MODE_OPEN)
            {
                ChangeMyShopButtonStateClose();
            }
            else if (m_MyShopMode == MYSHOP_MODE_CLOSE)
            {
                ChangeMyShopButtonStateOpen();
            }
            g_pNewUISystem->Toggle(INTERFACE_MYSHOP_INVENTORY);
            PlayBuffer(SOUND_CLICK01);
        }
        return false;
    }

    // K opens the jewel bank (2026-10-23, ghinzuro). It opened the expanded inventory, which no account here
    // has: the cash shop that sells it is off, and every account has the extended vault instead.
    if (IsPress('K'))
    {
        g_pNewUISystem->Toggle(INTERFACE_JEWEL_BANK);
        PlayBuffer(SOUND_CLICK01);

        return false;
    }

    if (!IsPointerOverPanel())
    {
        return true;
    }

    if (IsRepeat(VK_CONTROL))
    {
        // Ctrl + a potion slot's bound key (Q, W, E, R by default) puts the pointed item in that slot.
        int iHotKey = -1;
        for (int hotKey = HOTKEY_Q; hotKey < HOTKEY_COUNT; ++hotKey)
        {
            if (IsActionPress(Core::Input::KeyBindings::PotionAction(hotKey)))
            {
                iHotKey = hotKey;
                break;
            }
        }

        if (iHotKey != -1)
        {
            CInventoryCtrl* grid = PointedBagGrid();
            const ITEM* pItem = grid != nullptr ? grid->FindItemAtPointer() : nullptr;
            if (pItem == nullptr)
            {
                return false;
            }

            if (CanRegisterItemHotKey(pItem->Type) == true)
            {
                const int iItemLevel = pItem->Level;
                g_pMainFrame->SetItemHotKey(iHotKey, pItem->Type, iItemLevel);
                // Saved now: the game saves them on a map change or its own exit, never when a
                // browser tab closes.
                SaveOptions();
                return false;
            }
        }
    }

    return true;
}

bool CMyInventory::Update()
{
    // The vault, a shop or the chaos machine open the bag without OpenningProcess: ask for the pages here too.
    if (g_pNewUISystem->IsVisible(INTERFACE_INVENTORY))
        UI::Inventory::Bag().RequestInfoOnce();
    // A purchase opens page 2 at once: its grids come to this window on the next frame.
    SyncBagPageGrids();
    // The bag's own grid also on page 2, where it lies off the screen: it lets go of its pointed item.
    if (m_pNewInventoryCtrl && false == m_pNewInventoryCtrl->Update())
    {
        return false;
    }
    for (int i = 0; i < 2; i++)
    {
        if (CInventoryCtrl* grid = BagGrid(i); grid != nullptr && grid != m_pNewInventoryCtrl && !grid->Update())
            return false;
    }

    if (IsVisible())
    {
        m_iPointedSlot = -1;
        // No slot is pointed under a window that holds the pointer on top of the inventory
        // (UpdateMouseEvent() ran just before) -- the help on a phone's screen: the worn item's
        // tooltip showed through it.
        Rml::ElementDocument* document = g_pNewUIMng->IsPointerOnOtherWindow(this) ? nullptr : m_RmlView.Document();
        for (int i = 0; i < SlotAnchorCount; ++i)
        {
            if (document != nullptr &&
                UI::RmlBridge::IsPointerWithin(m_SlotItemBoxes[i].Find(document, SlotAnchors[i].itemId)))
            {
                m_iPointedSlot = SlotAnchors[i].slot;
                break;
            }
        }

        if (m_iPointedSlot == -1)
        {
            UI::Tooltip::HideLegacyTextList();
        }
    }

    SyncRmlModel();
    return true;
}

void CMyInventory::SyncRmlModel()
{
#ifdef __EMSCRIPTEN__
    const Core::FirstOpenTiming::SyncScope firstOpenTiming("Inventory", IsVisible());
#endif
    m_CombatPowerWatch.Update(IsVisible());
    m_ItemTarget.Sync(m_RmlView.Document(), "item_view", IsVisible());
    if (!m_RmlView.Document()) return;
    UI::RmlBridge::SyncDocumentVisibility(m_RmlView.Document(), IsVisible());
    if (!IsVisible())
    {
        UI::RmlBridge::Tooltip::Hide(this);
        return;
    }

    UI::RmlBridge::SyncNativeTextSize(m_RmlView.Binder());
    SyncBesideNeighbour();
    SyncNativeLayout();
    SyncSlotStates();

    auto syncBool = [this](bool MyInventoryRmlModel::* field, const char* boundName, bool value)
    {
        if (m_RmlView.GetModel().*field != value) { m_RmlView.GetModel().*field = value; m_RmlView.MarkDirty(boundName); }
    };
    auto syncInt = [this](int MyInventoryRmlModel::* field, const char* boundName, int value)
    {
        if (m_RmlView.GetModel().*field != value) { m_RmlView.GetModel().*field = value; m_RmlView.MarkDirty(boundName); }
    };
    auto& bag = UI::Inventory::Bag();
    const bool pages = bag.HasInfo() && bag.MaxPages() > 1;
    if (!pages && m_BagPage != 1)
    {
        m_BagPage = 1;
        SyncBagPageGrids();
    }
    const bool holding = CInventoryCtrl::GetPickedItem() != nullptr;
    syncBool(&MyInventoryRmlModel::pagesVisible, "pages_visible", pages);
    syncInt(&MyInventoryRmlModel::bagPage, "bag_page", m_BagPage);
    syncBool(&MyInventoryRmlModel::bagPage2Locked, "bag_page2_locked", bag.OwnedPages() < 2);
    const bool locked = pages && IsBagPageLocked();
    syncBool(&MyInventoryRmlModel::bagLocked, "bag_locked", locked);
    syncBool(&MyInventoryRmlModel::bagBuying, "bag_buying", bag.IsBuying() || holding);

    syncBool(&MyInventoryRmlModel::bagSortBusy, "bag_sort_busy",
             UI::Inventory::Sort().IsBlocked(UI::Inventory::InventorySort::Target::Bag));
    syncBool(&MyInventoryRmlModel::junkMarkShown, "junk_mark_shown", UI::Mobile::ShowsControls());

    SyncTexts(locked);
    SyncCombatPower();

    // One flag now covers both visibility and interactivity via RmlUi's data-class-hidden.
    const bool otherWindowOpen = g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP)
        || g_pNewUISystem->IsVisible(INTERFACE_TRADE)
        || g_pNewUISystem->IsVisible(INTERFACE_DEVILSQUARE)
        || g_pNewUISystem->IsVisible(INTERFACE_BLOODCASTLE)
        || g_pNewUISystem->IsVisible(INTERFACE_MIXINVENTORY)
        || g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_LUCKYITEMWND)
        || g_pNewUISystem->IsVisible(INTERFACE_STORAGE);

    syncBool(&MyInventoryRmlModel::repairVisible, "repair_visible", m_bRepairEnableLevel && !otherWindowOpen);
    const bool repairAllVisible = m_bRepairEnableLevel && !otherWindowOpen && m_RepairMode == SEASON3B::REPAIR_MODE_ON;
    syncBool(&MyInventoryRmlModel::repairAllVisible, "repair_all_visible", repairAllVisible);
    // The legacy theme's hammer is the toggle's: a "xN" mark of the worn items to repair tells the two apart.
    syncInt(&MyInventoryRmlModel::repairAllCount, "repair_all_count",
        repairAllVisible
            ? GameLogic::Items::FieldRepair::PlanRepairAll(std::numeric_limits<std::int64_t>::max()).count
            : 0);

    syncBool(&MyInventoryRmlModel::myShopVisible, "myshop_visible", m_bMyShopOpen && !otherWindowOpen);
    syncBool(&MyInventoryRmlModel::myShopModeOpen, "myshop_mode_open", m_MyShopMode == MYSHOP_MODE_OPEN);
    syncBool(&MyInventoryRmlModel::myShopLocked, "myshop_locked", m_bMyShopLocked);

    syncBool(&MyInventoryRmlModel::setOptionActive, "set_option_active", g_csItemOption.IsAncientSetEquipped());

    // The set option's tooltip while its label is hovered (the Combat Power's is a plain hint, data-hint).
    // BuildSetOptionTooltipModel() reuses the same content resolution as the old native-drawing code,
    // minus the drawing; the destination is now UI::RmlBridge::Tooltip's own shared document, not
    // a per-window RML block, consolidated onto it the same way the item/skill tooltips were.
    auto& model = m_RmlView.GetModel();
    bool tooltipBuilt = false;
    UI::Inventory::Tooltip::Model tooltipModel;
    if (model.setOptionHovered)
        tooltipBuilt = g_csItemOption.BuildSetOptionTooltipModel(tooltipModel);

    if (tooltipBuilt)
    {
        UI::RmlBridge::Tooltip::Config config;
        config.lines.reserve(static_cast<size_t>(tooltipModel.count));
        for (int i = 0; i < tooltipModel.count; ++i)
        {
            const UI::Inventory::Tooltip::Line& src = tooltipModel.lines[i];
            UI::RmlBridge::Tooltip::Line line;
            // BuildSetOptionTooltipModel() reuses the old native
            // TextList convention of sniffing a leading '\n' (half-height spacer) or a lone ' '
            // (full-height spacer) rather than an explicit field -- the same detection as the
            // shared legacy TextList tooltip conversion. A raw newline inside a
            // `white-space: nowrap` .tt-line broke RmlUi's own text layout for the whole
            // panel badly enough that nothing in it rendered.
            if (src.text[0] == L'\n')
            {
                line.kind = UI::RmlBridge::Tooltip::Line::Kind::HalfSpacer;
                config.lines.push_back(std::move(line));
                continue;
            }
            if (src.text[0] == L' ' && src.text[1] == L'\0')
            {
                line.kind = UI::RmlBridge::Tooltip::Line::Kind::FullSpacer;
                config.lines.push_back(std::move(line));
                continue;
            }
            line.text = StringUtils::WideToNarrow(src.text);
            line.bold = src.isBold;
            switch (src.color)
            {
            case UI::Inventory::Tooltip::LineColor::Blue: line.color = UI::RmlBridge::Tooltip::LineColor::Blue; break;
            case UI::Inventory::Tooltip::LineColor::Yellow: line.color = UI::RmlBridge::Tooltip::LineColor::Yellow; break;
            case UI::Inventory::Tooltip::LineColor::Green: line.color = UI::RmlBridge::Tooltip::LineColor::Green; break;
            case UI::Inventory::Tooltip::LineColor::Purple: line.color = UI::RmlBridge::Tooltip::LineColor::Purple; break;
            case UI::Inventory::Tooltip::LineColor::White: default: line.color = UI::RmlBridge::Tooltip::LineColor::White; break;
            }
            config.lines.push_back(std::move(line));
        }
        // The theme's #option_tooltip_anchor: the box's horizontal centre and top edge.
        Rml::Element* tooltipAnchor = m_RmlView.Document()->GetElementById("option_tooltip_anchor");
        Rml::Vector2f anchorPoint;
        if (tooltipAnchor != nullptr && UI::RmlBridge::DrawnTopLeft(*tooltipAnchor, anchorPoint))
        {
            config.anchorX = anchorPoint.x;
            config.anchorY = anchorPoint.y;
        }
        config.centerHorizontally = true;
        config.textAlign = UI::RmlBridge::Tooltip::Config::TextAlign::Center;
        config.fixedWidth = kSetOptionTooltipWidth;
        UI::RmlBridge::Tooltip::Show(config, this);
    }
    else
    {
        UI::RmlBridge::Tooltip::Hide(this);
    }
}

namespace
{
// "Close (I, V)" with the keys the player bound to the inventory; built again only when the locale or a binding
// changes (the texts sync every frame).
const wchar_t* CloseTooltip()
{
    static std::wstring text;
    static const wchar_t* builtFrom = nullptr;
    static unsigned builtRevision = 0;
    const unsigned revision = Core::Input::KeyBindings::Runtime::Revision();
    if (builtFrom != I18N::Game::CloseIV || builtRevision != revision || text.empty())
    {
        using KeyAction = Core::Input::KeyBindings::Action;
        text = UI::KeyHint::WithKey(I18N::Game::CloseIV, KeyAction::Inventory, KeyAction::InventoryAlt);
        builtFrom = I18N::Game::CloseIV;
        builtRevision = revision;
    }
    return text.c_str();
}
} // namespace

void CMyInventory::SyncTexts(bool bagLocked)
{
    const auto& bag = UI::Inventory::Bag();
    const TextInputs inputs{I18N::LocaleIndex(I18N::GetCurrentLocale()), CharacterMachine->Gold, bagLocked,
                            bag.Price(), bag.IsBuying(), static_cast<int>(m_MyShopMode)};
    if (m_SyncedTextInputs == inputs)
        return;
    m_SyncedTextInputs = inputs;

    auto syncText = [this](Rml::String MyInventoryRmlModel::* field, const char* boundName, const Rml::String& value)
    {
        if (m_RmlView.GetModel().*field != value) { m_RmlView.GetModel().*field = value; m_RmlView.MarkDirty(boundName); }
    };
    auto syncWide = [&](Rml::String MyInventoryRmlModel::* field, const char* boundName, const wchar_t* text)
    {
        syncText(field, boundName, StringUtils::WideToNarrow(text));
    };

    syncWide(&MyInventoryRmlModel::title, "title", I18N::Game::Inventory);
    if (bagLocked)
    {
        syncWide(&MyInventoryRmlModel::bagLockedText, "bag_locked_text", I18N::Game::BagPageLocked);
        syncWide(&MyInventoryRmlModel::bagCellsText, "bag_cells_text", I18N::Game::BagPageCells);
        wchar_t price[64] = {};
        ConvertGold(static_cast<double>(inputs.bagPrice), price);
        wchar_t priceBuf[128] = {};
        mu_swprintf(priceBuf, I18N::Game::BagPageBuy, price);
        syncWide(&MyInventoryRmlModel::bagPriceText, "bag_price_text", priceBuf);
        syncWide(&MyInventoryRmlModel::bagBuyLabel, "bag_buy_label",
                 inputs.bagBuying ? I18N::Game::BagPageBuying : I18N::Game::BagPageBuyConfirm);
    }
    syncWide(&MyInventoryRmlModel::bagSortTooltip, "bag_sort_tooltip", I18N::Game::InventorySortHint);
    syncWide(&MyInventoryRmlModel::junkMarkTooltip, "junk_mark_tooltip", I18N::Game::JunkMarkPlainGear);

    wchar_t goldBuf[256] = { 0, };
    ConvertGold(inputs.zen, goldBuf);
    syncWide(&MyInventoryRmlModel::goldText, "gold_text", goldBuf);
    syncWide(&MyInventoryRmlModel::zenCaption, "zen_caption", I18N::Game::Zen);
    syncText(&MyInventoryRmlModel::goldTier, "gold_tier",
             UI::RmlBridge::GoldTierKey(GameLogic::Items::ClassifyGoldAmount(inputs.zen)));

    syncWide(&MyInventoryRmlModel::repairTooltip, "repair_tooltip", I18N::Game::RepairL);
    syncWide(&MyInventoryRmlModel::repairAllTooltip, "repair_all_tooltip", I18N::Game::RepairAllA);
    syncWide(&MyInventoryRmlModel::myShopTooltip, "myshop_tooltip",
        m_MyShopMode == MYSHOP_MODE_OPEN ? I18N::Game::OpenPersonalStoreS : I18N::Game::ClosePersonalStoreS);
    syncWide(&MyInventoryRmlModel::exitTooltip, "exit_tooltip", CloseTooltip());
    syncWide(&MyInventoryRmlModel::jewelBankTooltip, "jewel_bank_tooltip", I18N::Game::JewelBankButtonK);

    wchar_t setOptionLabelBuf[128];
    mu_swprintf(setOptionLabelBuf, L"[%ls]", I18N::Game::SetOption);
    syncWide(&MyInventoryRmlModel::setOptionLabel, "set_option_label", setOptionLabelBuf);
}

void CMyInventory::SyncCombatPower()
{
    const CombatPowerInputs inputs{I18N::LocaleIndex(I18N::GetCurrentLocale()),
                                   GameLogic::AdvancedStats::KnownHeroCombatPower()};
    if (m_SyncedCombatPower == inputs)
        return;
    m_SyncedCombatPower = inputs;

    auto& model = m_RmlView.GetModel();
    const bool known = inputs.value.has_value();
    if (model.combatPowerKnown != known)
    {
        model.combatPowerKnown = known;
        m_RmlView.MarkDirty("combat_power_known");
    }
    if (!known)
        return;

    const std::wstring digits = GameLogic::AdvancedStats::FormatCombatPower(*inputs.value);
    wchar_t text[128] = {};
    mu_swprintf(text, I18N::Game::InventoryCombatPower, digits.c_str());
    model.combatPowerLabel = StringUtils::WideToNarrow(text);
    m_RmlView.MarkDirty("combat_power_label");
    mu_swprintf(text, I18N::Game::AdvStatsCombatPower, digits.c_str());
    model.combatPowerHint = StringUtils::WideToNarrow(text);
    m_RmlView.MarkDirty("combat_power_hint");
}

// The document draws everything: the grid's Render() computes its cells and shows its tooltip,
// and a pointed slot shows its item's.
bool CMyInventory::Render()
{
    for (int i = 0; i < 2; i++)
    {
        if (CInventoryCtrl* grid = BagGrid(i))
            grid->Render();
    }
    if (m_iPointedSlot != -1)
        RenderItemToolTip(m_iPointedSlot);
    return true;
}

// Into #item_view (m_ItemTarget), in window pixels: the equipped items, then the grid's.
void CMyInventory::Render3D()
{
    for (int i = 0; i < 2; i++)
    {
        if (CInventoryCtrl* grid = BagGrid(i); grid != nullptr && grid->IsVisible())
            grid->Render3D();
    }
    Rml::Element* panel = m_RmlView.Document() != nullptr ? m_RmlView.Document()->GetElementById("panel") : nullptr;
    const float scale = panel != nullptr ? UI::RmlBridge::DrawnScale(*panel) : 1.f;
    for (int i = 0; i < MAX_EQUIPMENT_INDEX; i++)
    {
        const ITEM* pEquippedItem = &CharacterMachine->Equipment[i];
        if (pEquippedItem->Type >= 0 && m_EquipmentSlots[i].itemWidth > 0.f)
        {
            float y = 0.f;
            if (i == EQUIPMENT_ARMOR)
            {
                y = m_EquipmentSlots[i].itemY - 10.f * scale;
            }
            else
            {
                y = m_EquipmentSlots[i].itemY;
            }

            RenderItem3D(
                m_EquipmentSlots[i].itemX,
                y,
                m_EquipmentSlots[i].itemWidth,
                m_EquipmentSlots[i].itemHeight,
                pEquippedItem->Type,
                pEquippedItem->Level,
                pEquippedItem->ExcellentFlags,
                pEquippedItem->AncientDiscriminator,
                false);
        }
    }
}

bool CMyInventory::IsVisible() const
{
    return CObject::IsVisible();
}

void CMyInventory::OpenningProcess()
{
    SetRepairMode(false);
    UI::Inventory::Bag().RequestInfoOnce();

    m_MyShopMode = MYSHOP_MODE_OPEN;
    ChangeMyShopButtonStateOpen();

    const WORD wLevel = CharacterAttribute->Level;

    if (wLevel >= 50)
    {
        m_bRepairEnableLevel = true;
    }
    else
    {
        m_bRepairEnableLevel = false;
    }

    // No personal store: the auction at Raul the Auctioneer replaces it (2026-10-28). Off, the inventory hides the
    // store's button and S does nothing.
    m_bMyShopOpen = false;

    if (g_QuestMng.IsIndexInCurQuestIndexList(0x1000F))
    {
        if (g_QuestMng.IsEPRequestRewardState(0x1000F))
        {
            SocketClient->ToGameServer()->SendQuestClientActionRequest(1, 0x0F);
            g_QuestMng.SetEPRequestRewardState(0x1000F, false);
        }
    }
}

void CMyInventory::ClosingProcess()
{
    // Update() points a slot only while the window shows: the last one would stay pointed.
    m_iPointedSlot = -1;
    m_iLeftPressSlot = -1;
    m_pNewInventoryCtrl->BackupPickedItem();
    RepairEnable = 0;
    SetRepairMode(false);
}

float CMyInventory::GetLayerDepth()
{
    return 4.2f;
}

CInventoryCtrl* CMyInventory::GetInventoryCtrl() const
{
    return m_pNewInventoryCtrl;
}

CInventoryCtrl* CMyInventory::OwnedBagGrid(int i) const
{
    if (i == 0)
        return m_pNewInventoryCtrl;
    if (i < 1 || i >= OwnedBagGridCount || UI::Inventory::Bag().OwnedPages() < 2 || g_pMyInventoryExt == nullptr)
        return nullptr;
    return g_pMyInventoryExt->GetExtension(i - 1);
}

int CMyInventory::FreeCellCount() const
{
    int cells = 0;
    for (int g = 0; g < OwnedBagGridCount; ++g)
    {
        if (CInventoryCtrl* grid = OwnedBagGrid(g))
            cells += grid->GetEmptySlotCount();
    }
    return cells;
}

// The lookups below search every owned bag page: page 2's grids carry their own slot offsets (76 and up).
ITEM* CMyInventory::FindItem(int iLinealPos) const
{
    for (int g = 0; g < OwnedBagGridCount; ++g)
    {
        if (CInventoryCtrl* grid = OwnedBagGrid(g))
        {
            if (ITEM* item = grid->FindItem(iLinealPos))
                return item;
        }
    }
    return nullptr;
}

ITEM* CMyInventory::FindItemByKey(DWORD dwKey) const
{
    for (int g = 0; g < OwnedBagGridCount; ++g)
    {
        if (CInventoryCtrl* grid = OwnedBagGrid(g))
        {
            if (ITEM* item = grid->FindItemByKey(dwKey))
                return item;
        }
    }
    return nullptr;
}

int CMyInventory::FindItemIndex(short int siType, int iLevel) const
{
    for (int g = 0; g < OwnedBagGridCount; ++g)
    {
        if (CInventoryCtrl* grid = OwnedBagGrid(g))
        {
            const int index = grid->FindItemIndex(siType, iLevel);
            if (index != -1)
                return index;
        }
    }
    return -1;
}

int CMyInventory::FindItemReverseIndex(short sType, int iLevel) const
{
    // From the last page back, as the grid itself searches from its last cell.
    for (int g = OwnedBagGridCount - 1; g >= 0; --g)
    {
        if (CInventoryCtrl* grid = OwnedBagGrid(g))
        {
            const int index = grid->FindItemReverseIndex(sType, iLevel);
            if (index != -1)
                return index;
        }
    }
    return -1;
}

int CMyInventory::FindEmptySlot(IN int cx, IN int cy) const
{
    if (m_pNewInventoryCtrl)
        return m_pNewInventoryCtrl->FindEmptySlot(cx, cy);
    return -1;
}

int CMyInventory::FindEmptySlot(ITEM* pItem) const
{
    if (pItem == nullptr)
    {
        return -1;
    }

    const ITEM_ATTRIBUTE* pItemAttr = &ItemAttribute[pItem->Type];
    if (m_pNewInventoryCtrl)
    {
        return m_pNewInventoryCtrl->FindEmptySlot(pItemAttr->Width, pItemAttr->Height);
    }

    return -1;
}

int CMyInventory::FindEmptySlotIncludingExtensions(IN int cx, IN int cy) const
{
    const int baseInventorySlot = FindEmptySlot(cx, cy);
    if (baseInventorySlot != -1)
    {
        return baseInventorySlot;
    }

    if (g_pMyInventoryExt != nullptr)
    {
        return g_pMyInventoryExt->FindEmptySlot(cx, cy);
    }

    return -1;
}

int CMyInventory::FindEmptySlotIncludingExtensions(ITEM* pItem) const
{
    if (pItem == nullptr)
    {
        return -1;
    }

    const ITEM_ATTRIBUTE* pItemAttr = &ItemAttribute[pItem->Type];
    return FindEmptySlotIncludingExtensions(pItemAttr->Width, pItemAttr->Height);
}

namespace
{
    // The stack size the server gives a stackable drop (its ItemDefinition.Durability), 0 for an item that
    // doesn't stack on pickup. Only the stackables that drop from monsters; an unknown one counts as not
    // stacking, so the helper at worst skips a drop it could have taken. Arrows and bolts are worn items
    // there and never stack.
    int PickupStackLimit(int type)
    {
        if (type >= ITEM_POTION && type <= ITEM_ANTIDOTE && type != ITEM_SIEGE_POTION)
        {
            return 255; // server/trim/season3.sql, part 6
        }
        if (GameLogic::Items::IsShieldPotionType(type) || GameLogic::Items::IsComplexPotionType(type))
        {
            return 255; // server/trim/merchants.sql
        }
        switch (type)
        {
        case ITEM_RENA:
            return 255; // server/trim/rena-stack.sql
        case ITEM_SYMBOL_OF_KUNDUN:
            return 5;
        case ITEM_SPLINTER_OF_ARMOR:
        case ITEM_BLESS_OF_GUARDIAN:
            return 20;
        case ITEM_CLAW_OF_BEAST:
            return 10;
        default:
            return 0;
        }
    }

    // OpenMU's CanCompletelyStackOn: the same item and level, and both stacks together fit one stack. A drop
    // that would only partly fit leaves its rest on the ground, which the helper would try again forever.
    bool StacksCompletelyOn(const ITEM* pDrop, const ITEM* pTarget)
    {
        if (pTarget == nullptr || pTarget->Type != pDrop->Type || pTarget->Level != pDrop->Level)
        {
            return false;
        }
        const int limit = PickupStackLimit(pDrop->Type);
        return limit > 1 && static_cast<int>(pDrop->Durability) + static_cast<int>(pTarget->Durability) <= limit;
    }
}

bool CMyInventory::HasRoomForDrop(ITEM* pDrop) const
{
    if (pDrop == nullptr || pDrop->Type == ITEM_ZEN || FindEmptySlotIncludingExtensions(pDrop) != -1)
    {
        return pDrop != nullptr;
    }

    for (int g = 0; g < OwnedBagGridCount; ++g)
    {
        CInventoryCtrl* grid = OwnedBagGrid(g);
        if (grid == nullptr)
        {
            continue;
        }
        const size_t count = grid->GetNumberOfItems();
        for (size_t i = 0; i < count; ++i)
        {
            if (StacksCompletelyOn(pDrop, grid->GetItem(static_cast<int>(i))))
            {
                return true;
            }
        }
    }
    return false;
}

void CMyInventory::SetStandbyItemKey(DWORD dwItemKey)
{
    m_dwStandbyItemKey = dwItemKey;
}

DWORD CMyInventory::GetStandbyItemKey() const
{
    return m_dwStandbyItemKey;
}

int CMyInventory::GetStandbyItemIndex() const
{
    if (ITEM* pItem = GetStandbyItem())
    {
        return m_pNewInventoryCtrl->GetIndexByItem(pItem);
    }
    return -1;
}

ITEM* CMyInventory::GetStandbyItem() const
{
    if (m_pNewInventoryCtrl)
        return m_pNewInventoryCtrl->FindItemByKey(m_dwStandbyItemKey);
    return nullptr;
}

void CMyInventory::CreateEquippingEffect(ITEM* pItem)
{
    SetCharacterClass(Hero);
    OBJECT* pHeroObject = &Hero->Object;
    if (false == gMapManager.InChaosCastle())
    {
        switch (pItem->Type)
        {
        case ITEM_HELPER:
            CreateMount(MODEL_HELPER, pHeroObject->Position, pHeroObject);
            break;
        case ITEM_HORN_OF_UNIRIA:
            CreateMount(MODEL_UNICON, pHeroObject->Position, pHeroObject);
            if (!Hero->SafeZone)
                CreateEffect(BITMAP_MAGIC + 1, pHeroObject->Position, pHeroObject->Angle, pHeroObject->Light, 1, pHeroObject);
            break;
        case ITEM_HORN_OF_DINORANT:
            CreateMount(MODEL_PEGASUS, pHeroObject->Position, pHeroObject);
            if (!Hero->SafeZone)
                CreateEffect(BITMAP_MAGIC + 1, pHeroObject->Position, pHeroObject->Angle, pHeroObject->Light, 1, pHeroObject);
            break;
        case ITEM_DARK_HORSE_ITEM:
            CreateMount(MODEL_DARK_HORSE, pHeroObject->Position, pHeroObject);
            if (!Hero->SafeZone)
                CreateEffect(BITMAP_MAGIC + 1, pHeroObject->Position, pHeroObject->Angle, pHeroObject->Light, 1, pHeroObject);
            break;
        case ITEM_HORN_OF_FENRIR:
            Hero->Helper.ExcellentFlags = pItem->ExcellentFlags;
            if (pItem->ExcellentFlags == 0x01)
            {
                CreateMount(MODEL_FENRIR_BLACK, pHeroObject->Position, pHeroObject);
            }
            else if (pItem->ExcellentFlags == 0x02)
            {
                CreateMount(MODEL_FENRIR_BLUE, pHeroObject->Position, pHeroObject);
            }
            else if (pItem->ExcellentFlags == 0x04)
            {
                CreateMount(MODEL_FENRIR_GOLD, pHeroObject->Position, pHeroObject);
            }
            else
            {
                CreateMount(MODEL_FENRIR_RED, pHeroObject->Position, pHeroObject);
            }

            if (!Hero->SafeZone)
            {
                CreateEffect(BITMAP_MAGIC + 1, pHeroObject->Position, pHeroObject->Angle, pHeroObject->Light, 1, pHeroObject);
            }
            break;
        case ITEM_DEMON:
            ThePetProcess().CreatePet(pItem->Type, MODEL_DEMON, pHeroObject->Position, Hero);
            break;
        case ITEM_SPIRIT_OF_GUARDIAN:
            ThePetProcess().CreatePet(pItem->Type, MODEL_SPIRIT_OF_GUARDIAN, pHeroObject->Position, Hero);
            break;
        case ITEM_PET_RUDOLF:
            ThePetProcess().CreatePet(pItem->Type, MODEL_PET_RUDOLF, pHeroObject->Position, Hero);
            break;
        case ITEM_PET_PANDA:
            ThePetProcess().CreatePet(pItem->Type, MODEL_PET_PANDA, pHeroObject->Position, Hero);
            break;
        case ITEM_PET_UNICORN:
            ThePetProcess().CreatePet(pItem->Type, MODEL_PET_UNICORN, pHeroObject->Position, Hero);
            break;
        case ITEM_PET_SKELETON:
            ThePetProcess().CreatePet(pItem->Type, MODEL_PET_SKELETON, pHeroObject->Position, Hero);
            break;
        }
    }
    if (Hero->EtcPart <= 0 || Hero->EtcPart > 3)
    {
        if (pItem->Type == ITEM_WIZARDS_RING && pItem->Level == 3)
        {
            DeleteParts(Hero);
            Hero->EtcPart = PARTS_LION;
        }
    }
    if (GameLogic::Items::IsClothWing(pItem))
    {
        DeleteCloth(Hero, &Hero->Object);
    }
}

void CMyInventory::DeleteEquippingEffectBug(ITEM* pItem)
{
    if (ThePetProcess().IsPet(pItem->Type) == true)
    {
        ThePetProcess().DeletePet(Hero, pItem->Type);
    }

    if (GameLogic::Items::IsClothWing(pItem))
    {
        DeleteCloth(Hero, &Hero->Object);
        return;
    }

    if (IsMount(pItem) == true)
    {
        DeleteMount(&Hero->Object);
    }
}

void CMyInventory::DeleteEquippingEffect()
{
    if (Hero->EtcPart < PARTS_ATTACK_TEAM_MARK)
    {
        DeleteParts(Hero);
        if (Hero->EtcPart > 3)
        {
            Hero->EtcPart = 0;
        }
    }

    SetCharacterClass(Hero);
}

void CMyInventory::SetEquipmentSlotInfo()
{
    m_EquipmentSlots[EQUIPMENT_HELPER].dwBgImage = IMAGE_INVENTORY_ITEM_FAIRY;

    m_EquipmentSlots[EQUIPMENT_HELM].dwBgImage = IMAGE_INVENTORY_ITEM_HELM;

    m_EquipmentSlots[EQUIPMENT_WING].dwBgImage = IMAGE_INVENTORY_ITEM_WING;

    m_EquipmentSlots[EQUIPMENT_WEAPON_LEFT].dwBgImage = IMAGE_INVENTORY_ITEM_LEFT;

    m_EquipmentSlots[EQUIPMENT_ARMOR].dwBgImage = IMAGE_INVENTORY_ITEM_ARMOR;

    m_EquipmentSlots[EQUIPMENT_WEAPON_RIGHT].dwBgImage = IMAGE_INVENTORY_ITEM_RIGHT;

    m_EquipmentSlots[EQUIPMENT_GLOVES].dwBgImage = IMAGE_INVENTORY_ITEM_GLOVES;

    m_EquipmentSlots[EQUIPMENT_PANTS].dwBgImage = IMAGE_INVENTORY_ITEM_PANTS;

    m_EquipmentSlots[EQUIPMENT_BOOTS].dwBgImage = IMAGE_INVENTORY_ITEM_BOOT;

    m_EquipmentSlots[EQUIPMENT_RING_LEFT].dwBgImage = IMAGE_INVENTORY_ITEM_RING;

    m_EquipmentSlots[EQUIPMENT_AMULET].dwBgImage = IMAGE_INVENTORY_ITEM_NECKLACE;

    m_EquipmentSlots[EQUIPMENT_RING_RIGHT].dwBgImage = IMAGE_INVENTORY_ITEM_RING;
}

void CMyInventory::LoadImages() const
{
    LoadBitmap(L"Interface\\newui_item_boots.tga", IMAGE_INVENTORY_ITEM_BOOT, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_cap.tga", IMAGE_INVENTORY_ITEM_HELM, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_fairy.tga", IMAGE_INVENTORY_ITEM_FAIRY, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_wing.tga", IMAGE_INVENTORY_ITEM_WING, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_weapon(L).tga", IMAGE_INVENTORY_ITEM_RIGHT, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_weapon(R).tga", IMAGE_INVENTORY_ITEM_LEFT, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_upper.tga", IMAGE_INVENTORY_ITEM_ARMOR, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_gloves.tga", IMAGE_INVENTORY_ITEM_GLOVES, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_lower.tga", IMAGE_INVENTORY_ITEM_PANTS, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_ring.tga", IMAGE_INVENTORY_ITEM_RING, GL_LINEAR);
    LoadBitmap(L"Interface\\newui_item_necklace.tga", IMAGE_INVENTORY_ITEM_NECKLACE, GL_LINEAR);
}

void CMyInventory::UnloadImages()
{
    DeleteBitmap(IMAGE_INVENTORY_ITEM_NECKLACE);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_RING);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_PANTS);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_GLOVES);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_ARMOR);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_RIGHT);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_LEFT);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_WING);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_FAIRY);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_HELM);
    DeleteBitmap(IMAGE_INVENTORY_ITEM_BOOT);
}

void CMyInventory::SyncSlotStates()
{
    auto& states = m_RmlView.GetModel().slotStates;
    bool changed = false;
    // Built in place each frame and copied into the model only when a slot's state changed.
    Rml::String& value = m_SlotStateScratch;
    // A worn item's rarity frame, in a theme with ItemRarityCells=1 (UI/Inventory/ItemCellRarityClass.h).
    const bool rarityCells = UI::RmlBridge::ThemeHasItemRarityCells();
    for (int i = 0; i < MAX_EQUIPMENT_INDEX; i++)
    {
        const char* state = "";
        const int baseClass = gCharacterManager.GetBaseClass(Hero->Class);
        if ((i == EQUIPMENT_HELM && baseClass == CLASS_DARK) || (i == EQUIPMENT_GLOVES && baseClass == CLASS_RAGEFIGHTER))
        {
            state = "no-art";
        }
        else if (ITEM* pEquipmentItemSlot = &CharacterMachine->Equipment[i]; pEquipmentItemSlot->Type != -1)
        {
            ITEM_ATTRIBUTE* pItemAttr = &ItemAttribute[pEquipmentItemSlot->Type];
            const int iLevel = pEquipmentItemSlot->Level;
            const int iMaxDurability = CalcMaxDurability(pEquipmentItemSlot, pItemAttr, iLevel);
            const bool exempt = ((i == EQUIPMENT_RING_LEFT || i == EQUIPMENT_RING_RIGHT)
                                 && (pEquipmentItemSlot->Type == ITEM_WIZARDS_RING && (iLevel == 1 || iLevel == 2)))
                || (pEquipmentItemSlot->bPeriodItem == true && pEquipmentItemSlot->bExpiredPeriod == false);
            if (exempt)
                state = "";
            else if (pEquipmentItemSlot->Durability <= 0)
                state = "broken";
            else if (pEquipmentItemSlot->Durability <= (iMaxDurability * 0.2f))
                state = "durability-20";
            else if (pEquipmentItemSlot->Durability <= (iMaxDurability * 0.3f))
                state = "durability-30";
            else if (pEquipmentItemSlot->Durability <= (iMaxDurability * 0.5f))
                state = "durability-50";
            else if (IsEquipable(i, pEquipmentItemSlot) == false)
                state = "unequipable";
        }

        value.assign(state);
        // Nothing worn there: the pad's frame offers nothing to take (UI/HUD/PadTargets).
        if (CharacterMachine->Equipment[i].Type == -1)
            value += value.empty() ? "bare" : " bare";
        else if (rarityCells)
        {
            const GameLogic::Items::Rarity::CellLook look = ItemCellLookOf(&CharacterMachine->Equipment[i]);
            std::string_view classes = UI::Inventory::RarityCellClasses(look.tier, look.band);
            if (value.empty() && !classes.empty())
                classes.remove_prefix(1); // each starts with a space, which an empty value does not need
            value += classes;
        }
        if (i == m_iPointedSlot && CInventoryCtrl::GetPickedItem())
        {
            ITEM* pItemObj = CInventoryCtrl::GetPickedItem()->GetItem();
            const ITEM* pEquipmentItemSlot = &CharacterMachine->Equipment[i];
            if (pItemObj && (pEquipmentItemSlot->Type != -1 || false == IsEquipable(i, pItemObj))
                && !(baseClass == CLASS_RAGEFIGHTER && i == EQUIPMENT_GLOVES))
                value += value.empty() ? "refused" : " refused";
        }
        if (states[i] != value)
        {
            states[i] = value;
            changed = true;
        }
    }
    if (changed)
        m_RmlView.MarkDirty("slot_states");

    // Page 1: the bag grid's own cells, compared in place. Page 2: its two 8x4 grids' cells one after the
    // other, as the 8x8 grid draws them, built into a reused vector.
    const UI::Items::ItemGridCells* cells = &m_PageCells;
    m_PageCells.clear();
    if (m_BagPage == 1)
    {
        if (m_pNewInventoryCtrl)
            cells = &m_pNewInventoryCtrl->Cells();
    }
    else
    {
        for (int i = 0; i < 2; i++)
        {
            if (CInventoryCtrl* grid = BagGrid(i))
            {
                const UI::Items::ItemGridCells& part = grid->Cells();
                m_PageCells.insert(m_PageCells.end(), part.begin(), part.end());
            }
            else
            {
                m_PageCells.resize(m_PageCells.size() + COLUMN_INVENTORY * ROW_INVENTORY_EXT);
            }
        }
    }
    if (m_RmlView.GetModel().gridCells != *cells)
    {
        m_RmlView.GetModel().gridCells = *cells;
        m_RmlView.MarkDirty("grid_cells");
    }

}

bool CMyInventory::EquipmentWindowProcess()
{
    if (IsPress(VK_LBUTTON))
        m_iLeftPressSlot = m_iPointedSlot;
    const int leftPressSlot = IsRelease(VK_LBUTTON) ? std::exchange(m_iLeftPressSlot, -1) : m_iLeftPressSlot;

    if (m_iPointedSlot != -1 && IsRelease(VK_LBUTTON))
    {
        if (CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem())
        {
            ITEM* pItemObj = pPickedItem->GetItem();
            const int iSourceIndex = pPickedItem->GetSourceLinealPos();
            const int iTargetIndex = m_iPointedSlot;
            if (pItemObj->bPeriodItem && pItemObj->bExpiredPeriod)
            {
                g_pSystemLogBox->AddText(I18N::Game::CanTWearItem, mu::ui::window::TYPE_ERROR_MESSAGE);
                CInventoryCtrl::BackupPickedItem();

                ResetMouseLButton();
                return false;
            }

            ITEM* pEquipmentItemSlot = &CharacterMachine->Equipment[iTargetIndex];
            if (pEquipmentItemSlot && pEquipmentItemSlot->Type != -1)
            {
                return true;
            }

            if (g_ChangeRingMgr->CheckChangeRing(pPickedItem->GetItem()->Type))
            {
                ITEM* pItemRingLeft = &CharacterMachine->Equipment[EQUIPMENT_RING_LEFT];
                ITEM* pItemRingRight = &CharacterMachine->Equipment[EQUIPMENT_RING_RIGHT];

                if (g_ChangeRingMgr->CheckChangeRing(pItemRingLeft->Type) || g_ChangeRingMgr->CheckChangeRing(pItemRingRight->Type))
                {
                    g_pSystemLogBox->AddText(I18N::Game::CanTWearItem, TYPE_ERROR_MESSAGE);
                    CInventoryCtrl::BackupPickedItem();

                    ResetMouseLButton();
                    return false;
                }
            }

            if (IsEquipable(iTargetIndex, pItemObj))
            {
                const STORAGE_TYPE sourceType = pPickedItem->GetSourceStorageType();

                if (sourceType == STORAGE_TYPE::INVENTORY && iSourceIndex == iTargetIndex)
                {
                    CInventoryCtrl::BackupPickedItem();
                }
                else
                {
                    SendRequestEquipmentItem(sourceType, iSourceIndex, pItemObj, STORAGE_TYPE::INVENTORY, iTargetIndex);
                    return true;
                }
            }
        }
        else // pPickedItem == NULL
        {
            if (leftPressSlot != m_iPointedSlot)
                return false;

            if (GetRepairMode() == SEASON3B::REPAIR_MODE_ON)
            {
                ITEM* pEquippedItem = &CharacterMachine->Equipment[m_iPointedSlot];

                if (pEquippedItem == NULL)
                {
                    return true;
                }

                if (GameLogic::Items::IsRepairBan(pEquippedItem) == true)
                {
                    return true;
                }

                if (g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP) && g_pNPCShop->IsRepairShop())
                {
                    UI::Chat::ChangeLines::NoteRepairAsked(*pEquippedItem);
                    SocketClient->ToGameServer()->SendRepairItemRequest(m_iPointedSlot, 0);
                }
                else if (m_bRepairEnableLevel == true)
                {
                    UI::Chat::ChangeLines::NoteRepairAsked(*pEquippedItem);
                    SocketClient->ToGameServer()->SendRepairItemRequest(m_iPointedSlot, 1);
                }

                return true;
            }

            if (HandleFingerReleaseOnWorn())
                return true;

            ITEM* pEquippedItem = &CharacterMachine->Equipment[m_iPointedSlot];
            if (pEquippedItem->Type >= 0 && CheckTakeOff(m_iPointedSlot))
            {
                if (CInventoryCtrl::CreatePickedItem(nullptr, pEquippedItem))
                {
                    UnequipItem(m_iPointedSlot);
                }
            }
        }
    }

    if (IsPress(VK_RBUTTON))
    {
        // A finger's long press (Core::Input::Touch) or the pad's Y on worn gear shows the item card,
        // as on the bag's items, and letting go takes nothing off; the pad's X takes it off.
        m_bCardRightPress = UI::Mobile::ClickSource::IsFingerLongPress() || UI::Mobile::ClickSource::IsPadCardClick();
        m_bPadRightPress = UI::Mobile::ClickSource::IsPadRightClick() && !m_bCardRightPress;
        if (m_bCardRightPress && ShowWornItemCard())
            return true;
    }

    if (IsRelease(VK_RBUTTON))
    {
        if (std::exchange(m_bCardRightPress, false))
            return false;
        // The pad has let go by now: whether its X pressed was noted on the press.
        const bool padPressed = std::exchange(m_bPadRightPress, false);

        const int iSourceIndex = m_iPointedSlot;
        if (iSourceIndex != -1 && CanTakeOffToBagNow())
        {
            ResetMouseRButton();
            if (TakeOffToBag(iSourceIndex, padPressed))
                return true;
        }
    }

    return false;
}

bool CMyInventory::CanTakeOffToBagNow() const
{
    return GetRepairMode() != SEASON3B::REPAIR_MODE_ON && !IsItemMovePending() &&
           CInventoryCtrl::GetPickedItem() == nullptr &&
           !g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP); // Don't unequip when NPC shop is open
}

bool CMyInventory::TakeOffToBag(int equipmentSlot, bool saysWhenFull)
{
    ITEM* pEquippedItem = &CharacterMachine->Equipment[equipmentSlot];
    if (pEquippedItem->Type < 0 || !CheckTakeOff(equipmentSlot))
        return false;

    // Simulates picking the item up and putting it into the free
    // inventory slot. Without the pick-up nothing is sent, so the
    // server and the local equipment stay the same.
    const int emptySlotIndex = FindEmptySlot(pEquippedItem);
    if (emptySlotIndex == -1)
    {
        // The pad's X has no dragging to show the bag is full: it says so.
        if (saysWhenFull)
            g_pSystemLogBox->AddText(I18N::Game::NotEnoughSpacePleaseCheckFreeSpaceInYourInventory, TYPE_ERROR_MESSAGE);
        return false;
    }
    if (!CInventoryCtrl::CreatePickedItem(nullptr, pEquippedItem))
        return false;

    CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();
    UnequipItem(equipmentSlot);
    pPickedItem->HidePickedItem();
    // UnequipItem cleared the slot; the picked item has the item's data.
    SendRequestEquipmentItem(STORAGE_TYPE::INVENTORY, equipmentSlot, pPickedItem->GetItem(), STORAGE_TYPE::INVENTORY,
                             emptySlotIndex);
    return true;
}

bool CMyInventory::HandleFingerReleaseOnWorn()
{
    if (UI::Mobile::ClickSource::IsFingerDrag())
        return true;
    if (!UI::Mobile::ClickSource::IsFingerTap() || IsWindowTakingHeldItemOpen())
        return false;
    return ShowWornItemCard();
}

bool CMyInventory::ShowWornItemCard()
{
    const int equipmentSlot = m_iPointedSlot;
    if (equipmentSlot == -1 || !CanTakeOffToBagNow())
        return false;
    const ITEM& worn = CharacterMachine->Equipment[equipmentSlot];
    if (worn.Type < 0)
        return false;

    ResetMouseRButton();
    UI::Mobile::ItemCard::Content card;
    card.item = worn;
    card.primaryLabel = I18N::Game::TouchItemUnequip;
    card.primary = [this, equipmentSlot, itemKey = worn.Key]
    {
        // Unless the gear changed, or a repair, a shop or a picked-up item came, while the card was open.
        ITEM* pWorn = &CharacterMachine->Equipment[equipmentSlot];
        if (pWorn->Type < 0 || pWorn->Key != itemKey || !CanTakeOffToBagNow())
            return;
        if (FindEmptySlot(pWorn) == -1)
        {
            g_pSystemLogBox->AddText(I18N::Game::InventoryIsFull, TYPE_ERROR_MESSAGE);
            return;
        }
        TakeOffToBag(equipmentSlot);
    };
    // MU Moldova: its name into the chat line (UI/Chat/ItemLinks.h), unless the gear changed while the card was open.
    if (UI::Chat::ItemLinks::IsOffered())
    {
        card.toChat = [equipmentSlot, itemKey = worn.Key]
        {
            const ITEM& linked = CharacterMachine->Equipment[equipmentSlot];
            if (linked.Type >= 0 && linked.Key == itemKey)
                UI::Chat::ItemLinks::ToChat(UI::Chat::ItemLinkWire::InventoryStorage, equipmentSlot, linked);
        };
    }
    UI::Mobile::ItemCard::Show(std::move(card));
    return true;
}

bool CMyInventory::CheckTakeOff(int equipmentSlot) const
{
    if (GameLogic::Items::CanTakeOff(equipmentSlot, gMapManager.WorldActive,
                                     &CharacterMachine->Equipment[EQUIPMENT_HELPER],
                                     &CharacterMachine->Equipment[EQUIPMENT_WING]))
    {
        return true;
    }

    g_pSystemLogBox->AddText(I18N::Game::KeepFlightEquipmentInIcarus, TYPE_ERROR_MESSAGE);
    return false;
}

bool CMyInventory::InventoryProcess() const
{
    if (!IsPointerOverPanel())
    {
        return false;
    }

    CInventoryCtrl* grid = PointedBagGrid();
    if (grid == nullptr)
    {
        return false;
    }

    return m_ActionController.HandleInventoryActions(grid);
}

bool CMyInventory::WindowProcess()
{
    if (!IsPointerOverPanel())
    {
        return false;
    }

    if (IsPress(VK_RBUTTON))
    {
        ResetMouseRButton();
    }

    return true;
}

void CMyInventory::RenderItemToolTip(int iSlotIndex) const
{
    if (m_iPointedSlot != -1)
    {
        ITEM* pEquipmentItemSlot = &CharacterMachine->Equipment[iSlotIndex];
        if (pEquipmentItemSlot->Type != -1)
        {
            const float targetX = m_EquipmentSlots[iSlotIndex].x + m_EquipmentSlots[iSlotIndex].width / 2.f;
            const float targetY = m_EquipmentSlots[iSlotIndex].y + m_EquipmentSlots[iSlotIndex].height / 2.f;

            pEquipmentItemSlot->bySelectedSlotIndex = iSlotIndex;

            if (m_RepairMode == SEASON3B::REPAIR_MODE_OFF)
            {
                RenderItemInfoAtPx(targetX, targetY, pEquipmentItemSlot, false);
            }
            else
            {
                RenderRepairInfoAtPx(targetX, targetY, pEquipmentItemSlot, false);
            }
        }
    }
}

bool CMyInventory::CanRegisterItemHotKey(int iType)
{
    switch (iType)
    {
    case ITEM_APPLE:
    case ITEM_SMALL_HEALING_POTION:
    case ITEM_MEDIUM_HEALING_POTION:
    case ITEM_LARGE_HEALING_POTION:
    case ITEM_SMALL_MANA_POTION:
    case ITEM_MEDIUM_MANA_POTION:
    case ITEM_LARGE_MANA_POTION:
    case ITEM_SIEGE_POTION:
    case ITEM_ANTIDOTE:
    case ITEM_ALE:
    case ITEM_TOWN_PORTAL_SCROLL:
    case ITEM_REMEDY_OF_LOVE:
    case ITEM_SMALL_SHIELD_POTION:
    case ITEM_MEDIUM_SHIELD_POTION:
    case ITEM_LARGE_SHIELD_POTION:
    case ITEM_SMALL_COMPLEX_POTION:
    case ITEM_MEDIUM_COMPLEX_POTION:
    case ITEM_LARGE_COMPLEX_POTION:
    case ITEM_JACK_OLANTERN_BLESSINGS:
    case ITEM_JACK_OLANTERN_WRATH:
    case ITEM_JACK_OLANTERN_CRY:
    case ITEM_JACK_OLANTERN_FOOD:
    case ITEM_JACK_OLANTERN_DRINK:
    case ITEM_ELITE_HEALING_POTION:
    case ITEM_ELITE_MANA_POTION:
    case ITEM_ELIXIR_OF_STRENGTH:
    case ITEM_ELIXIR_OF_AGILITY:
    case ITEM_ELIXIR_OF_HEALTH:
    case ITEM_ELIXIR_OF_ENERGY:
    case ITEM_ELIXIR_OF_CONTROL:
    case ITEM_MEDIUM_ELITE_HEALING_POTION:
    case ITEM_CHERRY_BLOSSOM_WINE:
    case ITEM_CHERRY_BLOSSOM_RICE_CAKE:
    case ITEM_CHERRY_BLOSSOM_FLOWER_PETAL:
    case ITEM_ELITE_SD_POTION:
        return true;
    }

    return false;
}

bool CMyInventory::HandleInventoryActions(CInventoryCtrl* targetControl)
{
    if (g_pMyInventory)
    {
        return g_pMyInventory->m_ActionController.HandleInventoryActions(targetControl);
    }
    return false;
}

bool CMyInventory::CanOpenMyShopInterface()
{
    if (g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP)
        || g_pNewUISystem->IsVisible(INTERFACE_STORAGE)
        || g_pNewUISystem->IsVisible(INTERFACE_MIXINVENTORY)
        || g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_LUCKYITEMWND)
        || g_pNewUISystem->IsVisible(INTERFACE_TRADE)
        || gMapManager.IsCursedTemple()
        )
    {
        return false;
    }
    return true;
}

bool CMyInventory::IsRepairEnableLevel() const
{
    return m_bRepairEnableLevel;
}

void CMyInventory::SetRepairEnableLevel(bool bOver)
{
    m_bRepairEnableLevel = bOver;
}

void CMyInventory::ChangeMyShopButtonStateOpen()
{
    m_MyShopMode = MYSHOP_MODE_OPEN;
}

void CMyInventory::ChangeMyShopButtonStateClose()
{
    m_MyShopMode = MYSHOP_MODE_CLOSE;
}

void CMyInventory::LockMyShopButtonOpen()
{
    m_bMyShopLocked = true;
}

void CMyInventory::UnlockMyShopButtonOpen()
{
    m_bMyShopLocked = false;
}

void CMyInventory::ToggleRepairMode()
{
    if (m_RepairMode == SEASON3B::REPAIR_MODE_OFF)
    {
        SetRepairMode(true);
    }
    else if (m_RepairMode == SEASON3B::REPAIR_MODE_ON)
    {
        SetRepairMode(false);
    }
}

void CMyInventory::RequestFieldRepairAll()
{
    namespace FieldRepair = GameLogic::Items::FieldRepair;
    if (!m_bRepairEnableLevel || m_RepairMode != SEASON3B::REPAIR_MODE_ON
        || g_pNewUISystem->IsVisible(INTERFACE_NPCSHOP) || CInventoryCtrl::GetPickedItem() != nullptr)
        return;

    const FieldRepair::Plan plan = FieldRepair::PlanRepairAll(CharacterMachine->Gold);
    PlayBuffer(SOUND_CLICK01);
    if (plan.count == 0)
    {
        // Damaged gear the zen does not cover says so; whole gear needs no line.
        if (plan.shortOfZen)
            UI::Chat::PostSystem(I18N::Game::RepairNoZen, TYPE_ERROR_MESSAGE);
        return;
    }

    SetRepairMode(false);
    if (plan.cost <= FieldRepair::ConfirmAboveZen || g_pGenericConfirmDialog == nullptr)
    {
        FieldRepair::Send(plan);
        return;
    }

    wchar_t price[64] = {};
    ConvertGold(static_cast<double>(plan.cost), price);
    wchar_t question[256] = {};
    mu_swprintf(question, I18N::Game::FieldRepairAllConfirm, price);

    GenericDialogConfig cfg;
    cfg.lines = {{question, true}};
    cfg.primaryLabel = I18N::Game::RepairAll;
    cfg.showCancel = true;
    cfg.cancelLabel = I18N::Game::Cancel;
    // Planned again on the click: the gear or the zen may have changed while the box was open.
    cfg.onPrimary = [] { FieldRepair::Send(FieldRepair::PlanRepairAll(CharacterMachine->Gold)); };
    g_pGenericConfirmDialog->Show(std::move(cfg));
}

bool CMyInventory::IsItem(short int siType, bool bcheckPick) const
{
    if (bcheckPick == true)
    {
        const CPickedItem* pPickedItem = CInventoryCtrl::GetPickedItem();

        if (pPickedItem)
        {
            const ITEM* pItemObj = pPickedItem->GetItem();

            if (pItemObj->Type == siType) return true;
        }
    }

    const ITEM* pholyitemObj = m_pNewInventoryCtrl->FindTypeItem(siType);

    if (pholyitemObj) return true;

    return false;
}

int CMyInventory::GetNumItemByKey(DWORD dwItemKey) const
{
    return m_pNewInventoryCtrl->GetNumItemByKey(dwItemKey);
}

int CMyInventory::GetNumItemByType(short sItemType) const
{
    int count = 0;
    for (int g = 0; g < OwnedBagGridCount; ++g)
    {
        if (CInventoryCtrl* grid = OwnedBagGrid(g))
            count += grid->GetNumItemByType(sItemType);
    }
    return count;
}

BYTE CMyInventory::GetDurabilityPointedItem() const
{
    const ITEM* pItem = nullptr;

    if (m_iPointedSlot != -1)
    {
        pItem = &CharacterMachine->Equipment[m_iPointedSlot];
        const BYTE byDurability = pItem->Durability;

        return byDurability;
    }

    CInventoryCtrl* grid = PointedBagGrid();
    pItem = grid != nullptr ? grid->FindItemPointedSquareIndex() : nullptr;
    if (pItem != nullptr)
    {
        const BYTE byDurability = pItem->Durability;
        return byDurability;
    }

    return 0;
}

int CMyInventory::GetPointedItemIndex() const
{
    if (m_iPointedSlot != -1)
    {
        return m_iPointedSlot;
    }

    CInventoryCtrl* grid = PointedBagGrid();
    return grid != nullptr ? grid->GetPointedSquareIndex() : -1;
}

int CMyInventory::FindManaItemIndex() const
{
    return FindItemIndexWithTagInUseOrder(Data::Items::ItemTag::ManaPotion);
}

int CMyInventory::FindHealingItemIndex() const
{
    return FindItemIndexWithTagInUseOrder(Data::Items::ItemTag::HealingPotion);
}

int CMyInventory::FindItemIndexWithTagInUseOrder(Data::Items::ItemTag tag) const
{
    for (const int itemType : g_ItemDatabase.GetItemTypesWithTagInUseOrder(tag))
    {
        const int iIndex = FindItemReverseIndex(itemType);
        if (iIndex != -1)
        {
            return iIndex;
        }
    }

    return -1;
}

void CMyInventory::ResetMouseLButton()
{
    MouseLButton = false;
    MouseLButtonPop = false;
    MouseLButtonPush = false;
}

void CMyInventory::ResetMouseRButton()
{
    MouseRButton = false;
    MouseRButtonPop = false;
    MouseRButtonPush = false;
}

#ifdef LJH_ADD_SYSTEM_OF_EQUIPPING_ITEM_FROM_INVENTORY
BOOL mu::ui::window::CMyInventory::IsInvenItem(const short sType)
{
    BOOL bInvenItem = FALSE;

    if (FALSE
#ifdef LJH_ADD_ITEMS_EQUIPPED_FROM_INVENTORY_SYSTEM
        || (sType == ITEM_HELPER + 128 || sType == ITEM_HELPER + 129 || sType == ITEM_HELPER + 134)
#endif //LJH_ADD_ITEMS_EQUIPPED_FROM_INVENTORY_SYSTEM
#ifdef LJH_ADD_ITEMS_EQUIPPED_FROM_INVENTORY_SYSTEM_PART_2
        || (sType >= ITEM_HELPER + 130 && sType <= ITEM_HELPER + 133)
#endif //LJH_ADD_ITEMS_EQUIPPED_FROM_INVENTORY_SYSTEM_PART_2
        )
        bInvenItem = TRUE;

    return bInvenItem;
}
#endif //LJH_ADD_SYSTEM_OF_EQUIPPING_ITEM_FROM_INVENTORY
