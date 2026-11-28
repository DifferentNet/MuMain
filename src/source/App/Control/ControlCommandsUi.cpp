#include "stdafx.h"
#include "App/Control/ControlCommands.h"

#include "Core/Text/Utf8.h"
#include "Core/Utilities/Log/muConsoleDebug.h"
#include "GameLogic/Events/BattlePass.h"
#include "Render/RmlUi/RmlUiRuntime.h"
#include "UI/Core/WindowAccess.h"
#include "UI/Core/WindowSystem.h"
#include "UI/Dialogs/GenericConfirmDialog.h"
#include "UI/Dialogs/MessageBox.h"
#include "UI/Inventory/InventoryCtrl.h"
#include "UI/Inventory/InventoryExtension.h"
#include "UI/RmlBridge/RmlElementBox.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include "json.hpp"

#include <exception>
#include <optional>
#include <string>
#include <string_view>

// `ui` and `slot-pixel`: where the open item windows are, in the window pixels
// `click-ui` takes. Windows are laid out by their themes, so a script asks
// instead of hard-coding pixels.
namespace
{
using App::Control::ErrorCode;
using App::Control::Request;
using mu::ui::window::CInventoryCtrl;
using nlohmann::json;

struct NamedWindow
{
    std::string_view name;
    DWORD key;
};

// The windows `ui` reports when they are open.
constexpr NamedWindow Windows[] = {
    {"inventory", mu::ui::window::INTERFACE_INVENTORY},
    {"inventory_extension", mu::ui::window::INTERFACE_INVENTORY_EXT},
    {"character", mu::ui::window::INTERFACE_CHARACTER},
    {"trade", mu::ui::window::INTERFACE_TRADE},
    {"storage", mu::ui::window::INTERFACE_STORAGE},
    {"storage_extension", mu::ui::window::INTERFACE_STORAGE_EXT},
    {"mix", mu::ui::window::INTERFACE_MIXINVENTORY},
    {"npc_shop", mu::ui::window::INTERFACE_NPCSHOP},
    {"lucky_item", mu::ui::window::INTERFACE_LUCKYITEMWND},
    {"chat_input", mu::ui::window::INTERFACE_CHATINPUTBOX},
    {"party", mu::ui::window::INTERFACE_PARTY},
    {"command", mu::ui::window::INTERFACE_COMMAND},
    {"my_shop", mu::ui::window::INTERFACE_MYSHOP_INVENTORY},
    {"purchase_shop", mu::ui::window::INTERFACE_PURCHASESHOP_INVENTORY},
    {"npc_quest", mu::ui::window::INTERFACE_NPCQUEST},
    {"npc_dialogue", mu::ui::window::INTERFACE_NPC_DIALOGUE},
    {"command_list", mu::ui::window::INTERFACE_COMMAND_LIST},
    {"event_schedule", mu::ui::window::INTERFACE_EVENT_SCHEDULE},
    {"daily_rewards", mu::ui::window::INTERFACE_DAILY_REWARDS},
    {"battle_pass", mu::ui::window::INTERFACE_BATTLE_PASS},
    {"tier_maps", mu::ui::window::INTERFACE_TIER_MAPS},
    {"endless_tower", mu::ui::window::INTERFACE_ENDLESS_TOWER},
    {"solo_kalima", mu::ui::window::INTERFACE_SOLO_KALIMA},
    {"rena_shop", mu::ui::window::INTERFACE_RENA_SHOP},
    {"grand_shop", mu::ui::window::INTERFACE_GRAND_SHOP},
    {"grand_stats", mu::ui::window::INTERFACE_GRAND_STATS},
    {"loot_filter", mu::ui::window::INTERFACE_LOOT_FILTER},
    {"key_bindings", mu::ui::window::INTERFACE_KEY_BINDINGS},
    {"jewel_bank", mu::ui::window::INTERFACE_JEWEL_BANK},
    {"auction", mu::ui::window::INTERFACE_AUCTION},
    {"gm_panel", mu::ui::window::INTERFACE_GM_PANEL},
    {"titles", mu::ui::window::INTERFACE_TITLES},
    {"pet", mu::ui::window::INTERFACE_PET},
    {"mu_helper", mu::ui::window::INTERFACE_MUHELPER},
    {"mu_helper_skill_list", mu::ui::window::INTERFACE_MUHELPER_SKILL_LIST},
};

json Pixel(float x, float y)
{
    json pixel;
    pixel["x"] = x;
    pixel["y"] = y;
    return pixel;
}

// Adds `element` under `name`, with its drawn rectangle in window pixels, its transforms included,
// while it is shown.
void AddFoundElement(json& elements, const std::string& name, Rml::Element* element)
{
    Rml::Vector2f offset;
    Rml::Vector2f size;
    if (element == nullptr || !element->IsVisible(true) ||
        !UI::RmlBridge::DrawnBox(*element, Rml::BoxArea::Border, offset, size))
    {
        return;
    }
    json rect = Pixel(offset.x, offset.y);
    rect["width"] = size.x;
    rect["height"] = size.y;
    elements[name] = std::move(rect);
}

// The element `selector` finds in a window the workspace places, while the window is shown.
void AddElement(json& elements, const std::string& name, UI::Windows::WindowId window, const std::string& selector)
{
    AddFoundElement(elements, name, UI::Windows::FindElement(window, selector.c_str()));
}

// The same for a window the workspace doesn't place (a flyout, the party cards): its document is found by its
// file name in the RmlUi context.
void AddDocumentElement(json& elements, const std::string& name, UI::Windows::WindowId window,
                        std::string_view documentFile, const std::string& selector)
{
    Rml::Context* context = RmlUiRuntime::Instance().GetContext();
    if (context == nullptr || !g_pNewUISystem->IsVisible(window))
        return;
    for (int i = 0; i < context->GetNumDocuments(); ++i)
    {
        Rml::ElementDocument* document = context->GetDocument(i);
        if (document->IsVisible() && document->GetSourceURL().ends_with(documentFile))
        {
            AddFoundElement(elements, name, document->QuerySelector(selector));
            return;
        }
    }
}

// The low frame rate hint's toast (UI/HUD/GraphicsHint.h): no window of its own, so its buttons are found in its
// document while it is shown.
void AddGraphicsHintButtons(json& elements)
{
    Rml::Context* context = RmlUiRuntime::Instance().GetContext();
    if (context == nullptr)
        return;
    for (int i = 0; i < context->GetNumDocuments(); ++i)
    {
        Rml::ElementDocument* document = context->GetDocument(i);
        if (document->IsVisible() && document->GetSourceURL().ends_with("/graphics_hint.rml"))
        {
            AddFoundElement(elements, "graphics_hint.lower", document->GetElementById("gh_lower"));
            AddFoundElement(elements, "graphics_hint.keep", document->GetElementById("gh_keep"));
            AddFoundElement(elements, "graphics_hint.never", document->GetElementById("gh_never"));
            return;
        }
    }
}

struct NamedElement
{
    std::string_view name;
    UI::Windows::WindowId window;
    std::string_view selector;
};

// Buttons a scenario presses with `click-ui`, by name: the ids both themes' documents share.
constexpr NamedElement Buttons[] = {
    {"trade.confirm", mu::ui::window::INTERFACE_TRADE, "#my_confirm"},
    {"trade.zen", mu::ui::window::INTERFACE_TRADE, "#btn_zen"},
    {"inventory.repair", mu::ui::window::INTERFACE_INVENTORY, "#btn_repair"},
    {"inventory.my_shop", mu::ui::window::INTERFACE_INVENTORY, "#btn_myshop"},
    // The bag's page tabs (two pages); page_prev/page_next stay the names scenarios already use.
    {"inventory.page_prev", mu::ui::window::INTERFACE_INVENTORY, "#btn_bag_tab1"},
    {"inventory.page_next", mu::ui::window::INTERFACE_INVENTORY, "#btn_bag_tab2"},
    // The sort buttons of the bag and the vault (UI/Inventory/InventorySort.h).
    {"inventory.sort", mu::ui::window::INTERFACE_INVENTORY, "#btn_bag_sort"},
    {"storage.sort", mu::ui::window::INTERFACE_STORAGE, "#btn_storage_sort"},
    {"my_shop.title", mu::ui::window::INTERFACE_MYSHOP_INVENTORY, "#shop_title"},
    {"my_shop.open", mu::ui::window::INTERFACE_MYSHOP_INVENTORY, "#btn_open"},
    {"my_shop.close", mu::ui::window::INTERFACE_MYSHOP_INVENTORY, "#btn_close"},
    {"npc_quest.complete", mu::ui::window::INTERFACE_NPCQUEST, "#btn_complete"},
    {"npc_quest.close", mu::ui::window::INTERFACE_NPCQUEST, "#btn_exit"},
    {"npc_dialogue.next", mu::ui::window::INTERFACE_NPC_DIALOGUE, "#btn_npc_next"},
    {"npc_dialogue.prev", mu::ui::window::INTERFACE_NPC_DIALOGUE, "#btn_npc_prev"},
    {"npc_dialogue.close", mu::ui::window::INTERFACE_NPC_DIALOGUE, "#btn_exit"},
    {"npc_dialogue.answers_next", mu::ui::window::INTERFACE_NPC_DIALOGUE, "#btn_ans_next"},
    {"npc_dialogue.answers_prev", mu::ui::window::INTERFACE_NPC_DIALOGUE, "#btn_ans_prev"},
    // The "+" buttons, shown while there are level-up points; command for a Dark Lord only.
    {"character.stat.strength", mu::ui::window::INTERFACE_CHARACTER, "#btn_stat_str"},
    {"character.stat.agility", mu::ui::window::INTERFACE_CHARACTER, "#btn_stat_agi"},
    {"character.stat.vitality", mu::ui::window::INTERFACE_CHARACTER, "#btn_stat_vit"},
    {"character.stat.energy", mu::ui::window::INTERFACE_CHARACTER, "#btn_stat_ene"},
    {"character.stat.command", mu::ui::window::INTERFACE_CHARACTER, "#btn_stat_cmd"},
    // The bottom row; pet for a Dark Lord only.
    {"character.close", mu::ui::window::INTERFACE_CHARACTER, "#btn_exit"},
    {"character.quest", mu::ui::window::INTERFACE_CHARACTER, "#btn_quest"},
    {"character.pet", mu::ui::window::INTERFACE_CHARACTER, "#btn_pet"},
    {"character.advstats", mu::ui::window::INTERFACE_CHARACTER, "#btn_advstats"},
    {"character.titles", mu::ui::window::INTERFACE_CHARACTER, "#btn_titles"},
    {"npc_shop.repair", mu::ui::window::INTERFACE_NPCSHOP, "#btn_repair"},
    {"npc_shop.repair_all", mu::ui::window::INTERFACE_NPCSHOP, "#btn_repair_all"},
    {"battle_pass.claim", mu::ui::window::INTERFACE_BATTLE_PASS, "#bp_claim"},
    {"battle_pass.take", mu::ui::window::INTERFACE_BATTLE_PASS, "#bp_take"},
    {"battle_pass.tab_rewards", mu::ui::window::INTERFACE_BATTLE_PASS, "#bp_tab_rewards"},
    {"battle_pass.tab_quests", mu::ui::window::INTERFACE_BATTLE_PASS, "#bp_tab_quests"},
    {"battle_pass.close", mu::ui::window::INTERFACE_BATTLE_PASS, "#btn_exit"},
    // MU Helper settings (Z): the pick-up tab, its boxes checkbox, Initialization (pick-up off, range 8), save, close.
    {"mu_helper.tab_obtaining", mu::ui::window::INTERFACE_MUHELPER, "#tab_1"},
    {"mu_helper.pick_boxes", mu::ui::window::INTERFACE_MUHELPER, "#cb_pick_boxes .checkbox-box"},
    {"mu_helper.pick_quest", mu::ui::window::INTERFACE_MUHELPER, "#cb_pick_quest .checkbox-box"},
    {"mu_helper.pick_craft", mu::ui::window::INTERFACE_MUHELPER, "#cb_pick_craft .checkbox-box"},
    {"mu_helper.strong_first", mu::ui::window::INTERFACE_MUHELPER, "#cb_strong_first .checkbox-box"},
    {"mu_helper.init", mu::ui::window::INTERFACE_MUHELPER, "#btn_init"},
    {"mu_helper.save", mu::ui::window::INTERFACE_MUHELPER, "#btn_save"},
    {"mu_helper.close", mu::ui::window::INTERFACE_MUHELPER, "#btn_exit"},
};

struct NamedCommand
{
    std::string_view name;
    int command;
};

constexpr NamedCommand Commands[] = {
    {"command.trade", COMMAND_TRADE},
    {"command.purchase", COMMAND_PURCHASE},
    {"command.party", COMMAND_PARTY},
};

json Elements()
{
    json elements = json::object();
    for (const NamedElement& button : Buttons)
        AddElement(elements, std::string(button.name), button.window, std::string(button.selector));
    for (const NamedCommand& command : Commands)
    {
        AddElement(elements, std::string(command.name), mu::ui::window::INTERFACE_COMMAND,
                   ".cmd-btn[data-command=\"" + std::to_string(command.command) + "\"]");
    }
    // The quest dialog's answers by their number, which rows without text skip.
    for (int answer = 0; answer < MAX_ANSWER_FOR_DIALOG; ++answer)
    {
        AddElement(elements, "npc_quest.answer." + std::to_string(answer), mu::ui::window::INTERFACE_NPCQUEST,
                   ".nq-answer-row[data-answer=\"" + std::to_string(answer) + "\"]");
    }
    // The NPC dialog's answers shown on its current page, by their number minus one.
    for (int answer = 0; answer < MAX_ANSWER_FOR_DIALOG; ++answer)
    {
        AddElement(elements, "npc_dialogue.answer." + std::to_string(answer), mu::ui::window::INTERFACE_NPC_DIALOGUE,
                   ".nd-answer-row[data-answer=\"" + std::to_string(answer) + "\"]");
    }
    // The MU Helper's skill slots (0-2 attack, 3-5 buffs; one opens the skill list), the list's icons by their place,
    // and the party member cards beside the screen's edge.
    for (int slot = 0; slot < 6; ++slot)
    {
        AddElement(elements, "mu_helper.slot." + std::to_string(slot), mu::ui::window::INTERFACE_MUHELPER,
                   "#slot_" + std::to_string(slot));
    }
    for (int entry = 0; entry < MAX_MAGIC; ++entry)
    {
        AddDocumentElement(elements, "mu_helper_skill_list.entry." + std::to_string(entry),
                           mu::ui::window::INTERFACE_MUHELPER_SKILL_LIST, "/mu_helper_skill_picker.rml",
                           ".mhsp-entry:nth-child(" + std::to_string(entry + 1) + ")");
    }
    for (int card = 0; card < MAX_PARTYS; ++card)
    {
        AddDocumentElement(elements, "party_list.card." + std::to_string(card),
                           mu::ui::window::INTERFACE_PARTY_INFO_WINDOW, "/party_list.rml",
                           ".card:nth-child(" + std::to_string(card + 1) + ")");
    }
    // The battle pass' level rows (scrolled into the pane or not, they are reported while drawn), the daily
    // quests' replace buttons, by the quest's slot, and the daily quests' chests (1-3 the day's, "w" the week's).
    for (const auto& level : GameLogic::BattlePass::Pass().Levels())
    {
        AddElement(elements, "battle_pass.level." + std::to_string(level.Number), mu::ui::window::INTERFACE_BATTLE_PASS,
                   "#bp_lv_" + std::to_string(level.Number));
    }
    for (const auto& quest : GameLogic::BattlePass::Pass().Quests())
    {
        if (quest.Kind == GameLogic::BattlePass::QuestKind::Daily)
        {
            AddElement(elements, "battle_pass.reroll." + std::to_string(quest.Slot),
                       mu::ui::window::INTERFACE_BATTLE_PASS,
                       ".bp-q-reroll[data-slot=\"" + std::to_string(quest.Slot) + "\"]");
        }
    }
    for (const auto& chest : GameLogic::BattlePass::Pass().Chests())
    {
        if (chest.Kind == GameLogic::BattlePass::ChestKind::Quest)
            continue;
        // In its own block: the row's other block, which data-if hides, holds a copy.
        const bool week = chest.Kind == GameLogic::BattlePass::ChestKind::Week;
        const std::string name = week ? std::string("w") : std::to_string(chest.Number);
        AddElement(elements, "battle_pass.chest." + name, mu::ui::window::INTERFACE_BATTLE_PASS,
                   std::string(week ? ".bp-week-chest" : ".bp-day-chests") + " #bp_chest_" + name);
    }
    AddGraphicsHintButtons(elements);
    return elements;
}

// The grid control while the window that owns it is open, or nothing.
std::optional<CInventoryCtrl*> OpenGrid(DWORD windowKey, CInventoryCtrl* grid)
{
    if (grid == nullptr || !g_pNewUISystem->IsVisible(windowKey))
    {
        return std::nullopt;
    }
    return grid;
}

// Inventory slot numbers are those `state` reports: the main grid starts after
// the equipment, the extension grids follow it.
[[nodiscard]] bool IsInMainGrid(CInventoryCtrl* main, int slot)
{
    return main != nullptr && slot >= main->GetIndexOffset() &&
           slot < main->GetIndexOffset() + main->GetNumberOfColumn() * main->GetNumberOfRow();
}

[[nodiscard]] bool IsInventorySlot(int slot)
{
    const bool inExtension = slot >= MAX_MY_INVENTORY_INDEX &&
                             slot < MAX_MY_INVENTORY_INDEX + MAX_INVENTORY_EXT_COUNT * MAX_INVENTORY_EXT_ONE;
    return IsInMainGrid(g_pMyInventory->GetInventoryCtrl(), slot) || inExtension;
}

std::optional<CInventoryCtrl*> InventoryGrid(int slot)
{
    CInventoryCtrl* main = g_pMyInventory->GetInventoryCtrl();
    if (IsInMainGrid(main, slot))
    {
        return OpenGrid(mu::ui::window::INTERFACE_INVENTORY, main);
    }
    return OpenGrid(mu::ui::window::INTERFACE_INVENTORY_EXT, g_pMyInventoryExt->TryGetExtensionByInventoryIndex(slot));
}

std::optional<CInventoryCtrl*> NamedGrid(std::string_view name, int slot)
{
    using namespace mu::ui::window;

    if (name == "inventory")
        return InventoryGrid(slot);
    if (name == "trade")
        return OpenGrid(INTERFACE_TRADE, g_pTrade->GetMyInvenCtrl());
    if (name == "trade_partner")
        return OpenGrid(INTERFACE_TRADE, g_pTrade->GetYourInvenCtrl());
    if (name == "storage")
        return OpenGrid(INTERFACE_STORAGE, g_pStorageInventory->GetInventoryCtrl());
    if (name == "mix")
        return OpenGrid(INTERFACE_MIXINVENTORY, g_pMixInventory->GetInventoryCtrl());
    if (name == "npc_shop")
        return OpenGrid(INTERFACE_NPCSHOP, g_pNPCShop->GetInventoryCtrl());
    if (name == "my_shop")
        return OpenGrid(INTERFACE_MYSHOP_INVENTORY, g_pMyShopInventory->GetInventoryCtrl());
    if (name == "purchase_shop")
        return OpenGrid(INTERFACE_PURCHASESHOP_INVENTORY, g_pPurchaseShopInventory->GetInventoryCtrl());
    return std::nullopt;
}

[[nodiscard]] bool IsKnownGrid(std::string_view name)
{
    return name == "inventory" || name == "trade" || name == "trade_partner" || name == "storage" || name == "mix" ||
           name == "npc_shop" || name == "my_shop" || name == "purchase_shop" || name == "equipment";
}

// The middle of a square, from the grid's geometry, which is in window pixels.
std::string SquarePixel(const Request& request, CInventoryCtrl& grid, int slot)
{
    const int localIndex = slot - grid.GetIndexOffset();
    const int columns = grid.GetNumberOfColumn();
    if (localIndex < 0 || localIndex >= columns * grid.GetNumberOfRow())
    {
        return App::Control::EncodeError(request.EncodedId(), ErrorCode::BadRequest, "the grid has no such slot");
    }

    const UI::Items::GridRect square = grid.Geometry().CellsRect(localIndex % columns, localIndex / columns, 1, 1);
    return App::Control::EncodeResult(
        request.EncodedId(), Pixel(square.x + square.width / 2.f, square.y + square.height / 2.f).dump());
}

std::string EquipmentPixel(const Request& request, int slot)
{
    if (!g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_INVENTORY))
    {
        return App::Control::EncodeError(request.EncodedId(), ErrorCode::NotOpen, "the inventory is not open");
    }

    POINT center{};
    if (!g_pMyInventory->GetEquipmentSlotCenter(slot, center))
    {
        return App::Control::EncodeError(request.EncodedId(), ErrorCode::BadRequest, "no such equipment slot");
    }
    return App::Control::EncodeResult(request.EncodedId(),
                                      Pixel(static_cast<float>(center.x), static_cast<float>(center.y)).dump());
}
} // namespace

namespace App::Control::Commands
{
std::string Ui(const Request& request, std::unique_ptr<Act>&)
{
    json windows = json::array();
    for (const NamedWindow& window : Windows)
    {
        if (g_pNewUISystem->IsVisible(window.key))
        {
            windows.push_back(window.name);
        }
    }
    // A dialog waiting for Enter or Esc, e.g. an incoming trade request.
    if (!g_MessageBox->IsEmpty() || mu::ui::window::g_pGenericConfirmDialog->IsVisible())
    {
        windows.push_back("message_box");
    }

    json result;
    result["windows"] = windows;
    result["elements"] = Elements();
    // Whether a text field has the keys. A dialog focuses its field a frame after it shows, and
    // `type` before that goes nowhere.
    result["typing"] = RmlUiRuntime::Instance().IsTextInputActive();
    return EncodeResult(request.EncodedId(), result.dump());
}

std::string SlotPixel(const Request& request, std::unique_ptr<Act>&)
{
    std::string grid;
    int slot = -1;
    if (!request.GetString("grid", grid) || !request.GetInt("slot", slot))
    {
        return EncodeError(request.EncodedId(), ErrorCode::BadRequest, "`slot-pixel` needs `grid` and `slot`");
    }
    if (!IsKnownGrid(grid))
    {
        return EncodeError(request.EncodedId(), ErrorCode::BadRequest,
                           "unknown `grid` `" + grid +
                               "`; known: inventory, equipment, trade, trade_partner, storage, mix, npc_shop, my_shop, "
                               "purchase_shop");
    }
    if (grid == "equipment")
    {
        return EquipmentPixel(request, slot);
    }

    if (grid == "inventory" && !IsInventorySlot(slot))
    {
        return EncodeError(request.EncodedId(), ErrorCode::BadRequest,
                           "the inventory has no slot " + std::to_string(slot) + "; equipment is the `equipment` grid");
    }

    const std::optional<CInventoryCtrl*> square = NamedGrid(grid, slot);
    if (!square)
    {
        return EncodeError(request.EncodedId(), ErrorCode::NotOpen, "the window of that grid is not open");
    }
    return SquarePixel(request, **square, slot);
}

std::string Console(const Request& request, std::unique_ptr<Act>& /*act*/)
{
    std::string text;
    if (!request.GetString("text", text) || text.empty() || text.front() != '$')
    {
        return EncodeError(request.EncodedId(), ErrorCode::BadRequest, "`text` is a `$` command, e.g. \"$fps 60\"");
    }
    bool known = false;
    try
    {
        known = g_ConsoleDebug->CheckCommand(Core::Text::FromUtf8(text));
    }
    catch (const std::exception&)
    {
        // A command that parses its arguments with std::stof/substr throws on a missing or
        // malformed one ("$fps" without a number); refuse it instead of ending the client.
        return EncodeError(request.EncodedId(), ErrorCode::BadRequest,
                           "`" + text + "` is missing an argument or has a malformed one");
    }
    if (!known)
    {
        return EncodeError(request.EncodedId(), ErrorCode::BadRequest, "the client has no `$` command `" + text + "`");
    }
    nlohmann::json result;
    result["text"] = text;
    return EncodeResult(request.EncodedId(), result.dump());
}
} // namespace App::Control::Commands
