#include "stdafx.h"
#include "UI/HUD/TouchControls.h"

#include "Audio/DSPlaySound.h"
#include "Camera/CameraManager.h"
#include "Core/Input/GamepadInput.h"
#include "Core/Input/GamepadLayout.h"
#include "Core/Input/KeyBindingsRuntime.h"
#include "Core/Input/TouchInput.h"
#include "Core/Platform/GameWindow.h"
#include "Core/Utilities/StringUtils.h"
#include "Data/GameConfig/GameConfig.h"
#include "Engine/Object/ZzzCharacter.h"
#include "Engine/Object/ZzzInfomation.h"
#include "Engine/Object/ZzzInterface.h"
#include "Engine/Object/ZzzOpenData.h"
#include "GameLogic/Commands/GmPanel.h"
#include "GameLogic/Skills/SkillManager.h"
#include "GameLogic/Touch/TouchActions.h"
#include "I18N/All.h"
#include "MUHelper/MuHelper.h"
#include "Render/RmlUi/RmlUiRuntime.h"
#include "Scenes/SceneCore.h"
#include "UI/Chat/ChatMessages.h"
#include "UI/Core/WindowCommon.h"
#include "UI/Core/WindowSystem.h"
#include "UI/Dialogs/ModalDialogs.h"
#include "UI/HUD/GamepadControls.h"
#include "UI/HUD/PadGlyphs.h"
#include "UI/HUD/PadHints.h"
#include "UI/HUD/PadHub.h"
#include "UI/HUD/SkillList.h"
#include "UI/HUD/Skills/SkillTooltip.h"
#include "UI/HUD/TouchTalk.h"
#include "UI/Inventory/QuickEquip.h"
#include "UI/Mobile/FollowThrough.h"
#include "UI/Mobile/HeroFrame.h"
#include "UI/Mobile/InterfaceMode.h"
#include "UI/Mobile/PhoneHudLayout.h"
#include "UI/Mobile/PotionKind.h"
#include "UI/Mobile/SocialActions.h"
#include "UI/Mobile/SkillArrange.h"
#include "UI/Mobile/TouchTarget.h"
#include "UI/Mobile/TouchUnit.h"
#include "UI/RmlBridge/RmlDocumentVisibility.h"
#include "UI/RmlBridge/RmlGlyphWarmup.h"
#include "UI/RmlBridge/RmlPointer.h"
#include "UI/RmlBridge/RmlStackingOrder.h"
#include "UI/RmlBridge/RmlThemedView.h"
#include "UI/Social/FriendWindow.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
namespace Touch = Core::Input::Touch;
namespace SkillArrange = UI::Mobile::SkillArrange;

constexpr std::string_view DocumentName = "touch_controls.rml";
constexpr int SkillButtons = SkillArrange::SlotCount;
// The skill picker's entries a page holds at most: a tablet's. A phone's page holds fewer, as many as
// its grid fits.
constexpr int MaxPickEntries = 40;

// The pad's second page shows for the skills, and for the potions (SetPadAlt); its third for the
// skills (SetPadThird).
bool g_padAlt = false;
bool g_padPotionAlt = false;
bool g_padThird = false;

// Back: the skill list's grid first, which Esc does not close (it would open the system menu over it),
// else Esc as a keyboard presses it.
void Back()
{
    if (g_pSkillList->IsSkillGridOpen())
    {
        g_pSkillList->OnCurrentSkillClick();
        return;
    }
    Touch::TapKey(VK_ESCAPE);
}

// The top row's buttons shown or folded behind its first button, saved (config.ini [UI] TouchTopRow).
void ToggleQuickRow()
{
    GameConfig& config = GameConfig::GetInstance();
    config.SetTouchTopRow(!config.GetTouchTopRow());
    config.Save();
    PlayBuffer(SOUND_CLICK01);
}

// Every drop's name on the ground (defined with the menu's switches below).
void ToggleItemNames();

// The quick equip offer's chip: the player's own tap puts the offered item on (not a tap in its first moments).
void AcceptEquipOffer()
{
    UI::Inventory::QuickEquip::AcceptTap();
}

// Buttons that press a key, as a keyboard would: the potions drink the item hotkeys Q and W, the chat
// button opens the chat field (Enter), Back closes the window on top or, with none open, opens the
// system menu (Esc, as a phone has none), and the rest open their windows (UI/HUD/HotKey.cpp). The top
// row's first button folds the row, and Loot shows the drops' names as the menu's switch does. The phone
// view's hero frame opens the character window (C); it shows only in the phone view, and a hidden frame
// takes no finger. The quick equip offer's chip puts the offered item on (UI/Inventory/QuickEquip); hidden with no
// offer, it takes no finger either. Controls are numbered by their place here: new ones go at the end, before the hero
// frame, which stays last. The keys are the defaults;
// a tap presses the key the player bound to that action now (KeyBindings::Runtime::RemapDefaultKey).
struct KeyButton
{
    const char* element;
    int key;
    // Done instead of the key, when set.
    void (*action)() = nullptr;
};

constexpr KeyButton KeyButtons[] = {
    {"tc_potion_q", 'Q'},  {"tc_potion_w", 'W'}, {"tc_chat", VK_RETURN}, {"tc_inventory", 'I'},
    {"tc_character", 'C'}, {"tc_move", 'M'},     {"tc_map", VK_TAB},     {"tc_back", VK_ESCAPE, &Back},
    {"tc_potion_e", 'E'},  {"tc_potion_r", 'R'},
    {"tc_quick_toggle", 0, &ToggleQuickRow},       {"tc_names", 0, &ToggleItemNames},
    {"tc_offer", 0, &AcceptEquipOffer},
    {"tc_hero", 'C'},
};
constexpr int KeyButtonCount = static_cast<int>(std::size(KeyButtons));

// The skill picker, on the first empty skill button (defined with the picker below).
void OpenPickerOnFreeButton();

// The system menu (options, character select, log out). Not Esc: with a window open, Esc shuts the
// window instead.
void OpenSystemMenu()
{
    mu::ui::window::ShowSystemMenuDialog();
    PlayBuffer(SOUND_CLICK01);
}

// The Social panel (defined with the panel below): the players around and what to do with them.
void OpenSocialPanel();

// The PK switch (GameLogic/Touch/TouchActions.h): the attack button and the skills go for players
// too, as Ctrl held does on a keyboard. The party stays spared.
void TogglePk()
{
    GameLogic::Touch::SetForceAttack(!GameLogic::Touch::IsForceAttack());
    PlayBuffer(SOUND_CLICK01);
}

// Every drop's name on the ground, as Alt switches it on a keyboard.
void ToggleItemNames()
{
    g_pNameWindow->ToggleItemNames();
    PlayBuffer(SOUND_CLICK01);
}

// The loot filter's settings (UI/Options/LootFilterWindow.h): which drops are highlighted or hidden.
void OpenLootFilter()
{
    g_pNewUISystem->Show(mu::ui::window::INTERFACE_LOOT_FILTER);
    PlayBuffer(SOUND_CLICK01);
}

// The Gens window, as B opens it; without a Gens it says so in the chat.
void OpenGens()
{
    if (!g_pNewUIGensRanking->SetGensInfo())
        return;
    g_pNewUISystem->Toggle(mu::ui::window::INTERFACE_GENSRANKING);
    PlayBuffer(SOUND_CLICK01);
}

// A character in a Gens (Duprian or Vanert): the menu has the Gens window.
bool IsInGens()
{
    return Hero != nullptr && Hero->m_byGensInfluence != mu::ui::window::CGensRanking::GENSTYPE_NONE;
}

// An unread letter or a new chat-room line, as the PC bar's Friends button shows them (its dot,
// MainFrameWindow::SyncAlerts, without the blinking): a dot on the top row's fold button and on Friends.
bool HasFriendAlert()
{
    return g_pFriendMenu->IsNewMailAlert() || g_pLetterList->CheckNoReadLetter() || g_pFriendMenu->IsNewChatAlert();
}

// The monsters' HP bars, as F8 switches them.
void ToggleHealthBars()
{
    g_pNameWindow->ToggleHealthBars();
    PlayBuffer(SOUND_CLICK01);
}

// Between the phone and the PC layout, saved as a choice of its own (Options -> Interface shows it).
void ToggleView()
{
    using UI::Mobile::ViewChoice;
    UI::Mobile::SetViewChoice(UI::Mobile::IsPhoneView() ? ViewChoice::Pc : ViewChoice::Phone);
}

// The chat line, as Enter opens it (CChatInputBox); Enter again types in it when it is open but let go of.
// A tapped Enter alone did not open it while a pad played.
void OpenChat()
{
    if (g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_CHATINPUTBOX))
        Touch::TapKey(VK_RETURN);
    else
        g_pNewUISystem->Show(mu::ui::window::INTERFACE_CHATINPUTBOX);
}

// The menu's items: windows by the default key that opens them (a tap presses the key bound now), or an action of
// their own. Their labels are menu_label_0.. in the markup.
struct MenuItem
{
    const wchar_t* const* label;
    // Pressed as a keyboard would, when the item has no action.
    int key;
    void (*action)() = nullptr;
};

const MenuItem MenuItems[] = {
    {&I18N::Game::TouchMenuInventory, 'I'},
    {&I18N::Game::TouchMenuCharacter, 'C'},
    {&I18N::Game::TouchMenuParty, 'P'},
    {&I18N::Game::TouchMenuGuild, 'G'},
    {&I18N::Game::TouchMenuFriends, 'F'},
    {&I18N::Game::TouchMenuQuests, 'T'},
    {&I18N::Game::TouchMenuMap, VK_TAB},
    {&I18N::Game::TouchMenuMove, 'M'},
    {&I18N::Game::TouchMenuBattlePass, 'X'},
    {&I18N::Game::TouchMenuDaily, 'N'},
    {&I18N::Game::TouchMenuEvents, 'O'},
    {&I18N::Game::TouchMenuHelper, 'Z'},
    {&I18N::Game::TouchMenuCommands, 'J'},
    {&I18N::Game::TouchMenuHelp, VK_F1},
    // Switches: lit while on (names_on, bars_on in the markup).
    {&I18N::Game::TouchMenuItemNames, 0, &ToggleItemNames},
    {&I18N::Game::TouchMenuLootFilter, 0, &OpenLootFilter},
    {&I18N::Game::TouchMenuHealthBars, 0, &ToggleHealthBars},
    {&I18N::Game::TouchMenuSkills, 0, &OpenPickerOnFreeButton},
    {&I18N::Game::TouchMenuView, 0, &ToggleView},
    {&I18N::Game::TouchMenuSystem, 0, &OpenSystemMenu},
    // The chat line: with a pad, its keyboard (UI/HUD/PadKeyboard) comes up for it.
    {&I18N::Game::TouchChat, 0, &OpenChat},
    // The Social panel, as its own button opens it: trade, party, whisper, duel... with a player around.
    {&I18N::Game::TouchSocial, 0, &OpenSocialPanel},
    // Its label says whether the switch is on (MenuLabel()).
    {&I18N::Game::TouchMenuPkOff, 0, &TogglePk},
    // Shown to game masters only (menu_gm in the markup).
    {&I18N::Game::TouchMenuGm, 'Y'},
    // Shown to Gens members only (menu_gens in the markup).
    {&I18N::Game::Gens, 0, &OpenGens},
};
constexpr int MenuItemCount = static_cast<int>(std::size(MenuItems));

const wchar_t* MenuLabel(int item)
{
    if (MenuItems[item].action == &TogglePk)
        return GameLogic::Touch::IsForceAttack() ? I18N::Game::TouchMenuPkOn : I18N::Game::TouchMenuPkOff;
    return *MenuItems[item].label;
}

// The Social panel's players at most, and its window buttons (the party, the guild, the friends).
constexpr int MaxSocialPlayers = 6;
constexpr int SocialActionCount = UI::Mobile::Social::ActionCount;

struct SocialWindow
{
    const wchar_t* const* label;
    int key;
};
constexpr SocialWindow SocialWindows[] = {
    {&I18N::Game::TouchMenuParty, 'P'},
    {&I18N::Game::TouchMenuGuild, 'G'},
    {&I18N::Game::TouchMenuFriends, 'F'},
};
constexpr int SocialWindowCount = static_cast<int>(std::size(SocialWindows));

// The controls' ids for Core::Input::Touch.
enum ControlId : int
{
    StickControl = 0,
    AttackControl,
    FirstSkillControl,
    PickupControl = FirstSkillControl + SkillButtons,
    AutoControl,
    // Left of Auto: the next monster by distance becomes the target.
    TargetControl,
    MenuControl,
    // The top row's Social button: it opens the Social panel.
    SocialControl,
    FirstKeyControl,
    FirstMenuItemControl = FirstKeyControl + KeyButtonCount,
    // The screen around the open menu: a tap there shuts it.
    MenuBackdropControl = FirstMenuItemControl + MenuItemCount,
    // The Skills button beside the skill buttons: it opens the skill picker.
    SkillEditControl,
    // Round 34, above Skills on a phone: turns the skill buttons to their other page (hotkeys 1-5, or 6-9 and 0).
    SkillPageControl,
    // The skill picker: the screen around it (a tap there shuts it), its panel (a tap between its
    // buttons does nothing), its buttons and the skills of the page it shows.
    PickerBackdropControl,
    PickerPanelControl,
    PickerClearControl,
    PickerDoneControl,
    PickerPrevControl,
    PickerNextControl,
    FirstPickControl,
    PickEndControl = FirstPickControl + MaxPickEntries,
    // The Social panel: the screen around it (a tap there shuts it), its panel, its Close button, the
    // players listed, the actions and the window buttons.
    SocialBackdropControl = PickEndControl,
    SocialPanelControl,
    SocialCloseControl,
    FirstSocialPlayerControl,
    FirstSocialActionControl = FirstSocialPlayerControl + MaxSocialPlayers,
    FirstSocialWindowControl = FirstSocialActionControl + SocialActionCount,
    ControlCount = FirstSocialWindowControl + SocialWindowCount,
};
static_assert(ControlCount <= Touch::MaxControls);

constexpr const char* SkillElements[SkillButtons] = {"tc_skill_0", "tc_skill_1", "tc_skill_2",
                                                     "tc_skill_3", "tc_skill_4", "tc_skill_5",
                                                     "tc_skill_6", "tc_skill_7", "tc_skill_8"};

// Numbered names, "<prefix>0" .. "<prefix><Count - 1>", made once.
template <int Count> std::array<std::string, Count> NumberedNames(std::string_view prefix)
{
    std::array<std::string, Count> names;
    for (int number = 0; number < Count; ++number)
        names[number] = std::string(prefix) + std::to_string(number);
    return names;
}

// The skill buttons' fields in the model, by slot: "skill_<slot><suffix>".
std::array<std::string, SkillButtons> SkillFieldNames(std::string_view suffix)
{
    std::array<std::string, SkillButtons> names;
    for (int slot = 0; slot < SkillButtons; ++slot)
        names[slot] = "skill_" + std::to_string(slot) + std::string(suffix);
    return names;
}
const std::array<std::string, SkillButtons> SkillIconFields = SkillFieldNames("_icon");
const std::array<std::string, SkillButtons> SkillCooldownFields = SkillFieldNames("_cooldown");
const std::array<std::string, SkillButtons> SkillSelectedFields = SkillFieldNames("_selected");
const std::array<std::string, SkillButtons> SkillEmptyFields = SkillFieldNames("_empty");
const std::array<std::string, SkillButtons> SkillNoManaFields = SkillFieldNames("_nomana");
const std::array<std::string, SkillButtons> SkillBindFields = SkillFieldNames("_bind");
const std::array<std::string, SkillButtons> SkillBuffedFields = SkillFieldNames("_buffed");

// The menu items' elements in the markup, and their label fields in the model.
const std::array<std::string, MenuItemCount> MenuItemElements = NumberedNames<MenuItemCount>("tc_menu_");
const std::array<std::string, MenuItemCount> MenuLabelFields = NumberedNames<MenuItemCount>("menu_label_");
// The potion buttons' key fields, in slot order.
constexpr const char* PotionKeyFields[Core::Input::KeyBindings::PotionSlotCount] = {
    "potion_q_key", "potion_w_key", "potion_e_key", "potion_r_key"};
// The picker's entries, in the order of the page's skills (their ids are bound, PickerEntry::id).
const std::array<std::string, MaxPickEntries> PickElements = NumberedNames<MaxPickEntries>("tc_pick_");
// The Social panel's players (bound ids, SocialEntry::id), actions and window buttons.
const std::array<std::string, MaxSocialPlayers> SocialPlayerElements = NumberedNames<MaxSocialPlayers>("tc_soc_player_");
const std::array<std::string, SocialActionCount> SocialActionElements = NumberedNames<SocialActionCount>("tc_soc_act_");
const std::array<std::string, SocialActionCount> SocialActionLabelFields =
    NumberedNames<SocialActionCount>("soc_act_label_");
const std::array<std::string, SocialActionCount> SocialActionShownFields =
    NumberedNames<SocialActionCount>("soc_act_shown_");
const std::array<std::string, SocialWindowCount> SocialWindowElements = NumberedNames<SocialWindowCount>("tc_soc_win_");
const std::array<std::string, SocialWindowCount> SocialWindowLabelFields =
    NumberedNames<SocialWindowCount>("soc_win_label_");

// Each control's element in touch_controls.rml.
const char* ControlElement(int control)
{
    switch (control)
    {
    case StickControl:
        return "tc_stick";
    case AttackControl:
        return "tc_attack";
    case PickupControl:
        return "tc_pickup";
    case AutoControl:
        return "tc_auto";
    case TargetControl:
        return "tc_target";
    case MenuControl:
        return "tc_menu";
    case SocialControl:
        return "tc_social";
    case SocialBackdropControl:
        return "tc_social_backdrop";
    case SocialPanelControl:
        return "tc_social_panel";
    case SocialCloseControl:
        return "tc_soc_close";
    case MenuBackdropControl:
        return "tc_menu_backdrop";
    case SkillEditControl:
        return "tc_skill_edit";
    case SkillPageControl:
        return "tc_skill_page";
    case PickerBackdropControl:
        return "tc_picker_backdrop";
    case PickerPanelControl:
        return "tc_picker";
    case PickerClearControl:
        return "tc_pick_clear";
    case PickerDoneControl:
        return "tc_pick_done";
    case PickerPrevControl:
        return "tc_pick_prev";
    case PickerNextControl:
        return "tc_pick_next";
    default:
        break;
    }
    if (control >= FirstSkillControl && control < FirstSkillControl + SkillButtons)
        return SkillElements[control - FirstSkillControl];
    if (control >= FirstKeyControl && control < FirstMenuItemControl)
        return KeyButtons[control - FirstKeyControl].element;
    if (control >= FirstSocialWindowControl)
        return SocialWindowElements[control - FirstSocialWindowControl].c_str();
    if (control >= FirstSocialActionControl)
        return SocialActionElements[control - FirstSocialActionControl].c_str();
    if (control >= FirstSocialPlayerControl)
        return SocialPlayerElements[control - FirstSocialPlayerControl].c_str();
    if (control >= FirstPickControl)
        return PickElements[control - FirstPickControl].c_str();
    return MenuItemElements[control - FirstMenuItemControl].c_str();
}

// How far outside its box a finger still presses a button, in finger units (UI::Mobile::TouchUnit,
// the unit touch_controls.rcss sizes the controls in): a thumb is wider than its aim.
constexpr float TouchSlopUnits = 6.f;
// The knob goes no further from the stick's centre than this, in finger units; a finger further out
// drags the centre along.
constexpr float StickReachUnits = 48.f;
// A finger closer than this to the stick's centre, in finger units, does not walk.
constexpr float StickDeadZoneUnits = 10.f;

// Documents over the controls that still leave them the finger, as they only show text: the chat's
// log lies over the joystick's corner, the scrolling notice's band across the top row.
constexpr std::string_view PassThroughDocuments[] = {"chat_log.rml", "slide_notice.rml"};
// The chat's log keeps the finger while its frame is shown (the chat open on its history): a drag there
// scrolls the history and a tap whispers to a line's sender (chat_log.rcss).
constexpr std::string_view ChatLogDocument = "chat_log.rml";

// How long a skill picked in the skill list waits for a tap on a skill button to go on.
constexpr auto BindWindow = std::chrono::seconds(8);

// The gap between the skill picker's entries, in finger units: touch_controls.rcss's #tc_pick_grid.
constexpr float PickGapUnits = 6.f;
// How far outside its box a finger still presses a button of the picker's panel, in finger units:
// less than elsewhere, the panel's buttons lie close to its entries.
constexpr float PickSlopUnits = 3.f;

// One finger unit as the panels (the menu, the skill picker, the Social panel) are drawn: below 100 %
// the phone's HUD draws them 100 / percent times larger (touch_controls.rcss, mobile-hud, body.size-60 ..
// size-90), as at 100 %; a PC's touch screen or pad row keeps the controls' own sizes.
float PanelUnitPixels()
{
    const int percent = UI::Mobile::TouchUnit::GetPercent();
    const bool compensated = UI::Mobile::ReplacesPcHud() &&
                             (percent == 60 || percent == 70 || percent == 80 || percent == 90);
    return UI::Mobile::TouchUnit::Pixels() * (compensated ? 100.f / static_cast<float>(percent) : 1.f);
}

// A skill the picker offers.
struct PickerEntry
{
    // The entry's element: tc_pick_<n>, n its place on the page.
    Rml::String id;
    Rml::String icon;
    Rml::String name;
    // What a cast costs (mana, AG) as the tooltip says it; empty for none (a pet command).
    Rml::String cost;
    // On one of the five skill buttons; on the one being set.
    bool onButton = false;
    bool here = false;

    bool operator==(const PickerEntry&) const = default;
};

// A player the Social panel lists.
struct SocialEntry
{
    // The entry's element: tc_soc_player_<n>.
    Rml::String id;
    Rml::String name;
    Rml::String guild;
    // The one the actions go to.
    bool chosen = false;

    bool operator==(const SocialEntry&) const = default;
};

struct ControlsModel
{
    UI::HUD::PadGlyphs::Model glyphs;
    bool stickActive = false;
    // Window pixels: the stick's centre where the finger landed, and the knob's offset from it.
    float stickX = 0.f;
    float stickY = 0.f;
    float knobX = 0.f;
    float knobY = 0.f;
    std::array<Rml::String, SkillButtons> skillIcons{"none", "none", "none", "none", "none",
                                                     "none", "none", "none", "none"};
    std::array<float, SkillButtons> skillCooldowns{};
    std::array<bool, SkillButtons> skillSelected{};
    std::array<bool, SkillButtons> skillEmpty{true, true, true, true, true, true, true, true, true};
    // The pad's sixth to ninth buttons (RT + B, RB + X, Y, B) are in play: a pad alone, the lower
    // hotkey set (ActiveSlots).
    bool sixthShown = false;
    std::array<bool, SkillButtons> skillNoMana{};
    // The button's buff is still on the one it goes to: a thin ring, and holding the button does not
    // cast it again (GameLogic::Touch::HotKeyBuffRuns).
    std::array<bool, SkillButtons> skillBuffed{};
    // The buttons a skill picked in the skill list can go on: the one chosen, else all for a while.
    std::array<bool, SkillButtons> skillBind{};
    bool hintShown = false;
    Rml::String bindHint;
    bool helperOn = false;
    // No other monster near to switch to: the Target button dims.
    bool targetNone = true;
    bool menuOpen = false;
    // The PK switch on: the attack button reads PK and the menu's switch is lit.
    bool pkOn = false;
    // The drops' names and the monsters' HP bars are shown (the menu's switches).
    bool namesOn = false;
    bool barsOn = false;
    // A game master's character: the menu has the GM panel.
    bool gmMenu = false;
    // A character in a Gens: the menu has the Gens window.
    bool gensMenu = false;
    // An unread letter or a new chat-room line: a dot on the fold button and on Friends.
    bool mailAlert = false;
    // The menu's View switch: not on a phone or tablet, which always plays the phone layout.
    bool viewMenu = !UI::Mobile::IsHandheld();
    // The top row's buttons shown; folded, only its first button stays (config.ini [UI] TouchTopRow).
    bool quickOpen = false;
    // The player's Button size in percent: the body's class size-60 .. size-90 keeps the labels as large
    // on the screen as at 100 % (touch_controls.rcss).
    int sizePercent = 100;
    Rml::String attackLabel;
    Rml::String pickupLabel;
    // The quick equip offer (UI/Inventory/QuickEquip): its chip, its line and the chip's button text.
    bool offerShown = false;
    Rml::String offerText;
    Rml::String offerDoLabel;
    Rml::String autoLabel;
    Rml::String targetLabel;
    Rml::String namesLabel;
    Rml::String menuLabel;
    Rml::String chatLabel;
    Rml::String backLabel;
    std::array<Rml::String, MenuItemCount> menuLabels;
    // A gamepad in use: its buttons' glyphs show on the controls, and the menu's highlighted item
    // (-1 none) with its legend.
    bool pad = false;
    // The pad's right trigger is held: its face buttons cast the skill buttons 4 to 6, shown in the
    // places of the first ones.
    bool padAlt = false;
    // The pad's right bumper is held: its face buttons cast the skill buttons 7 to 9, shown there too.
    bool padThird = false;
    // The left bumper and trigger drink E and R: RT held (with the RT toggle the skills' page may stay
    // up while the potions are back on Q and W).
    bool padPotionAlt = false;
    // Fingers drive the controls: the joystick's area shows.
    bool fingers = false;
    // The pad's hero hub is open on its Skills tab: the picker sits under the hub's tabs.
    bool underHub = false;
    // The full-screen map is open in the phone view, under the controls: only the top row and the
    // joystick stay over it (touch_controls.rcss, body.over-map).
    bool overMap = false;
    int menuFocus = -1;
    Rml::String padOpenLabel;
    Rml::String padCloseLabel;
    // The skill picker: open, the skill button being set (lit on the arc), the page of skills shown,
    // and the pad's highlight (its element's id, empty for none).
    bool pickerOpen = false;
    int pickerSlot = 0;
    std::vector<PickerEntry> pickerEntries;
    bool pickerNoSkills = false;
    // The hero knows no skill yet (a new character): the skill buttons and Skills hide, five plain
    // pluses with nothing to put on them only take room.
    bool noSkills = false;
    bool pickerCanClear = false;
    bool pickerPages = false;
    Rml::String pickerPage;
    Rml::String pickerHint;
    Rml::String pickerTip;
    Rml::String pickerFocus;
    Rml::String pickerTitle;
    Rml::String pickerClearLabel;
    Rml::String pickerDoneLabel;
    Rml::String pickerNoSkillsLabel;
    Rml::String padChooseLabel;
    Rml::String skillsLabel;
    // Round 34: the page the skill buttons show, on the page button ("1-5" or "6-0").
    Rml::String skillPageLabel;
    // Round 34: a finger's tap on Attack would talk to an NPC now (UI/HUD/TouchTalk): it reads so.
    bool attackTalks = false;
    // Round 34: the spare potions E and R stand beside Q and W, the hero frame leaving no room above them
    // (UI::Mobile::SpareRowFitsAbove).
    bool potionsBeside = false;
    // The Social panel: open, the players around, the hint over the actions, the actions offered (off
    // with no player chosen), the window buttons, and the pad's highlight (its element's id).
    bool socialOpen = false;
    std::vector<SocialEntry> socialPlayers;
    bool socialNone = false;
    bool socialNoChoice = true;
    Rml::String socialLabel;
    Rml::String socialTitle;
    Rml::String socialHint;
    Rml::String socialCloseLabel;
    Rml::String socialWindowsLabel;
    std::array<Rml::String, SocialActionCount> socialActionLabels;
    std::array<bool, SocialActionCount> socialActionShown{};
    std::array<Rml::String, SocialWindowCount> socialWindowLabels;
    Rml::String socialFocus;
    // The keys the potion buttons show: the keys bound to potion slots 1-4 (Q, W, E, R by default).
    std::array<Rml::String, Core::Input::KeyBindings::PotionSlotCount> potionKeys{"Q", "W", "E", "R"};
    // The bindings' revision the potion keys were made from.
    unsigned potionKeysRevision = 0;
    // What the bind hint was made from: its language text, and for a pad's line the glyphs' kind and
    // the button layout (made again only when one changed).
    struct BindHintKey
    {
        const wchar_t* text = nullptr;
        bool named = false;
        int padKind = -1;
        int padLayout = -1;
        bool operator==(const BindHintKey&) const = default;
    };
    std::optional<BindHintKey> bindHintKey;
    // The phone view's hero frame.
    UI::Mobile::HeroFrame::Model hero;
};

void BindModel(Rml::DataModelConstructor& c, ControlsModel& model)
{
    c.Bind("stick_active", &model.stickActive);
    c.Bind("stick_x", &model.stickX);
    c.Bind("stick_y", &model.stickY);
    c.Bind("knob_x", &model.knobX);
    c.Bind("knob_y", &model.knobY);
    for (int slot = 0; slot < SkillButtons; ++slot)
    {
        c.Bind(SkillIconFields[slot], &model.skillIcons[slot]);
        c.Bind(SkillCooldownFields[slot], &model.skillCooldowns[slot]);
        c.Bind(SkillSelectedFields[slot], &model.skillSelected[slot]);
        c.Bind(SkillEmptyFields[slot], &model.skillEmpty[slot]);
        c.Bind(SkillNoManaFields[slot], &model.skillNoMana[slot]);
        c.Bind(SkillBindFields[slot], &model.skillBind[slot]);
        c.Bind(SkillBuffedFields[slot], &model.skillBuffed[slot]);
    }
    c.Bind("skill_5_shown", &model.sixthShown);
    c.Bind("hint_shown", &model.hintShown);
    c.Bind("bind_hint", &model.bindHint);
    c.Bind("helper_on", &model.helperOn);
    c.Bind("target_none", &model.targetNone);
    c.Bind("menu_open", &model.menuOpen);
    c.Bind("pk_on", &model.pkOn);
    c.Bind("names_on", &model.namesOn);
    c.Bind("bars_on", &model.barsOn);
    c.Bind("menu_gm", &model.gmMenu);
    c.Bind("menu_gens", &model.gensMenu);
    c.Bind("mail_alert", &model.mailAlert);
    c.Bind("menu_view", &model.viewMenu);
    c.Bind("quick_open", &model.quickOpen);
    c.Bind("size_pct", &model.sizePercent);
    c.Bind("attack_label", &model.attackLabel);
    c.Bind("pickup_label", &model.pickupLabel);
    c.Bind("offer_shown", &model.offerShown);
    c.Bind("offer_text", &model.offerText);
    c.Bind("offer_do_label", &model.offerDoLabel);
    c.Bind("auto_label", &model.autoLabel);
    c.Bind("target_label", &model.targetLabel);
    c.Bind("names_label", &model.namesLabel);
    c.Bind("menu_label", &model.menuLabel);
    c.Bind("chat_label", &model.chatLabel);
    c.Bind("back_label", &model.backLabel);
    for (int item = 0; item < MenuItemCount; ++item)
        c.Bind(MenuLabelFields[item], &model.menuLabels[item]);
    c.Bind("pad", &model.pad);
    UI::HUD::PadGlyphs::Bind(c, model.glyphs);
    c.Bind("pad_alt", &model.padAlt);
    c.Bind("pad_third", &model.padThird);
    c.Bind("pad_potion_alt", &model.padPotionAlt);
    c.Bind("under_hub", &model.underHub);
    c.Bind("over_map", &model.overMap);
    c.Bind("fingers", &model.fingers);
    c.Bind("menu_focus", &model.menuFocus);
    c.Bind("pad_open_label", &model.padOpenLabel);
    c.Bind("pad_close_label", &model.padCloseLabel);

    auto entry = c.RegisterStruct<PickerEntry>();
    entry.RegisterMember("id", &PickerEntry::id);
    entry.RegisterMember("icon", &PickerEntry::icon);
    entry.RegisterMember("name", &PickerEntry::name);
    entry.RegisterMember("cost", &PickerEntry::cost);
    entry.RegisterMember("on_button", &PickerEntry::onButton);
    entry.RegisterMember("here", &PickerEntry::here);
    c.RegisterArray<std::vector<PickerEntry>>();
    c.Bind("picker_open", &model.pickerOpen);
    c.Bind("picker_slot", &model.pickerSlot);
    c.Bind("picker_entries", &model.pickerEntries);
    c.Bind("picker_no_skills", &model.pickerNoSkills);
    c.Bind("no_skills", &model.noSkills);
    c.Bind("picker_can_clear", &model.pickerCanClear);
    c.Bind("picker_pages", &model.pickerPages);
    c.Bind("picker_page", &model.pickerPage);
    c.Bind("picker_hint", &model.pickerHint);
    c.Bind("picker_tip", &model.pickerTip);
    c.Bind("picker_focus", &model.pickerFocus);
    c.Bind("picker_title", &model.pickerTitle);
    c.Bind("picker_clear_label", &model.pickerClearLabel);
    c.Bind("picker_done_label", &model.pickerDoneLabel);
    c.Bind("picker_no_skills_label", &model.pickerNoSkillsLabel);
    c.Bind("pad_choose_label", &model.padChooseLabel);
    c.Bind("skills_label", &model.skillsLabel);
    c.Bind("skill_page_label", &model.skillPageLabel);
    c.Bind("attack_talks", &model.attackTalks);
    c.Bind("potions_beside", &model.potionsBeside);

    auto social = c.RegisterStruct<SocialEntry>();
    social.RegisterMember("id", &SocialEntry::id);
    social.RegisterMember("name", &SocialEntry::name);
    social.RegisterMember("guild", &SocialEntry::guild);
    social.RegisterMember("chosen", &SocialEntry::chosen);
    c.RegisterArray<std::vector<SocialEntry>>();
    c.Bind("social_open", &model.socialOpen);
    c.Bind("social_players", &model.socialPlayers);
    c.Bind("social_none", &model.socialNone);
    c.Bind("social_no_choice", &model.socialNoChoice);
    c.Bind("social_label", &model.socialLabel);
    c.Bind("social_title", &model.socialTitle);
    c.Bind("social_hint", &model.socialHint);
    c.Bind("social_close_label", &model.socialCloseLabel);
    c.Bind("social_windows_label", &model.socialWindowsLabel);
    for (int action = 0; action < SocialActionCount; ++action)
    {
        c.Bind(SocialActionLabelFields[action], &model.socialActionLabels[action]);
        c.Bind(SocialActionShownFields[action], &model.socialActionShown[action]);
    }
    for (int window = 0; window < SocialWindowCount; ++window)
        c.Bind(SocialWindowLabelFields[window], &model.socialWindowLabels[window]);
    c.Bind("social_focus", &model.socialFocus);
    for (int slot = 0; slot < Core::Input::KeyBindings::PotionSlotCount; ++slot)
        c.Bind(PotionKeyFields[slot], &model.potionKeys[slot]);
    UI::Mobile::HeroFrame::Bind(c, model.hero);
}

// Under every window and the HUD's bar, over the world's labels (RmlStackingOrder.cpp); shown
// without focus, so an open chat field keeps it.
UI::RmlBridge::ThemedView<ControlsModel> g_View{
    "touch_controls", BindModel, {{"Data/Interface/RmlUi/touch_controls.rml"}}};

using ControlBox = UI::Mobile::TouchTarget::Box;

std::array<ControlBox, ControlCount> g_boxes{};
// Each control's press counter when last read: a press since shows as a difference.
std::array<std::uint32_t, ControlCount> g_seenPresses{};
bool g_shown = false;

// What a gamepad holds on the controls (UI/HUD/GamepadControls), beside the fingers: a control is
// held while a finger or the pad holds it, and pressed by either.
struct PadPresses
{
    std::array<bool, ControlCount> held{};
    std::array<std::uint32_t, ControlCount> presses{};
    std::array<std::uint32_t, ControlCount> seen{};
};
PadPresses g_pad;

// Putting a skill on a button from the game's own skill list, as the PC layout's bar opens it (the
// skill picker below is the touch controls' own way): while the list is open, a tap on a button and
// then a skill puts the skill there; a skill picked first goes on the next button tapped.
struct SkillBinding
{
    // The skill list's pick count when last read (none yet on entering the world).
    std::optional<int> picksSeen;
    // The button the next skill picked goes on, or -1.
    int pendingSlot = -1;
    // Until when a skill picked with no button chosen waits for a tap on one.
    std::chrono::steady_clock::time_point until{};
    // The buttons whose finger has just put a skill there: they cast nothing until it lifts.
    std::array<bool, SkillButtons> noCast{};
};
SkillBinding g_binding;

// The skill picker (Menu -> Skills, the Skills button, a tap on an empty skill button): a panel of the
// character's skills left of the skill buttons, which stay lit over the dimmed screen. A tap on a button
// chooses it, a tap on a skill puts the skill there (one already on another button swaps with it) and
// chooses the next empty button.
struct SkillPicker
{
    // The skills of the page shown, by entry: what a tap on an entry puts on the button.
    std::array<int, MaxPickEntries> shown{};
    int shownCount = 0;
    int page = 0;
    // How many entries a page holds, as the grid was last laid out.
    int perPage = MaxPickEntries;
    // The page turns to the chosen button's skill (on opening, and as a button is chosen), until the
    // player turns it.
    bool pageFollowsSlot = true;
    // The pad's highlight: a control, or none.
    int focus = Touch::NoControl;
    // The skills' names, looked up once a showing.
    std::map<int, std::wstring> names;
    // And their costs, the same.
    std::map<int, Rml::String> costs;
};
SkillPicker g_picker;

// A tap on an action button owes its action until it went off (UI/Mobile/FollowThrough).
UI::Mobile::FollowThrough g_follow;
// Whether the joystick (or the pad's stick) walked last frame: a walk it starts takes over from a
// tapped action.
bool g_wasSteering = false;
// Touch::Resets() as last seen.
std::uint32_t g_touchResetsSeen = 0;
// When each action button was last pressed: of the buttons held, the newest press gets the turn.
std::array<double, ControlCount> g_pressedAt{};
// Whether the skill buttons stand for hotkeys 6-9 and 0 (ChooseUpperSet).
bool g_upperSet = false;
// Whether a dialog was up last frame, and whether the finger's pointer is still to leave the window
// once the finger is up: a dialog went, or a window asked (RestPointerOnLift).
bool g_dialogWasOpen = false;
bool g_restOnLift = false;
// The window that covered the resting pointer last frame, and the documents shown then: a window that
// opens under the pointer (an NPC's, after the tap on the NPC) is one not shown the frame before. Until
// a first frame was seen (g_coverSeen) every shown document would look new, so that frame only looks.
Rml::ElementDocument* g_lastCover = nullptr;
std::vector<Rml::ElementDocument*> g_shownLastFrame;
std::vector<Rml::ElementDocument*> g_shownNow;
bool g_coverSeen = false;
// Whether this frame shows another set of documents than the last (a window opened or shut): the boxes
// are measured at once then (round 29).
bool g_windowsChanged = false;

bool Inside(const ControlBox& box, float x, float y, float slop)
{
    return box.shown && x >= box.left - slop && x <= box.right + slop && y >= box.top - slop && y <= box.bottom + slop;
}

// Of `controls`, in order of preference, the one a finger at (x, y) is on: one it lands inside, else
// the closest within `slop` (UI/Mobile/TouchTarget).
template <size_t Count> int ClosestControl(const std::array<int, Count>& controls, float x, float y, float slop)
{
    std::array<ControlBox, Count> boxes;
    for (size_t i = 0; i < Count; ++i)
        boxes[i] = g_boxes[controls[i]];
    const int index = UI::Mobile::TouchTarget::Closest(boxes, x, y, slop);
    return index == UI::Mobile::TouchTarget::NoBox ? Touch::NoControl : controls[index];
}

// The controls from `first` to `last`, both in, in that order (`last` may come before `first`).
template <int First, int Last> constexpr auto ControlRange()
{
    constexpr int step = First <= Last ? 1 : -1;
    std::array<int, (Last - First) * step + 1> controls{};
    for (int i = 0; i < static_cast<int>(controls.size()); ++i)
        controls[i] = First + i * step;
    return controls;
}

// The control of a key button, by its element's id; -1 for none.
constexpr int KeyButtonControl(std::string_view element)
{
    for (int i = 0; i < KeyButtonCount; ++i)
    {
        if (element == KeyButtons[i].element)
            return FirstKeyControl + i;
    }
    return -1;
}
constexpr int OfferControl = KeyButtonControl("tc_offer");
static_assert(OfferControl >= 0);

// `controls` with the quick equip chip moved to the end: on a phone it lies over the skill arc's top for
// ten seconds, and a finger on a skill button under it casts the skill.
template <size_t Count> constexpr std::array<int, Count> WithOfferLast(const std::array<int, Count>& controls)
{
    std::array<int, Count> ordered{};
    size_t next = 0;
    for (const int control : controls)
    {
        if (control != OfferControl)
            ordered[next++] = control;
    }
    if (next < Count)
        ordered[next] = OfferControl;
    return ordered;
}

std::string_view FileName(const Rml::String& url)
{
    const std::string_view path(url);
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

// The depth the controls lie at with no panel of theirs open: under the windows (RmlStackingOrder.cpp).
float RestDepth()
{
    return UI::RmlBridge::StackingDepthForDocument(DocumentName).value_or(0.f);
}

// The depth a document is drawn at now: its z-index, which differs from the table's for a few (the
// phone view's HUD overlays, these controls while their menu is open).
std::optional<float> CurrentDepth(Rml::ElementDocument* document)
{
    const Rml::Property* depth = document->GetLocalProperty(Rml::PropertyId::ZIndex);
    if (depth != nullptr && depth->unit == Rml::Unit::NUMBER)
        return depth->Get<float>();
    return UI::RmlBridge::StackingDepthForDocument(FileName(document->GetSourceURL()));
}

// Whether a document is the chat's log with its frame shown.
bool IsFramedChatLog(Rml::ElementDocument* document, std::string_view name)
{
    // The rule that lets its lines take the finger is the phone HUD's alone (chat_log.rcss).
    if (name != ChatLogDocument || !UI::Mobile::ReplacesPcHud())
        return false;
    const Rml::Element* panel = document->GetElementById("panel");
    return panel != nullptr && panel->IsClassSet("framed");
}

// Whether a document is drawn over the controls lying at `ownDepth` and keeps the fingers it covers
// (all but the pass-through ones).
bool IsDrawnOverAt(Rml::ElementDocument* owner, Rml::ElementDocument* controls, std::optional<float> ownDepth)
{
    if (owner == nullptr || owner == controls)
        return false;
    const std::string_view name = FileName(owner->GetSourceURL());
    for (const std::string_view passThrough : PassThroughDocuments)
    {
        if (name == passThrough && !IsFramedChatLog(owner, name))
            return false;
    }
    const std::optional<float> depth = CurrentDepth(owner);
    return !depth || !ownDepth || *depth > *ownDepth;
}

// Whether a document is drawn over the controls where they lie now.
bool IsDrawnOver(Rml::ElementDocument* owner, Rml::ElementDocument* controls)
{
    return IsDrawnOverAt(owner, controls, CurrentDepth(controls));
}

// Whether the element a finger landed on is a window over the controls (a document drawn above
// them, but for its empty body): that window takes the finger.
bool IsWindowOver(Rml::Element* hit, Rml::ElementDocument* controls)
{
    if (hit == nullptr)
        return false;
    Rml::ElementDocument* owner = hit->GetOwnerDocument();
    return hit != owner && IsDrawnOver(owner, controls);
}

// Whether a window a workspace slot placed covers the point. Such a panel may take no pointer
// events (the inventory's item grid is clicked by its native code), so RmlUi's hit test looks
// through it to the controls below. A panel marked "touch-through" (an event's timer or score
// frame, which takes no taps) leaves the point to the controls.
Rml::ElementDocument* PlacedWindowAtDepth(Rml::Context* context, Rml::ElementDocument* controls, Rml::Vector2f point,
                                          std::optional<float> controlsDepth)
{
    for (int index = 0; index < context->GetNumDocuments(); ++index)
    {
        Rml::ElementDocument* other = context->GetDocument(index);
        if (other == nullptr || !other->IsVisible() || !IsDrawnOverAt(other, controls, controlsDepth))
            continue;
        for (const char* rootId : {"panel", "content_root"})
        {
            Rml::Element* root = other->GetElementById(rootId);
            if (root != nullptr && root->IsClassSet("slot-placed") && !root->IsClassSet("touch-through") &&
                UI::RmlBridge::IsPointWithin(root, point))
                return other;
        }
    }
    return nullptr;
}

Rml::ElementDocument* PlacedWindowAt(Rml::Context* context, Rml::ElementDocument* controls, Rml::Vector2f point)
{
    return PlacedWindowAtDepth(context, controls, point, CurrentDepth(controls));
}

bool IsPlacedWindowAt(Rml::Context* context, Rml::ElementDocument* controls, Rml::Vector2f point)
{
    return PlacedWindowAt(context, controls, point) != nullptr;
}

// The window over the controls at `point` (the one a finger landing there would go to), else null.
Rml::ElementDocument* WindowOverAt(Rml::Context* context, Rml::ElementDocument* controls, Rml::Vector2f point)
{
    Rml::Element* hit = context->GetElementAtPoint(point);
    if (IsWindowOver(hit, controls))
        return hit->GetOwnerDocument();
    return PlacedWindowAt(context, controls, point);
}

// While the menu is open only it takes fingers: its items, the menu button that shuts it, and the
// screen around it, which shuts it too (a tap meant to close it walks nowhere).
int MenuHitTest(float x, float y, float slop)
{
    static constexpr auto Items = ControlRange<FirstMenuItemControl, FirstMenuItemControl + MenuItemCount - 1>();
    // The items are drawn as the panel is (PanelUnitPixels()); the Menu button as the other buttons.
    const float itemSlop = TouchSlopUnits * PanelUnitPixels();
    if (const int item = ClosestControl(Items, x, y, itemSlop); item != Touch::NoControl)
        return item;
    if (Inside(g_boxes[MenuControl], x, y, slop))
        return MenuControl;
    return Inside(g_boxes[MenuBackdropControl], x, y, 0.f) ? MenuBackdropControl : Touch::NoControl;
}

// While the skill picker is open only it takes fingers: its skills and buttons, its panel around them,
// the skill buttons it sets, and the screen around, which shuts it.
int PickerHitTest(float x, float y, float slop)
{
    for (int control = FirstPickControl; control < PickEndControl; ++control)
    {
        if (Inside(g_boxes[control], x, y, 0.f))
            return control;
    }
    const float panelSlop = PickSlopUnits * PanelUnitPixels();
    for (const int control : {PickerDoneControl, PickerClearControl, PickerPrevControl, PickerNextControl})
    {
        if (Inside(g_boxes[control], x, y, panelSlop))
            return control;
    }
    if (Inside(g_boxes[PickerPanelControl], x, y, 0.f))
        return PickerPanelControl;
    static constexpr auto Skills = ControlRange<FirstSkillControl, FirstSkillControl + SkillButtons - 1>();
    if (const int skill = ClosestControl(Skills, x, y, slop); skill != Touch::NoControl)
        return skill;
    return Inside(g_boxes[PickerBackdropControl], x, y, 0.f) ? PickerBackdropControl : Touch::NoControl;
}

// While the Social panel is open only it takes fingers: its players, actions and buttons, its panel
// around them, the Social button that shuts it, and the screen around, which shuts it.
int SocialHitTest(float x, float y, float slop)
{
    const float panelSlop = PickSlopUnits * PanelUnitPixels();
    for (const float margin : {0.f, panelSlop})
    {
        for (int control = SocialCloseControl; control < ControlCount; ++control)
        {
            if (Inside(g_boxes[control], x, y, margin))
                return control;
        }
    }
    if (Inside(g_boxes[SocialPanelControl], x, y, 0.f))
        return SocialPanelControl;
    if (Inside(g_boxes[SocialControl], x, y, slop))
        return SocialControl;
    return Inside(g_boxes[SocialBackdropControl], x, y, 0.f) ? SocialBackdropControl : Touch::NoControl;
}

// The fighting buttons a held finger slides between: Attack, the skills and Pick up.
bool SlidesBetween(int control)
{
    return control == AttackControl || control == PickupControl
           || (control >= FirstSkillControl && control < FirstSkillControl + SkillButtons);
}

void EnsureBoxes();

// Which control a finger landing at a window pixel belongs to.
int HitTest(float x, float y)
{
    Rml::ElementDocument* document = g_View.Document();
    Rml::Context* context = RmlUiRuntime::Instance().GetContext();
    if (!g_shown || document == nullptr || context == nullptr)
        return Touch::NoControl;
    EnsureBoxes();
    const Rml::Vector2f point(x, y);
    if (IsWindowOver(context->GetElementAtPoint(point), document) || IsPlacedWindowAt(context, document, point))
        return Touch::NoControl;

    const float slop = TouchSlopUnits * UI::Mobile::TouchUnit::Pixels();
    if (g_View.GetModel().pickerOpen)
        return PickerHitTest(x, y, slop);
    if (g_View.GetModel().socialOpen)
        return SocialHitTest(x, y, slop);
    if (g_View.GetModel().menuOpen)
        return MenuHitTest(x, y, slop);
    // The hero frame (the last key button) takes a finger inside it only: one beside it goes to the
    // world, as before the frame was a button.
    constexpr int HeroControl = FirstMenuItemControl - 1;
    static_assert(std::string_view(KeyButtons[KeyButtonCount - 1].element) == "tc_hero");
    if (Inside(g_boxes[HeroControl], x, y, 0.f))
        return HeroControl;
    // The buttons before the joystick's area, which they stand in. The Skills button takes a finger
    // inside it, but a thumb between it and the skill buttons it lies beside casts; the page button
    // above it the same.
    static constexpr auto Buttons = WithOfferLast(ControlRange<HeroControl - 1, AttackControl>());
    static_assert(Buttons.back() == OfferControl);
    for (const float margin : {0.f, slop})
    {
        if (const int button = ClosestControl(Buttons, x, y, margin); button != Touch::NoControl)
            return button;
        for (const int beside : {SkillEditControl, SkillPageControl})
        {
            if (Inside(g_boxes[beside], x, y, margin))
                return beside;
        }
    }
    return Inside(g_boxes[StickControl], x, y, 0.f) ? StickControl : Touch::NoControl;
}

// The controls' elements found once, by their ids (pointers to strings that last): a search through
// the whole document for each of them, every frame, was a good part of the controls' own time. An element
// destroyed (a panel shut, the theme's document built anew) leaves its pointer empty, and is looked
// for again.
std::unordered_map<const char*, Rml::ObserverPtr<Rml::Element>> g_elements;

Rml::Element* FindElement(Rml::ElementDocument* document, const char* id)
{
    if (document == nullptr)
        return nullptr;
    Rml::ObserverPtr<Rml::Element>& kept = g_elements[id];
    // The picker's and the Social panel's entries take their ids from the data: an element kept may
    // have been given another.
    if (Rml::Element* element = kept.get();
        element != nullptr && element->GetOwnerDocument() == document && element->GetId() == id)
        return element;
    Rml::Element* element = document->GetElementById(id);
    kept = element != nullptr ? element->GetObserverPtr() : Rml::ObserverPtr<Rml::Element>{};
    return element;
}

// A control a window hides keeps hidden under this class (touch_controls.rcss) while a panel is open
// (SyncUnderWindow).
constexpr const char* UnderWindowClass = "under-window";

// Whether an element is laid out on the screen: shown, or hidden only by UnderWindowClass. Such a control
// keeps its box, so the HUD pieces placed beside the controls (FollowNeighbours) stay where they are; it
// takes no finger, as only the open panel's hit test runs then.
bool IsLaidOut(Rml::Element* element)
{
    for (Rml::Element* node = element; node != nullptr; node = node->GetParentNode())
    {
        if (node->IsVisible())
            continue;
        const bool displayed = node->GetComputedValues().display() != Rml::Style::Display::None;
        if (!displayed || !node->IsClassSet(UnderWindowClass))
            return false;
    }
    return true;
}

ControlBox BoxOf(Rml::ElementDocument* document, const char* id)
{
    Rml::Element* element = FindElement(document, id);
    if (element == nullptr || !IsLaidOut(element))
        return ControlBox{};
    const Rml::Vector2f offset = element->GetAbsoluteOffset(Rml::BoxArea::Border);
    const Rml::Vector2f size = element->GetBox().GetSize(Rml::BoxArea::Border);
    return ControlBox{true, offset.x, offset.y, offset.x + size.x, offset.y + size.y};
}

void MeasureBoxes()
{
    Rml::ElementDocument* document = g_View.Document();
    const ControlsModel& model = g_View.GetModel();
    for (int control = 0; control < ControlCount; ++control)
    {
        // The menu, the picker and the Social panel are not in the document while shut (data-if): no
        // search for their eighty pieces through the whole of it every frame.
        const bool menuPiece = control >= FirstMenuItemControl && control <= MenuBackdropControl;
        const bool pickerPiece = control >= PickerBackdropControl && control < PickEndControl;
        const bool socialPiece = control >= SocialBackdropControl;
        const bool shut = (menuPiece && !model.menuOpen) || (pickerPiece && !model.pickerOpen) ||
                          (socialPiece && !model.socialOpen);
        g_boxes[control] = shut ? ControlBox{} : BoxOf(document, ControlElement(control));
    }
    if (!model.pickerOpen)
        return;

    // A picker entry the grid cuts off (a page laid out before the grid was measured) takes no finger.
    const ControlBox grid = BoxOf(document, "tc_pick_grid");
    for (int control = FirstPickControl; control < PickEndControl; ++control)
    {
        ControlBox& box = g_boxes[control];
        if (box.shown && (!grid.shown || box.right > grid.right + 1.f || box.bottom > grid.bottom + 1.f))
            box.shown = false;
    }
}

// The phone's HUD pieces in other documents (the buffs, the pets' frames, the system messages, the
// skill list) go beside the controls as this frame lays them out.
void FollowNeighbours(Rml::ElementDocument* document)
{
    if (!UI::Mobile::ReplacesPcHud())
    {
        UI::Mobile::PhoneHudLayout::Release();
        return;
    }
    const ControlBox topRow = BoxOf(document, "tc_quick");
    const ControlBox hero = BoxOf(document, "tc_hero");
    if (!topRow.shown || !hero.shown)
        return;
    const float screenWidth = document->GetBox().GetSize(Rml::BoxArea::Border).x;
    const float screenHeight = document->GetBox().GetSize(Rml::BoxArea::Border).y;

    UI::Mobile::PhoneHudLayout::Edges edges;
    edges.topRowBottom = topRow.bottom;
    edges.topRowRight = topRow.right;
    // Folded, the row is only its first button: the world labels show beside it.
    if (!g_View.GetModel().quickOpen)
        edges.topRowBand = BoxOf(document, "tc_quick_toggle");
    edges.heroLeft = hero.left;
    edges.heroRight = hero.right;
    edges.heroBottom = hero.bottom;
    edges.potionsTop = screenHeight;
    edges.potionsRight = hero.left;
    // Q and W, and on a phone E and R while they show (round 34): above Q and W, or beside them.
    for (const char* potion : {"tc_potion_q", "tc_potion_w", "tc_potion_e", "tc_potion_r"})
    {
        const ControlBox box = BoxOf(document, potion);
        if (!box.shown)
            continue;
        edges.KeepClearOf(box);
        edges.potionsTop = std::min(edges.potionsTop, box.top);
        edges.potionsRight = std::max(edges.potionsRight, box.right);
    }
    // The skill buttons and the Skills button beside them.
    edges.skillsLeft = screenWidth;
    const auto keepLeftOf = [&edges](const ControlBox& box)
    {
        if (box.shown)
            edges.skillsLeft = std::min(edges.skillsLeft, box.left);
    };
    for (int slot = 0; slot < SkillButtons; ++slot)
        keepLeftOf(g_boxes[FirstSkillControl + slot]);
    keepLeftOf(g_boxes[SkillEditControl]);
    keepLeftOf(g_boxes[SkillPageControl]);
    // The buttons the party's cards, the chat and the world labels keep clear of (MeasureBoxes() laid
    // them out this frame): 4 potions + 8 + the skill buttons, within Edges::MaxControls. The quick equip
    // chip counts while it shows (over the skill arc, where the cards' column may reach).
    static_assert(4 + 8 + SkillButtons <= UI::Mobile::PhoneHudLayout::Edges::MaxControls);
    constexpr std::array<int, 7> ClearOf{AttackControl,    PickupControl,    AutoControl, TargetControl,
                                         SkillEditControl, SkillPageControl, OfferControl};
    for (const int control : ClearOf)
        edges.KeepClearOf(g_boxes[control]);
    edges.KeepClearOf(BoxOf(document, "tc_names"));
    for (int slot = 0; slot < SkillButtons; ++slot)
        edges.KeepClearOf(g_boxes[FirstSkillControl + slot]);
    UI::Mobile::PhoneHudLayout::Follow(edges);
}

double Now()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The boxes are read by a finger landing or sliding (HitTest) and by an A press over a window (ControlAt):
// measured then (EnsureBoxes), at once on a change of the layout, else four times a second, not every
// frame (pad round 5, 2026-11-17; fingers too since round 29). An open menu, picker or Social panel is
// measured every frame for its focus.
constexpr double LazyMeasureSeconds = 0.25;
struct BoxesMeasure
{
    // The boxes are measured lazily now, and not since this frame was laid out.
    bool lazy = false;
    bool stale = false;
    double at = -1e9;
    // Measures since the last TakeMeasureCount(), for the MU_RENDER_TIMING log.
    std::uint32_t count = 0;
    // What the layout followed last: the top row folded or open, the screen's size and the skill buttons
    // in play. A change (or a window opening or shutting) measures at once, so the buffs and the system
    // messages move with the row on the same frame.
    bool quickOpen = false;
    float screenWidth = 0.f;
    float screenHeight = 0.f;
    int skillSlots = 0;
    // The pieces the party's cards, the chat and the system messages keep clear of that show and hide on
    // their own: the quick equip chip and its text (another offer sizes it anew), the potion buttons (a bit
    // each, Q W E R) and the hero frame's width in whole pixels (a sub-pixel change is no change). And
    // fingers or the pad playing: the pad's layout puts the controls elsewhere (body.no-touch).
    bool offerShown = false;
    Rml::String offerText;
    unsigned potionsShown = 0;
    int heroWidth = 0;
    bool fingers = false;
    // The spare potion buttons beside Q and W rather than above them (round 34, SyncSparePotions).
    bool potionsBeside = false;
    // Frames still measured at once after such a change: the new layout may only show on the next.
    int eagerFrames = 0;
};
// A change of the row or the screen is measured on this many frames in a row.
constexpr int EagerFramesAfterChange = 2;
BoxesMeasure g_measure;

void MeasureBoxesNow()
{
    MeasureBoxes();
    g_measure.at = Now();
    g_measure.stale = false;
    ++g_measure.count;
}

// The boxes as this frame lays the controls out, for a reader between the lazy measures.
void EnsureBoxes()
{
    if (g_measure.lazy && g_measure.stale)
        MeasureBoxesNow();
}

// A tap shorter than this still lights its button this long (the pressed class).
constexpr double PressFlashSeconds = 0.12;

template <typename T> void SetField(T& field, const T& value, const char* name)
{
    if (field == value)
        return;
    field = value;
    g_View.MarkDirty(name);
}

void SyncLabel(Rml::String& field, const wchar_t* text, const char* name)
{
    SetField(field, StringUtils::WideToNarrow(text), name);
}

// The potion buttons' letters follow the key bindings, made again only when they changed.
void SyncPotionKeys(ControlsModel& model)
{
    namespace KeyBindings = Core::Input::KeyBindings;
    const unsigned revision = KeyBindings::Runtime::Revision();
    if (revision == model.potionKeysRevision)
        return;
    model.potionKeysRevision = revision;
    for (int slot = 0; slot < KeyBindings::PotionSlotCount; ++slot)
    {
        const int key = KeyBindings::Runtime::KeyOf(KeyBindings::PotionAction(slot));
        SetField(model.potionKeys[slot], Rml::String(KeyBindings::KeyName(key)), PotionKeyFields[slot]);
    }
}

// The quick equip offer's chip, every frame: it goes the moment its offer does.
void SyncOffer(ControlsModel& model)
{
    const wchar_t* text = UI::Inventory::QuickEquip::OfferText();
    SetField(model.offerShown, text != nullptr, "offer_shown");
    if (text == nullptr)
        return;
    SetField(model.offerText, StringUtils::WideToNarrow(text), "offer_text");
    SyncLabel(model.offerDoLabel, I18N::Game::TouchOfferEquip, "offer_do_label");
}

int AttackTalkNpc(bool fresh);

// The labels follow the language a few times a second, and the PK switch at once: some thirty
// conversions a frame were work a slow phone's frame could do without.
void SyncLabels(ControlsModel& model)
{
    constexpr double LabelSeconds = 0.25;
    static double s_labelsAt = -1.0;
    const bool pk = GameLogic::Touch::IsForceAttack();
    const bool pkChanged = model.pkOn != pk;
    SetField(model.pkOn, pk, "pk_on");
    SetField(model.gmMenu, GameLogic::GmPanel::Panel().IsGm(), "menu_gm");
    SetField(model.gensMenu, IsInGens(), "menu_gens");
    SetField(model.mailAlert, HasFriendAlert(), "mail_alert");
    SetField(model.quickOpen, GameConfig::GetInstance().GetTouchTopRow(), "quick_open");
    SetField(model.sizePercent, UI::Mobile::TouchUnit::GetPercent(), "size_pct");
    if (g_pNameWindow != nullptr)
    {
        SetField(model.namesOn, g_pNameWindow->ShowsItemNames(), "names_on");
        SetField(model.barsOn, g_pNameWindow->ShowsHealthBars(), "bars_on");
    }
    SyncOffer(model);
    const double now = Now();
    if (!pkChanged && s_labelsAt >= 0.0 && now >= s_labelsAt && now - s_labelsAt < LabelSeconds)
        return;
    s_labelsAt = now;
    // Round 34: Attack says Talk (and looks it, #tc_attack.talk) while a tap on it would talk to an NPC; a click
    // under way keeps what it showed.
    const bool talks = UI::HUD::TouchTalk::IsClicking() ? model.attackTalks : AttackTalkNpc(false) >= 0;
    SetField(model.attackTalks, talks, "attack_talks");
    SyncLabel(model.attackLabel,
              talks ? I18N::Game::TouchTalk : (pk ? I18N::Game::TouchAttackPk : I18N::Game::TouchAttack),
              "attack_label");
    SyncLabel(model.pickupLabel, I18N::Game::TouchPickUp, "pickup_label");
    SyncLabel(model.autoLabel, I18N::Game::TouchAuto, "auto_label");
    SyncLabel(model.targetLabel, I18N::Game::TouchNextTarget, "target_label");
    SyncLabel(model.namesLabel, I18N::Game::TouchLoot, "names_label");
    SyncLabel(model.menuLabel, I18N::Game::TouchMenu, "menu_label");
    SyncLabel(model.chatLabel, I18N::Game::TouchChat, "chat_label");
    SyncLabel(model.backLabel, I18N::Game::Back, "back_label");
    SyncLabel(model.padOpenLabel, I18N::Game::PadOpen, "pad_open_label");
    SyncLabel(model.padCloseLabel, I18N::Game::PadClose, "pad_close_label");
    SyncLabel(model.padChooseLabel, I18N::Game::PadChoose, "pad_choose_label");
    SyncLabel(model.skillsLabel, I18N::Game::TouchMenuSkills, "skills_label");
    SyncLabel(model.pickerTitle, I18N::Game::TouchPickerTitle, "picker_title");
    SyncLabel(model.pickerClearLabel, I18N::Game::TouchPickerClear, "picker_clear_label");
    SyncLabel(model.pickerDoneLabel, I18N::Game::TouchPickerDone, "picker_done_label");
    SyncLabel(model.pickerNoSkillsLabel, I18N::Game::TouchPickerNoSkills, "picker_no_skills_label");
    SyncLabel(model.socialLabel, I18N::Game::TouchSocial, "social_label");
    SyncLabel(model.socialTitle, I18N::Game::TouchSocialTitle, "social_title");
    SyncLabel(model.socialCloseLabel, I18N::Game::PadClose, "social_close_label");
    SyncLabel(model.socialWindowsLabel, I18N::Game::TouchSocialWindows, "social_windows_label");
    for (int action = 0; action < SocialActionCount; ++action)
    {
        SyncLabel(model.socialActionLabels[action],
                  UI::Mobile::Social::Label(static_cast<UI::Mobile::Social::Action>(action)),
                  SocialActionLabelFields[action].c_str());
    }
    for (int window = 0; window < SocialWindowCount; ++window)
        SyncLabel(model.socialWindowLabels[window], *SocialWindows[window].label, SocialWindowLabelFields[window].c_str());
    for (int item = 0; item < MenuItemCount; ++item)
        SyncLabel(model.menuLabels[item], MenuLabel(item), MenuLabelFields[item].c_str());
}

// The devices the controls show for: the joystick's area for fingers, the glyphs for a pad.
void SyncDevices(ControlsModel& model)
{
    SetField(model.pad, UI::Mobile::IsGamepadInUse(), "pad");
    UI::HUD::PadGlyphs::Sync(model.glyphs, [](const char* name) { g_View.MarkDirty(name); });
    SetField(model.padAlt, model.pad && g_padAlt, "pad_alt");
    SetField(model.padThird, model.pad && g_padThird, "pad_third");
    SetField(model.padPotionAlt, model.pad && g_padPotionAlt, "pad_potion_alt");
    SetField(model.fingers, Touch::IsEnabled(), "fingers");
    SetField(model.underHub, UI::HUD::PadHub::IsOnSkills(), "under_hub");
    SetField(model.overMap,
             model.fingers && UI::Mobile::IsPhoneView() && g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_MINI_MAP),
             "over_map");
}

// Whether a skill button set holds anything: the hotkeys 1-5, or 6-9 and 0.
bool AnySkillOn(bool upper)
{
    for (int slot = 0; slot < SkillArrange::TouchSlotCount; ++slot)
    {
        if (GameLogic::Touch::HotKeyHoldsSkill(SkillArrange::HotKeyOfSlot(slot, upper)))
            return true;
    }
    return false;
}

// Round 34: the page the phone's skill buttons were turned to with the page button, as kept for the
// character it was read for (GameConfig [TouchSkillPage]).
struct SkillPage
{
    std::wstring character;
    bool upper = false;
    // Turned this session: the page stays even while it holds nothing (SkillArrange::ShowsUpperSet).
    bool byHand = false;
};
SkillPage g_skillPage;

// Whether the page button turns the skill buttons: only where fingers drive the phone's HUD, the one
// place it shows (touch_controls.rcss). Elsewhere, a pad alone too, the buttons keep the old rule.
bool TurnsSkillPages()
{
    return Touch::IsEnabled() && UI::Mobile::ReplacesPcHud();
}

// The page kept for the hero in the world, read again as another character comes in.
void FollowSkillPageOwner()
{
    const wchar_t* name = Hero != nullptr ? Hero->ID : L"";
    if (g_skillPage.character == name)
        return;
    g_skillPage.character = name;
    g_skillPage.upper = GameConfig::GetInstance().GetTouchSkillUpperPage(g_skillPage.character);
    g_skillPage.byHand = false;
}

// The skill buttons stand for the hotkeys 1-5, or for 6-9 and 0 while 1-5 hold nothing and those do.
// The PC bar's set follows the current skill instead, and a cast of the MU Helper's turned the
// buttons over under the player's thumb. On a phone with both sets holding skills, the page the
// player turned to (round 34).
bool ChooseUpperSet()
{
    const bool lowerHolds = AnySkillOn(false);
    const bool upperHolds = AnySkillOn(true);
    if (!TurnsSkillPages())
        return !lowerHolds && upperHolds;
    FollowSkillPageOwner();
    return SkillArrange::ShowsUpperSet(g_skillPage.upper, g_skillPage.byHand, lowerHolds, upperHolds);
}

// The page button's label: the page shown.
void SyncSkillPageLabel(ControlsModel& model)
{
    SetField(model.skillPageLabel, Rml::String(g_upperSet ? "6-0" : "1-5"), "skill_page_label");
}

// Round 34: the page button turns the skill buttons to the other page, kept for the character at once.
// Their icons, cooldowns and the skill picker follow g_upperSet.
void FlipSkillPage(ControlsModel& model)
{
    FollowSkillPageOwner();
    g_skillPage.upper = !g_upperSet;
    g_skillPage.byHand = true;
    GameConfig::GetInstance().SetTouchSkillUpperPage(g_skillPage.character, g_skillPage.upper);
    g_upperSet = g_skillPage.upper;
    SyncSkillPageLabel(model);
    PlayBuffer(SOUND_CLICK01);
}

// The hotkey a skill button stands for.
int SlotHotKey(int slot)
{
    return SkillArrange::HotKeyOfSlot(slot, g_upperSet);
}

// How many skill buttons are in play: nine for a pad alone on the lower set (the sixth on RT + B, the
// seventh to ninth on RB + X, Y, B), else five. Touch keeps five (a phone has no room for more); the
// upper set has no hotkey left for them.
int ActiveSlots()
{
    const bool padAlone = UI::Mobile::IsGamepadInUse() && !Touch::IsEnabled();
    return padAlone && !g_upperSet ? SkillArrange::SlotCount : SkillArrange::TouchSlotCount;
}

// Once a pad alone (no touch, the lower hotkey set) has a skill on hotkeys 7-9, the system messages say
// how to cast it (PadHints::Hint::SkillsThird, once ever; asked at most once a session here), as its
// buttons show only while RB is held. It says so whether or not RB was ever held.
void ShowThirdPageHint(const ControlsModel& model)
{
    static bool shown = false;
    if (shown || !model.sixthShown)
        return;
    constexpr int FirstThirdPageSlot = SkillArrange::TouchSlotCount + 1;
    for (int slot = FirstThirdPageSlot; slot < SkillButtons; ++slot)
    {
        if (model.skillEmpty[slot])
            continue;
        shown = true;
        UI::HUD::PadHints::Show(UI::HUD::PadHints::Hint::SkillsThird);
        return;
    }
}

void SyncSkills(ControlsModel& model)
{
    for (int slot = 0; slot < SkillButtons; ++slot)
    {
        const int hotKey = SlotHotKey(slot);
        const bool empty = !GameLogic::Touch::HotKeyHoldsSkill(hotKey);
        SetField(model.skillEmpty[slot], empty, SkillEmptyFields[slot].c_str());
        // Not enough mana or AG shows on the button itself, not only once in the chat.
        SetField(model.skillNoMana[slot], !empty && GameLogic::Touch::HotKeyShortOfMana(hotKey),
                 SkillNoManaFields[slot].c_str());
        SetField(model.skillBuffed[slot], !empty && GameLogic::Touch::HotKeyBuffRuns(hotKey),
                 SkillBuffedFields[slot].c_str());
        // Both sides are kept strings: no copy made each frame.
        static const Rml::String NoIcon = "none";
        SetField(model.skillIcons[slot], empty ? NoIcon : g_pSkillList->GetHotKeyIconDecorator(hotKey),
                 SkillIconFields[slot].c_str());
        // Whole percents: the wipe redraws only when it moves.
        const float cooldown =
            empty ? 0.f : std::round(g_pSkillList->GetHotKeyCooldownFraction(hotKey) * 100.f) / 100.f;
        SetField(model.skillCooldowns[slot], cooldown, SkillCooldownFields[slot].c_str());
        SetField(model.skillSelected[slot], !empty && g_pSkillList->IsHotKeyCurrentSkill(hotKey),
                 SkillSelectedFields[slot].c_str());
    }
    SetField(model.sixthShown, ActiveSlots() > SkillArrange::TouchSlotCount, "skill_5_shown");
    ShowThirdPageHint(model);
    // A skill on a button is known; only with all of them empty is the list read.
    const bool allEmpty = std::ranges::all_of(model.skillEmpty, [](bool empty) { return empty; });
    SetField(model.noSkills, allEmpty && g_pSkillList->GetListedSkills().empty(), "no_skills");
}

bool WaitingForButton()
{
    return std::chrono::steady_clock::now() < g_binding.until;
}

// The line over the skill buttons while one is being set, in the words of the device in use: a pad's
// with its buttons' names (key.named) and as many buttons under RT as are in play.
ControlsModel::BindHintKey BindHintSource(bool gridOpen)
{
    ControlsModel::BindHintKey key;
    if (g_binding.pendingSlot >= 0)
    {
        key.text = I18N::Game::TouchBindPickFor;
        return key;
    }
    if (!UI::Mobile::IsGamepadInUse())
    {
        key.text = gridOpen ? I18N::Game::TouchBindPick : I18N::Game::TouchBindPlace;
        return key;
    }
    const bool nine = ActiveSlots() > SkillArrange::TouchSlotCount;
    if (gridOpen)
        key.text = nine ? I18N::Game::PadBindPick : I18N::Game::PadBindPickFive;
    else
        key.text = nine ? I18N::Game::PadBindPlace : I18N::Game::PadBindPlaceFive;
    key.named = true;
    key.padKind = static_cast<int>(Core::Input::Gamepad::ShownKind());
    key.padLayout = static_cast<int>(Core::Input::Gamepad::GetLayout());
    return key;
}

// The bind hint is converted only when its source changed, not every frame.
void SyncBindHint(ControlsModel& model, bool gridOpen)
{
    const ControlsModel::BindHintKey key = BindHintSource(gridOpen);
    if (model.bindHintKey == key)
        return;
    model.bindHintKey = key;
    if (key.named)
        SyncLabel(model.bindHint, UI::HUD::PadGlyphs::Named(key.text).c_str(), "bind_hint");
    else
        SyncLabel(model.bindHint, key.text, "bind_hint");
}

void UpdateBinding(ControlsModel& model)
{
    const bool gridOpen = g_pSkillList->IsSkillGridOpen();
    const int picks = g_pSkillList->GetGridPickCount();
    const bool picked = g_binding.picksSeen && *g_binding.picksSeen != picks;
    g_binding.picksSeen = picks;
    if (picked && g_binding.pendingSlot >= 0)
    {
        // The pick made it the current skill (the list clicked already).
        GameLogic::Touch::BindHotKey(SlotHotKey(g_binding.pendingSlot));
        g_binding.pendingSlot = -1;
    }
    else if (picked)
    {
        g_binding.until = std::chrono::steady_clock::now() + BindWindow;
    }
    else if (!gridOpen)
    {
        // Closed with nothing picked.
        g_binding.pendingSlot = -1;
    }

    const bool waiting = WaitingForButton();
    for (int slot = 0; slot < SkillButtons; ++slot)
        SetField(model.skillBind[slot], waiting || slot == g_binding.pendingSlot, SkillBindFields[slot].c_str());
    SetField(model.hintShown, gridOpen || waiting, "hint_shown");
    SyncBindHint(model, gridOpen);
}

// A dialog that waits for an answer (the system menu, a confirmation, a message box): the menu
// shuts and stays shut while one is up, where its items would take the taps meant for the dialog.
bool IsDialogOpen()
{
    return UI::Dialogs::Modal::IsOpen();
}

// Round 34: the NPC a finger's tap on Attack talks to (UI/HUD/TouchTalk), -1 for none: never with a dialog or one
// of the game's windows up, nor while the last click is under way. `fresh` as for TouchTalk::NpcToTalkTo.
int AttackTalkNpc(bool fresh)
{
    if (!Touch::IsEnabled() || IsDialogOpen() || UI::HUD::GamepadControls::IsGameWindowOpen() ||
        UI::HUD::TouchTalk::IsClicking())
        return -1;
    return UI::HUD::TouchTalk::NpcToTalkTo(fresh);
}

// Attack's last finger press clicked an NPC: the finger still on it does not attack (UpdateActions).
bool g_attackTalked = false;

// Whether a finger landed on the control or the pad pressed it since the last frame; reading forgets it.
bool TakePress(int control)
{
    const std::uint32_t presses = Touch::Control(control).presses;
    const bool pressed = presses != g_seenPresses[control] || g_pad.presses[control] != g_pad.seen[control];
    g_seenPresses[control] = presses;
    g_pad.seen[control] = g_pad.presses[control];
    return pressed;
}

// Whether a finger or the pad holds the control.
bool IsHeld(int control)
{
    return Touch::Control(control).held || g_pad.held[control];
}

// The buttons that light while pressed: Attack, the skills, Pick up, Auto, Target, Menu, Social, the
// key buttons (the potions, Loot, the top row), Skills and the page button.
bool LightsWhenPressed(int control)
{
    return (control >= AttackControl && control < FirstMenuItemControl) || control == SkillEditControl ||
           control == SkillPageControl;
}

// The presses each lit control had when last looked at (apart from TakePress()'s count, which the
// buttons take), and until when a short tap keeps it lit.
struct PressLights
{
    std::array<std::uint32_t, ControlCount> touchSeen{};
    std::array<std::uint32_t, ControlCount> padSeen{};
    std::array<double, ControlCount> until{};
    // The pressed class as last written.
    std::array<bool, ControlCount> shown{};
};
PressLights g_lights;

// The pressed class on the buttons held, and for a moment after a short tap; written only when it
// changes. Only where fingers drive the phone's HUD or the pad is in use (lit): elsewhere the class goes.
// Between `full` passes a control's element (found by its id) is looked up only as its light changes;
// a full pass also catches an element made again (a data-if) without the class.
void SyncPressed(Rml::ElementDocument* document, bool lit, bool full)
{
    const double now = Now();
    for (int control = AttackControl; control < ControlCount; ++control)
    {
        if (!LightsWhenPressed(control))
            continue;
        const std::uint32_t touchPresses = Touch::Control(control).presses;
        if (touchPresses != g_lights.touchSeen[control] || g_pad.presses[control] != g_lights.padSeen[control])
            g_lights.until[control] = now + PressFlashSeconds;
        g_lights.touchSeen[control] = touchPresses;
        g_lights.padSeen[control] = g_pad.presses[control];
        const bool pressed = lit && (IsHeld(control) || now < g_lights.until[control]);
        if (!full && pressed == g_lights.shown[control])
            continue;
        Rml::Element* element = FindElement(document, ControlElement(control));
        if (element == nullptr)
            continue;
        g_lights.shown[control] = pressed;
        if (element->IsClassSet("pressed") != pressed)
            element->SetClass("pressed", pressed);
    }
}

// The first time fingers open the bag in a session, a line in the system messages says what holding
// does (the help's page says it too): an item's card, many stat points at once.
void HintHoldOnce()
{
    static bool s_shown = false;
    if (s_shown || g_pNewUISystem == nullptr || g_pSystemLogBox == nullptr)
        return;
    if (!Touch::IsEnabled() || UI::Mobile::IsGamepadInUse() ||
        !g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_INVENTORY))
        return;
    s_shown = true;
    g_pSystemLogBox->AddText(I18N::Game::TouchHelpItem, mu::ui::window::TYPE_SYSTEM_MESSAGE);
}

// Round 16: the first time fingers open the vault, a trade or the chaos machine in a session, a line
// says that a double tap moves an item there and back (InventoryActionController::MoveOnDoubleTap).
void HintDoubleTapOnce()
{
    static bool s_shown = false;
    if (s_shown || g_pNewUISystem == nullptr || g_pSystemLogBox == nullptr)
        return;
    if (!Touch::IsEnabled() || UI::Mobile::IsGamepadInUse())
        return;
    if (!g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_STORAGE) &&
        !g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_MIXINVENTORY) &&
        !g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_TRADE))
        return;
    s_shown = true;
    g_pSystemLogBox->AddText(I18N::Game::TouchHelpDoubleTapMove, mu::ui::window::TYPE_SYSTEM_MESSAGE);
}

void HoldForPad(int control, bool held)
{
    if (control < 0 || control >= ControlCount || g_pad.held[control] == held)
        return;
    g_pad.held[control] = held;
    if (held)
        ++g_pad.presses[control];
}

// The control of a button that presses a key (KeyButtons), by its element.
int KeyControl(std::string_view element)
{
    for (int button = 0; button < KeyButtonCount; ++button)
    {
        if (element == KeyButtons[button].element)
            return FirstKeyControl + button;
    }
    return Touch::NoControl;
}

// `held`: a press counts only on a button shown; a release always reaches its control, so a skill
// held while the slots drop to five (the hotkey set flipped) still lets go.
int PadControl(UI::HUD::TouchControls::PadButton button, bool held)
{
    using UI::HUD::TouchControls::PadButton;
    switch (button)
    {
    case PadButton::Attack:
        return AttackControl;
    case PadButton::PickUp:
        return PickupControl;
    case PadButton::Auto:
        return AutoControl;
    case PadButton::Menu:
        return MenuControl;
    case PadButton::PotionQ:
        return KeyControl("tc_potion_q");
    case PadButton::PotionW:
        return KeyControl("tc_potion_w");
    case PadButton::PotionE:
        return KeyControl("tc_potion_e");
    case PadButton::PotionR:
        return KeyControl("tc_potion_r");
    case PadButton::Social:
        return SocialControl;
    case PadButton::Back:
        return KeyControl("tc_back");
    default:
        break;
    }
    const int skill = static_cast<int>(button) - static_cast<int>(PadButton::Skill0);
    const int slots = held ? ActiveSlots() : SkillButtons;
    return skill >= 0 && skill < slots ? FirstSkillControl + skill : Touch::NoControl;
}

struct BoxCentre
{
    float x = 0.f;
    float y = 0.f;
};

BoxCentre CentreOf(const ControlBox& box)
{
    return {(box.left + box.right) / 2.f, (box.top + box.bottom) / 2.f};
}

// The control among `candidates` next to `from` the way (dx, dy) points: the nearest along that way,
// a step to either side counting double. One in line with `from` comes first (beside it in its row for
// a step left or right, in its column for a step up or down): a step right off a row of the skill
// picker lands on the skill button beside that row, not on a nearer button above it. `from` itself
// when none lies that way.
int NextThatWay(std::span<const int> candidates, int from, int dx, int dy)
{
    const ControlBox& origin = g_boxes[from];
    if (!origin.shown)
        return from;
    const BoxCentre start = CentreOf(origin);
    const auto inLine = [&origin, dx](const ControlBox& box)
    {
        return dx != 0 ? box.top < origin.bottom && box.bottom > origin.top
                       : box.left < origin.right && box.right > origin.left;
    };
    for (const bool lineOnly : {true, false})
    {
        int best = from;
        float bestScore = 0.f;
        for (const int control : candidates)
        {
            const ControlBox& box = g_boxes[control];
            if (control == from || !box.shown || (lineOnly && !inLine(box)))
                continue;
            const BoxCentre centre = CentreOf(box);
            const float along =
                (centre.x - start.x) * static_cast<float>(dx) + (centre.y - start.y) * static_cast<float>(dy);
            if (along < 1.f)
                continue;
            const float across = dx != 0 ? std::abs(centre.y - start.y) : std::abs(centre.x - start.x);
            const float score = along + 2.f * across;
            if (best == from || score < bestScore)
            {
                best = control;
                bestScore = score;
            }
        }
        if (best != from)
            return best;
    }
    return from;
}

// The menu item next to `from` the way (dx, dy) points, or `from`.
int NextMenuItem(int from, int dx, int dy)
{
    static const std::array<int, MenuItemCount> items = []
    {
        std::array<int, MenuItemCount> controls{};
        for (int item = 0; item < MenuItemCount; ++item)
            controls[item] = FirstMenuItemControl + item;
        return controls;
    }();
    return NextThatWay(items, FirstMenuItemControl + from, dx, dy) - FirstMenuItemControl;
}

void ForgetCoveringWindows();

// Drops the finger presses made while the controls were away. The pad's stay: when a pad press is
// what brought the controls up, it acts.
void ForgetFingers()
{
    ForgetCoveringWindows();
    for (int control = 0; control < ControlCount; ++control)
        g_seenPresses[control] = Touch::Control(control).presses;
}

// Lets go of the pad's holds and drops its presses: off the world nothing waits for them.
void ForgetPad()
{
    g_pad.held.fill(false);
    g_pad.seen = g_pad.presses;
}

// The floating stick: its centre is where the finger landed; a finger beyond the knob's reach drags
// the centre along, so turning round needs no lift.
void UpdateStick(ControlsModel& model)
{
    const Touch::ControlFinger& finger = Touch::Control(StickControl);
    const bool landed = TakePress(StickControl);
    if (!finger.held)
    {
        if (model.stickActive)
        {
            GameLogic::Touch::StopSteering();
            SetField(model.knobX, 0.f, "knob_x");
            SetField(model.knobY, 0.f, "knob_y");
            SetField(model.stickActive, false, "stick_active");
        }
        return;
    }

    const float unit = UI::Mobile::TouchUnit::Pixels();
    const float reach = StickReachUnits * unit;
    // A finger that stayed down while the stick was away (the controls hidden), or a push that waits
    // to be let go (past a gate), starts again where the finger is: the character stands until it
    // moves, rather than walking on the far side of the gate back into it.
    const bool fresh = landed || !model.stickActive || GameLogic::Touch::IsSteeringOnHold();
    float centerX = landed ? finger.downX : (fresh ? finger.x : model.stickX);
    float centerY = landed ? finger.downY : (fresh ? finger.y : model.stickY);
    float dx = finger.x - centerX;
    float dy = finger.y - centerY;
    const float distance = std::hypot(dx, dy);
    if (distance > reach)
    {
        centerX += dx * (distance - reach) / distance;
        centerY += dy * (distance - reach) / distance;
        dx = finger.x - centerX;
        dy = finger.y - centerY;
    }
    SetField(model.stickActive, true, "stick_active");
    SetField(model.stickX, centerX, "stick_x");
    SetField(model.stickY, centerY, "stick_y");
    SetField(model.knobX, dx, "knob_x");
    SetField(model.knobY, dy, "knob_y");

    if (std::hypot(dx, dy) < StickDeadZoneUnits * unit)
        GameLogic::Touch::StopSteering();
    else
        GameLogic::Touch::Steer(dx, dy);
}

// A button that opens or shuts a window takes the pointer the last tap left off the window: a window
// opening there would show the tooltip of whatever lies under it. The pad's pointer is the player's own
// and stays.
void RestFingerPointer()
{
    if (!UI::Mobile::IsGamepadInUse())
        Touch::RestPointer();
}

// A dialog that waits for an answer (an item card, a question, the system menu) went: the spot the
// tap on its button left the pointer on now shows the tooltip of whatever lies under it, an item
// nobody tapped. The pointer leaves once the finger is up. One that opens keeps it: a long press on an
// item opens its card with the item's own tooltip beside it.
void RestPointerAfterDialog()
{
    const bool open = IsDialogOpen();
    if (g_dialogWasOpen && !open)
        g_restOnLift = true;
    g_dialogWasOpen = open;
    if (g_restOnLift)
        g_restOnLift = !UI::Mobile::IsGamepadInUse() && !Touch::RestPointer();
}

// Whether a finger plays the mouse now: about to tap, dragging, or holding the long press's right button.
bool FingerPlaysMouse()
{
    return Touch::TapPoint().has_value() || Touch::IsMouseButtonHeld(SDL_BUTTON_LEFT) ||
           Touch::IsMouseButtonHeld(SDL_BUTTON_RIGHT);
}

// Forgets the windows seen over the pointer: while the controls are away the documents come and go
// unseen, and the frame they come back on only looks again.
void ForgetCoveringWindows()
{
    g_lastCover = nullptr;
    g_shownLastFrame.clear();
    g_coverSeen = false;
}

bool WasShownLastFrame(const Rml::ElementDocument* document)
{
    return std::find(g_shownLastFrame.begin(), g_shownLastFrame.end(), document) != g_shownLastFrame.end();
}

// A window that opened under the spot the last tap left the pointer on (Storage after the tap on Baz)
// would show the tooltip of whatever item of it lies there, one nobody tapped. The pointer leaves, as
// after a dialog. A window already shown that the pointer comes over keeps it, and so does a window that
// opens under a finger still on the screen (a long press's item card).
void RestPointerUnderNewWindow()
{
    g_windowsChanged = false;
    Rml::ElementDocument* controls = g_View.Document();
    Rml::Context* context = RmlUiRuntime::Instance().GetContext();
    if (controls == nullptr || context == nullptr)
        return;

    g_shownNow.clear();
    bool anyNew = false;
    for (int index = 0; index < context->GetNumDocuments(); ++index)
    {
        Rml::ElementDocument* document = context->GetDocument(index);
        if (document == nullptr || !document->IsVisible())
            continue;
        g_shownNow.push_back(document);
        anyNew = anyNew || !WasShownLastFrame(document);
    }

    // The pointer is looked under only on a frame a window came up: only one of those can open under it.
    // A cover that went stays no cover, so it counts as new when it comes back.
    if (std::find(g_shownNow.begin(), g_shownNow.end(), g_lastCover) == g_shownNow.end())
        g_lastCover = nullptr;
    if (anyNew)
    {
        float x = 0.f;
        float y = 0.f;
        SDL_GetMouseState(&x, &y);
        Rml::ElementDocument* cover = WindowOverAt(context, controls, Rml::Vector2f(x, y));
        // A window that takes another's place in one frame (an NPC's menu closes as Storage opens) is
        // new too: it is a cover other than last frame's, not shown the frame before.
        const bool opened = g_coverSeen && cover != nullptr && cover != g_lastCover && !WasShownLastFrame(cover);
        g_lastCover = cover;
        if (opened && !FingerPlaysMouse() && !UI::Mobile::IsGamepadInUse())
            g_restOnLift = true;
    }
    g_coverSeen = true;
    g_windowsChanged = anyNew || g_shownNow.size() != g_shownLastFrame.size();
    g_shownLastFrame.swap(g_shownNow);
}

// The hotkeys as the skill list holds them; one that holds a skill the character no longer has
// counts as empty, as its button shows it. A pet command stays, pet or none: it is the player's.
SkillArrange::HotKeys ReadHotKeys()
{
    SkillArrange::HotKeys keys{};
    for (int hotKey = 0; hotKey < SkillArrange::HotKeyCount; ++hotKey)
    {
        const int skill = g_pSkillList->GetHotKey(hotKey);
        const bool petCommand = skill >= AT_PET_COMMAND_DEFAULT && skill < AT_PET_COMMAND_END;
        keys[hotKey] = petCommand || GameLogic::Touch::HotKeyHoldsSkill(hotKey) ? skill : SkillArrange::NoSkill;
    }
    return keys;
}

// Writes the hotkeys that changed and saves them at once: a closed browser tab is a logout the client
// never sees. CSkillList::SetHotKey takes the skill off any other hotkey first, which never undoes one
// written before: each skill is on one hotkey at most.
void WriteHotKeys(const SkillArrange::HotKeys& before, const SkillArrange::HotKeys& after)
{
    for (int hotKey = 0; hotKey < SkillArrange::HotKeyCount; ++hotKey)
    {
        if (before[hotKey] != after[hotKey])
            g_pSkillList->SetHotKey(hotKey, after[hotKey]);
    }
    SaveOptions();
}

// The first empty skill button, else the first: where the picker starts.
int SlotToSet()
{
    const SkillArrange::HotKeys keys = ReadHotKeys();
    if (keys[SlotHotKey(0)] == SkillArrange::NoSkill)
        return 0;
    return SkillArrange::NextEmptySlot(keys, g_upperSet, 0, ActiveSlots());
}

// Skills learned this session while the controls showed (WSclient's "New skill" line), waiting for Update() to put
// them on a skill button: the skill list counts a new skill only after its packet is read through.
struct NewSkill
{
    int index = 0; // in the character's skill list, what a hotkey holds
    int type = 0;
};
std::vector<NewSkill> g_newSkills;

// Whether a learned skill can go on a skill button: one the picker lists, on no hotkey yet.
bool TakesSkillButton(const SkillArrange::HotKeys& keys, int skillIndex)
{
    if (std::find(keys.begin(), keys.end(), skillIndex) != keys.end())
        return false;
    const std::vector<int> listed = g_pSkillList->GetListedSkills();
    return std::find(listed.begin(), listed.end(), skillIndex) != listed.end();
}

// The skill on the first empty skill button of the set in use; the button's number (1 the first), or 0 with every
// button taken or a skill no button takes. A filled button is never replaced.
int PutOnEmptySkillButton(int skillIndex)
{
    const SkillArrange::HotKeys keys = ReadHotKeys();
    if (!TakesSkillButton(keys, skillIndex))
        return 0;
    const int slot = SlotToSet();
    const int hotKey = SlotHotKey(slot);
    if (keys[hotKey] != SkillArrange::NoSkill)
        return 0;
    WriteHotKeys(keys, SkillArrange::Placed(keys, hotKey, skillIndex));
    return slot + 1;
}

// The "New skill" lines of the skills learned since the last frame; with `place`, each first goes on an empty skill
// button and its line names the button.
void SayNewSkills(bool place)
{
    for (const NewSkill& skill : std::exchange(g_newSkills, {}))
    {
        const int button = place ? PutOnEmptySkillButton(skill.index) : 0;
        wchar_t line[160]{};
        if (button > 0)
            mu_swprintf(line, I18N::Game::NewSkillOnButton, SkillAttribute[skill.type].Name, button);
        else
            mu_swprintf(line, I18N::Game::NewSkillLearned, SkillAttribute[skill.type].Name);
        UI::Chat::PostSystem(line, mu::ui::window::TYPE_SYSTEM_MESSAGE);
    }
}

// A skill's or pet command's name, as its tooltip heads it; looked up once a showing.
const std::wstring& SkillName(int skill)
{
    const auto known = g_picker.names.find(skill);
    if (known != g_picker.names.end())
        return known->second;
    std::wstring name;
    // Kept off the stack: a tooltip's lines are too big for the browser build's.
    static UI::Skills::Tooltip::Model tooltip;
    if (UI::Skills::Tooltip::BuildModelForSlot(skill, tooltip))
    {
        for (int line = 0; line < tooltip.count; ++line)
        {
            if (!tooltip.lines[line].isBlank)
            {
                name = tooltip.lines[line].text;
                break;
            }
        }
    }
    return g_picker.names.emplace(skill, std::move(name)).first->second;
}

// What a skill costs to cast, in the tooltip's own words (mana, AG; a zero left out), on one line; empty for a pet
// command. Looked up once a showing.
const Rml::String& SkillCost(int skill)
{
    const auto known = g_picker.costs.find(skill);
    if (known != g_picker.costs.end())
        return known->second;
    std::wstring cost;
    const bool petCommand = skill >= AT_PET_COMMAND_DEFAULT && skill < AT_PET_COMMAND_END;
    const int skillType = !petCommand && CharacterAttribute != nullptr && skill >= 0 && skill < MAX_SKILLS
                              ? static_cast<int>(CharacterAttribute->Skill[skill])
                              : -1;
    if (skillType >= 0 && skillType < MAX_SKILLS && SkillAttribute[skillType].Name[0] != L'\0')
    {
        int mana = 0;
        int distance = 0;
        int ag = 0;
        gSkillManager.GetSkillInformation(skillType, 1, nullptr, &mana, &distance, &ag);
        wchar_t part[64];
        if (mana > 0)
        {
            mu_swprintf_s(part, I18N::Game::ManaD, mana);
            cost = part;
        }
        if (ag > 0)
        {
            mu_swprintf_s(part, I18N::Game::AGUseD, ag);
            cost += cost.empty() ? L"" : L"  ";
            cost += part;
        }
    }
    return g_picker.costs.emplace(skill, StringUtils::WideToNarrow(cost.c_str())).first->second;
}

void OpenPicker(ControlsModel& model, int slot)
{
    // The game's own list would wait under the picker for a pick.
    if (g_pSkillList->IsSkillGridOpen())
        g_pSkillList->OnCurrentSkillClick();
    g_binding.pendingSlot = -1;
    g_binding.until = {};
    g_follow.Drop();
    g_picker.names.clear();
    g_picker.costs.clear();
    g_picker.pageFollowsSlot = true;
    g_picker.focus = Touch::NoControl;
    SetField(model.menuOpen, false, "menu_open");
    SetField(model.menuFocus, -1, "menu_focus");
    SetField(model.pickerSlot, slot, "picker_slot");
    SetField(model.pickerOpen, true, "picker_open");
    PlayBuffer(SOUND_CLICK01);
    RestFingerPointer();
}

void OpenPickerOnFreeButton()
{
    OpenPicker(g_View.GetModel(), SlotToSet());
}

void ClosePicker(ControlsModel& model)
{
    if (!model.pickerOpen)
        return;
    SetField(model.pickerOpen, false, "picker_open");
    SetField(model.pickerFocus, Rml::String(), "picker_focus");
    g_picker.focus = Touch::NoControl;
    RestFingerPointer();
}

// Where the pad's highlight starts: on the chosen button's skill, else on the first skill.
int PickerHomeFocus(const ControlsModel& model)
{
    const int shown = std::min(g_picker.shownCount, static_cast<int>(model.pickerEntries.size()));
    for (int entry = 0; entry < shown; ++entry)
    {
        if (model.pickerEntries[entry].here)
            return FirstPickControl + entry;
    }
    return shown > 0 ? FirstPickControl : PickerDoneControl;
}

// What the pad's highlight moves over: the page's skills, the panel's buttons and the skill buttons on
// the right, which it chooses.
std::vector<int> PickerFocusables()
{
    std::vector<int> controls;
    for (int entry = 0; entry < g_picker.shownCount; ++entry)
        controls.push_back(FirstPickControl + entry);
    for (const int control : {PickerPrevControl, PickerNextControl, PickerClearControl, PickerDoneControl})
        controls.push_back(control);
    for (int slot = 0; slot < ActiveSlots(); ++slot)
        controls.push_back(FirstSkillControl + slot);
    return controls;
}

void MovePickerFocus(ControlsModel& model, int dx, int dy)
{
    if (g_picker.focus == Touch::NoControl)
    {
        // Lit as the picker opens, without a click of its own.
        g_picker.focus = PickerHomeFocus(model);
    }
    else if (dx != 0 || dy != 0)
    {
        const int next = NextThatWay(PickerFocusables(), g_picker.focus, dx, dy);
        if (next == g_picker.focus)
            return;
        g_picker.focus = next;
        PlayBuffer(SOUND_CLICK01);
    }
    SetField(model.pickerFocus, Rml::String(ControlElement(g_picker.focus)), "picker_focus");
}

// The page of skills the picker shows, the line over it, and the pad's highlight kept on what shows.
void ShowPickerPage(ControlsModel& model, const SkillArrange::HotKeys& keys, bool upper)
{
    const std::vector<int> listed = g_pSkillList->GetListedSkills();
    const int listedCount = static_cast<int>(listed.size());
    const int perPage = std::clamp(g_picker.perPage, 1, MaxPickEntries);
    const int pages = SkillArrange::PageCount(listedCount, perPage);
    const int hotKey = SkillArrange::HotKeyOfSlot(model.pickerSlot, upper);
    const int held = keys[hotKey];
    if (g_picker.pageFollowsSlot && held != SkillArrange::NoSkill)
    {
        const auto found = std::find(listed.begin(), listed.end(), held);
        if (found != listed.end())
            g_picker.page = static_cast<int>(found - listed.begin()) / perPage;
    }
    // Turned past either end, the pages go round.
    g_picker.page = ((g_picker.page % pages) + pages) % pages;

    const int first = g_picker.page * perPage;
    g_picker.shownCount = std::clamp(listedCount - first, 0, perPage);
    std::vector<PickerEntry> entries;
    entries.reserve(static_cast<size_t>(g_picker.shownCount));
    for (int entry = 0; entry < g_picker.shownCount; ++entry)
    {
        const int skill = listed[static_cast<size_t>(first + entry)];
        g_picker.shown[entry] = skill;
        const int on = SkillArrange::HotKeyOf(keys, skill);
        bool onButton = false;
        for (int slot = 0; slot < ActiveSlots(); ++slot)
            onButton = onButton || on == SkillArrange::HotKeyOfSlot(slot, upper);
        entries.push_back({PickElements[entry], g_pSkillList->GetSkillIconDecorator(skill),
                           StringUtils::WideToNarrow(SkillName(skill).c_str()), SkillCost(skill), onButton,
                           on == hotKey});
    }
    if (entries != model.pickerEntries)
    {
        model.pickerEntries = std::move(entries);
        g_View.MarkDirty("picker_entries");
    }

    SetField(model.pickerNoSkills, listed.empty(), "picker_no_skills");
    SetField(model.pickerCanClear, held != SkillArrange::NoSkill, "picker_can_clear");
    SetField(model.pickerPages, pages > 1, "picker_pages");
    SetField(model.pickerPage, Rml::String(std::to_string(g_picker.page + 1) + " / " + std::to_string(pages)),
             "picker_page");
    wchar_t hint[256];
    if (held != SkillArrange::NoSkill)
        mu_swprintf_s(hint, I18N::Game::TouchPickerOnButton, SkillName(held).c_str());
    else
        mu_swprintf_s(hint, L"%ls", I18N::Game::TouchPickerPickFor);
    SyncLabel(model.pickerHint, hint, "picker_hint");
    const std::wstring tip = UI::Mobile::IsGamepadInUse() ? UI::HUD::PadGlyphs::Named(I18N::Game::PadPickerTip)
                                                          : std::wstring(I18N::Game::TouchPickerTip);
    SyncLabel(model.pickerTip, tip.c_str(), "picker_tip");

    // A highlight on what no longer shows moves to what does.
    int& focus = g_picker.focus;
    if (focus >= FirstPickControl && focus - FirstPickControl >= g_picker.shownCount)
        focus = g_picker.shownCount > 0 ? FirstPickControl + g_picker.shownCount - 1 : PickerDoneControl;
    if ((focus == PickerClearControl && !model.pickerCanClear) ||
        ((focus == PickerPrevControl || focus == PickerNextControl) && !model.pickerPages))
        focus = PickerDoneControl;
    SetField(model.pickerFocus, Rml::String(focus == Touch::NoControl ? "" : ControlElement(focus)), "picker_focus");
}

// The picker's taps and the pad's presses on it, then the page it shows.
void UpdatePicker(ControlsModel& model)
{
    const bool backdrop = TakePress(PickerBackdropControl);
    const bool done = TakePress(PickerDoneControl);
    // The pad's Menu button shuts it as it shuts the menu.
    const bool menu = TakePress(MenuControl);
    TakePress(PickerPanelControl);
    TakePress(SkillEditControl);
    TakePress(SkillPageControl);
    if (done || menu)
        PlayBuffer(SOUND_CLICK01);
    if (backdrop || done || menu || IsDialogOpen())
    {
        ClosePicker(model);
        return;
    }

    const bool upper = g_upperSet;
    SkillArrange::HotKeys keys = ReadHotKeys();
    const auto put = [&keys](int hotKey, int skill)
    {
        const SkillArrange::HotKeys after = SkillArrange::Placed(keys, hotKey, skill);
        if (after == keys)
            return false;
        WriteHotKeys(keys, after);
        keys = after;
        return true;
    };

    for (int slot = 0; slot < SkillButtons; ++slot)
    {
        if (!TakePress(FirstSkillControl + slot))
            continue;
        // Chosen, not cast: the finger on it casts nothing until it lifts, the picker shut or not.
        g_binding.noCast[slot] = true;
        if (slot != model.pickerSlot)
            PlayBuffer(SOUND_CLICK01);
        SetField(model.pickerSlot, slot, "picker_slot");
        g_picker.pageFollowsSlot = true;
    }
    if (TakePress(PickerClearControl) &&
        put(SkillArrange::HotKeyOfSlot(model.pickerSlot, upper), SkillArrange::NoSkill))
        PlayBuffer(SOUND_CLICK01);

    const bool previous = TakePress(PickerPrevControl);
    const bool next = TakePress(PickerNextControl);
    if (previous != next)
    {
        g_picker.page += next ? 1 : -1;
        g_picker.pageFollowsSlot = false;
        PlayBuffer(SOUND_CLICK01);
    }

    for (int entry = 0; entry < MaxPickEntries; ++entry)
    {
        if (!TakePress(FirstPickControl + entry) || entry >= g_picker.shownCount)
            continue;
        PlayBuffer(SOUND_CLICK01);
        if (!put(SkillArrange::HotKeyOfSlot(model.pickerSlot, upper), g_picker.shown[entry]))
            continue;
        // On to the next empty button: filling them all is a tap a skill.
        g_picker.pageFollowsSlot = false;
        SetField(model.pickerSlot, SkillArrange::NextEmptySlot(keys, upper, model.pickerSlot, ActiveSlots()), "picker_slot");
    }

    ShowPickerPage(model, keys, upper);
}

// How many skills a page holds: as many entries as the grid fits, measured on its first.
void MeasurePickerPage(Rml::ElementDocument* document)
{
    const ControlBox& entry = g_boxes[FirstPickControl];
    Rml::Element* grid = document->GetElementById("tc_pick_grid");
    if (!entry.shown || grid == nullptr)
        return;
    const Rml::Vector2f size = grid->GetBox().GetSize(Rml::BoxArea::Content);
    const float gap = PickGapUnits * PanelUnitPixels();
    g_picker.perPage =
        std::clamp(SkillArrange::PageCapacity(size.x, size.y, entry.right - entry.left, entry.bottom - entry.top, gap),
                   1, MaxPickEntries);
}

// The menu button opens and shuts the menu, a tap beside it shuts it, an item opens its window and
// shuts it.
void UpdateMenu(ControlsModel& model)
{
    const bool dialogOpen = IsDialogOpen();
    if (TakePress(MenuControl) && !dialogOpen)
    {
        SetField(model.menuOpen, !model.menuOpen, "menu_open");
        PlayBuffer(SOUND_CLICK01);
        // The menu over the buttons: a tapped action no longer goes off behind it.
        if (model.menuOpen)
            g_follow.Drop();
        // Whether the GM panel belongs in it: the server says once asked (Y asks it on a keyboard).
        auto& gm = GameLogic::GmPanel::Panel();
        if (model.menuOpen && gm.GetRole() == GameLogic::GmPanel::Role::Unknown)
            gm.Hello(false);
    }
    if (TakePress(MenuBackdropControl) || dialogOpen)
        SetField(model.menuOpen, false, "menu_open");
    if (!model.menuOpen)
        SetField(model.menuFocus, -1, "menu_focus");
    for (int item = 0; item < MenuItemCount; ++item)
    {
        if (!TakePress(FirstMenuItemControl + item) || !model.menuOpen)
            continue;
        SetField(model.menuOpen, false, "menu_open");
        RestFingerPointer();
        if (MenuItems[item].action != nullptr)
            MenuItems[item].action();
        else
            Touch::TapKey(Core::Input::KeyBindings::Runtime::RemapDefaultKey(MenuItems[item].key));
    }
}

// The Social panel (the Social button, Menu -> Social, the pad's View): the players around, nearest
// first, and what to do with the one chosen (UI/Mobile/SocialActions), with the party, guild and friends
// windows at its foot. The nearest is chosen until a tap chooses another; an action goes to the chosen
// player and shuts the panel.
struct SocialPanel
{
    // The players listed, by entry: their keys.
    std::array<int, MaxSocialPlayers> keys{};
    int count = 0;
    // The player chosen (-1 none), and whether a tap chose them (else the nearest is).
    int chosenKey = -1;
    bool chosenByHand = false;
    // The pad's highlight: a control, or none.
    int focus = Touch::NoControl;
    // How many players are listed at most: fewer where the panel would run past its foot
    // (FitSocialPlayers()), until it opens again.
    int limit = MaxSocialPlayers;
};
SocialPanel g_social;

void OpenSocial(ControlsModel& model)
{
    g_follow.Drop();
    ClosePicker(model);
    SetField(model.menuOpen, false, "menu_open");
    SetField(model.menuFocus, -1, "menu_focus");
    g_social.chosenKey = UI::Mobile::Social::AimedPlayer();
    g_social.chosenByHand = g_social.chosenKey >= 0;
    g_social.focus = Touch::NoControl;
    g_social.limit = MaxSocialPlayers;
    SetField(model.socialOpen, true, "social_open");
    PlayBuffer(SOUND_CLICK01);
    RestFingerPointer();
}

void OpenSocialPanel()
{
    OpenSocial(g_View.GetModel());
}

void CloseSocial(ControlsModel& model)
{
    if (!model.socialOpen)
        return;
    SetField(model.socialOpen, false, "social_open");
    SetField(model.socialFocus, Rml::String(), "social_focus");
    g_social.focus = Touch::NoControl;
    RestFingerPointer();
}

// What the pad's highlight moves over: the players, the actions offered, the window buttons, Close.
std::vector<int> SocialFocusables(const ControlsModel& model)
{
    std::vector<int> controls;
    for (int entry = 0; entry < g_social.count; ++entry)
        controls.push_back(FirstSocialPlayerControl + entry);
    for (int action = 0; action < SocialActionCount; ++action)
    {
        if (model.socialActionShown[action])
            controls.push_back(FirstSocialActionControl + action);
    }
    for (int window = 0; window < SocialWindowCount; ++window)
        controls.push_back(FirstSocialWindowControl + window);
    controls.push_back(SocialCloseControl);
    return controls;
}

void MoveSocialFocus(ControlsModel& model, int dx, int dy)
{
    if (g_social.focus == Touch::NoControl)
    {
        // Lit as the panel opens, without a click of its own: on the first action with a player,
        // else on the first window button.
        g_social.focus = g_social.count > 0 ? FirstSocialActionControl : FirstSocialWindowControl;
    }
    else if (dx != 0 || dy != 0)
    {
        const int next = NextThatWay(SocialFocusables(model), g_social.focus, dx, dy);
        if (next == g_social.focus)
            return;
        g_social.focus = next;
        PlayBuffer(SOUND_CLICK01);
    }
    SetField(model.socialFocus, Rml::String(ControlElement(g_social.focus)), "social_focus");
}

// The players listed, the one chosen, the hint and the actions offered.
void ShowSocial(ControlsModel& model)
{
    namespace Social = UI::Mobile::Social;
    std::vector<Social::Player> players = Social::NearbyPlayers(g_social.limit);
    if (g_social.chosenKey >= 0 && !Social::IsAround(g_social.chosenKey))
    {
        // Gone: nobody chosen, so the actions wait for a new tap (a choice made by hand does not pass
        // to someone else).
        g_social.chosenKey = -1;
    }
    else if (g_social.chosenKey >= 0 && !players.empty() &&
             std::none_of(players.begin(), players.end(),
                          [](const Social::Player& player) { return player.key == g_social.chosenKey; }))
    {
        // Still around but past the cards that fit (FitSocialPlayers()): the chosen takes the last card.
        for (const Social::Player& player : Social::NearbyPlayers(MaxSocialPlayers))
        {
            if (player.key == g_social.chosenKey)
            {
                players.back() = player;
                break;
            }
        }
    }
    // Not chosen by a tap: the nearest, as the list orders them.
    if (!g_social.chosenByHand)
        g_social.chosenKey = players.empty() ? -1 : players.front().key;

    g_social.count = static_cast<int>(players.size());
    std::vector<SocialEntry> entries;
    entries.reserve(players.size());
    const wchar_t* chosenName = nullptr;
    for (int entry = 0; entry < g_social.count; ++entry)
    {
        const Social::Player& player = players[static_cast<size_t>(entry)];
        g_social.keys[entry] = player.key;
        const bool chosen = player.key == g_social.chosenKey;
        if (chosen)
            chosenName = player.name.c_str();
        entries.push_back({SocialPlayerElements[entry], StringUtils::WideToNarrow(player.name.c_str()),
                           StringUtils::WideToNarrow(player.guild.c_str()), chosen});
    }
    if (entries != model.socialPlayers)
    {
        model.socialPlayers = std::move(entries);
        g_View.MarkDirty("social_players");
    }
    SetField(model.socialNone, players.empty(), "social_none");
    SetField(model.socialNoChoice, chosenName == nullptr, "social_no_choice");
    wchar_t hint[128];
    if (chosenName != nullptr)
        mu_swprintf_s(hint, I18N::Game::TouchSocialChosen, chosenName);
    else
        mu_swprintf_s(hint, L"%ls", I18N::Game::TouchSocialNone);
    SyncLabel(model.socialHint, hint, "social_hint");
    for (int action = 0; action < SocialActionCount; ++action)
    {
        SetField(model.socialActionShown[action], Social::Offered(static_cast<Social::Action>(action)),
                 SocialActionShownFields[action].c_str());
    }

    // A highlight on what no longer shows moves to what does.
    int& focus = g_social.focus;
    if (focus >= FirstSocialPlayerControl && focus < FirstSocialActionControl &&
        focus - FirstSocialPlayerControl >= g_social.count)
        focus = g_social.count > 0 ? FirstSocialPlayerControl + g_social.count - 1 : FirstSocialWindowControl;
    if (focus >= FirstSocialActionControl && focus < FirstSocialWindowControl &&
        !model.socialActionShown[focus - FirstSocialActionControl])
        focus = FirstSocialActionControl;
    SetField(model.socialFocus, Rml::String(focus == Touch::NoControl ? "" : ControlElement(focus)), "social_focus");
}

// Fewer players listed while the panel runs past its foot (a short screen, many actions): the last row
// of cards goes (never the first), so the window buttons at the foot stay in reach. Measured on the cards this frame laid
// out; the pad's highlight follows the shorter list (ShowSocial()).
void FitSocialPlayers(Rml::ElementDocument* document)
{
    if (g_social.count <= 1)
        return;
    Rml::Element* panel = FindElement(document, "tc_social_panel");
    const ControlBox& first = g_boxes[FirstSocialPlayerControl];
    if (panel == nullptr || !first.shown)
        return;
    int laidOut = 0;
    int perRow = 0;
    float nextRowTop = 0.f;
    for (int entry = 0; entry < MaxSocialPlayers; ++entry)
    {
        const ControlBox& box = g_boxes[FirstSocialPlayerControl + entry];
        if (!box.shown)
            continue;
        ++laidOut;
        if (std::abs(box.top - first.top) < 1.f)
            ++perRow;
        else if (nextRowTop <= first.top || box.top < nextRowTop)
            nextRowTop = box.top;
    }
    // Cards of another count (the list changed this frame) are laid out next frame.
    if (laidOut != g_social.count || perRow <= 0)
        return;
    const int rows = (g_social.count + perRow - 1) / perRow;
    if (rows <= 1)
        return;
    const float contentBottom =
        panel->GetAbsoluteOffset(Rml::BoxArea::Content).y + panel->GetBox().GetSize(Rml::BoxArea::Content).y;
    float bottom = contentBottom;
    for (int child = 0; child < panel->GetNumChildren(); ++child)
    {
        Rml::Element* element = panel->GetChild(child);
        if (element == nullptr || !element->IsVisible())
            continue;
        bottom = std::max(bottom, element->GetAbsoluteOffset(Rml::BoxArea::Border).y +
                                      element->GetBox().GetSize(Rml::BoxArea::Border).y);
    }
    const float cut = bottom - contentBottom;
    if (cut <= 1.f)
        return;
    const float cardHeight = first.bottom - first.top;
    const float rowStep =
        nextRowTop > first.top ? nextRowTop - first.top : cardHeight + PickGapUnits * PanelUnitPixels();
    if (rowStep <= 0.f)
        return;
    const int rowsCut = std::max(1, static_cast<int>(std::ceil(cut / rowStep)));
    // One row of cards always stays.
    g_social.limit = std::max(perRow, (rows - rowsCut) * perRow);
}

// The panel's taps and the pad's presses on it, then what it shows.
void UpdateSocial(ControlsModel& model)
{
    namespace Social = UI::Mobile::Social;
    const bool backdrop = TakePress(SocialBackdropControl);
    const bool close = TakePress(SocialCloseControl);
    // The Social button (the pad's View) shuts it as it opened it, and the pad's Menu as it shuts the
    // menu.
    const bool button = TakePress(SocialControl);
    const bool menu = TakePress(MenuControl);
    TakePress(SocialPanelControl);
    if (close || button || menu)
        PlayBuffer(SOUND_CLICK01);
    if (backdrop || close || button || menu || IsDialogOpen())
    {
        CloseSocial(model);
        return;
    }

    for (int entry = 0; entry < MaxSocialPlayers; ++entry)
    {
        if (!TakePress(FirstSocialPlayerControl + entry) || entry >= g_social.count)
            continue;
        g_social.chosenKey = g_social.keys[entry];
        g_social.chosenByHand = true;
        PlayBuffer(SOUND_CLICK01);
    }
    for (int action = 0; action < SocialActionCount; ++action)
    {
        if (!TakePress(FirstSocialActionControl + action) || !model.socialActionShown[action] ||
            g_social.chosenKey < 0)
            continue;
        PlayBuffer(SOUND_CLICK01);
        CloseSocial(model);
        if (!Social::RefusedHere())
            Social::Start(static_cast<Social::Action>(action), g_social.chosenKey);
        return;
    }
    for (int window = 0; window < SocialWindowCount; ++window)
    {
        if (!TakePress(FirstSocialWindowControl + window))
            continue;
        CloseSocial(model);
        Touch::TapKey(Core::Input::KeyBindings::Runtime::RemapDefaultKey(SocialWindows[window].key));
        return;
    }
    ShowSocial(model);
}

// An action button's action, once: the attack, a skill button's cast, the pickup.
GameLogic::Touch::Progress Act(int control)
{
    if (control == AttackControl)
        return GameLogic::Touch::Attack();
    if (control == PickupControl)
        return GameLogic::Touch::PickUpNearest();
    return GameLogic::Touch::CastHotKey(SlotHotKey(control - FirstSkillControl));
}

// The action buttons. A tap owes its action until it went off (a monster out of reach walked to,
// the swing before it played out, a cooldown run down), and goes first; the buttons held act every
// frame after it, while it is not waiting.
void UpdateActions(ControlsModel& model)
{
    using GameLogic::Touch::Progress;
    const double now = Now();
    // Round 34: a finger's tap on Attack with nothing to fight clicks the NPC near, as the pad's A does on its own
    // (GamepadControls, PlayContextA): the game walks there and talks. A press of the pad's leaves Attack as it was.
    const bool fingerPressedAttack = Touch::Control(AttackControl).presses != g_seenPresses[AttackControl];
    if (TakePress(AttackControl))
    {
        const int npc = fingerPressedAttack ? AttackTalkNpc(true) : -1;
        if (npc >= 0 && UI::HUD::TouchTalk::Start(Core::Platform::GameWindow(), npc))
        {
            // The newest tap: an action still owed would walk the hero off the way to the NPC.
            g_follow.Drop();
            g_attackTalked = true;
        }
        else
        {
            g_follow.Press(AttackControl, now);
            g_attackTalked = false;
        }
        g_pressedAt[AttackControl] = now;
    }
    if (!Touch::Control(AttackControl).held)
        g_attackTalked = false;

    for (int slot = 0; slot < SkillButtons; ++slot)
    {
        const int control = FirstSkillControl + slot;
        if (!TakePress(control))
            continue;
        g_pressedAt[control] = now;
        const int hotKey = SlotHotKey(slot);
        if (WaitingForButton() && GameLogic::Touch::BindHotKey(hotKey))
        {
            PlayBuffer(SOUND_CLICK01);
            g_binding.until = {};
            g_binding.noCast[slot] = true;
        }
        else if (g_pSkillList->IsSkillGridOpen())
        {
            // The skill picked in the list next goes here.
            g_binding.pendingSlot = slot;
            g_binding.until = {};
            g_binding.noCast[slot] = true;
        }
        else if (model.skillEmpty[slot])
        {
            // Nothing to cast: the picker opens to fill it.
            g_binding.noCast[slot] = true;
            OpenPicker(model, slot);
        }
        else
        {
            GameLogic::Touch::SelectHotKey(hotKey);
            g_follow.Press(control, now);
        }
    }

    if (TakePress(PickupControl))
    {
        g_follow.Press(PickupControl, now);
        g_pressedAt[PickupControl] = now;
    }

    // A tapped action under way (a walk to the monster, a swing) keeps the turn; one only waiting (a
    // cooldown, the mana, the joystick's walk) lets the buttons held act meanwhile.
    const int owed = g_follow.Owed(now);
    bool owedWaits = false;
    if (owed != UI::Mobile::FollowThrough::None)
    {
        const Progress progress = Act(owed);
        if (progress == Progress::Done)
            g_follow.Settle(owed);
        else
            owedWaits = progress == Progress::Pending;
    }

    std::array<int, SkillButtons + 2> held{};
    int heldCount = 0;
    for (int slot = 0; slot < SkillButtons; ++slot)
    {
        const int control = FirstSkillControl + slot;
        if (!IsHeld(control))
            g_binding.noCast[slot] = false;
        // A buff still on is not cast again while its button stays held (a tap still renews it).
        else if (!g_binding.noCast[slot] && !model.skillBuffed[slot])
            held[heldCount++] = control;
    }
    for (const int control : {AttackControl, PickupControl})
    {
        // The finger that talked stays on Attack: no attack until it lifts (the pad's hold still counts).
        const bool talkHeld = control == AttackControl && g_attackTalked && !g_pad.held[AttackControl];
        if (IsHeld(control) && !talkHeld)
            held[heldCount++] = control;
    }
    GameLogic::Touch::HoldHelperForButtons(owed != UI::Mobile::FollowThrough::None || heldCount > 0);
    if (owedWaits)
        return;
    // The newest press first: the actions share one turn (GameLogic::Touch), so a button held
    // earlier would otherwise take every turn from one held after it.
    std::stable_sort(held.begin(), held.begin() + heldCount,
                     [](int a, int b) { return g_pressedAt[a] > g_pressedAt[b]; });
    for (int i = 0; i < heldCount; ++i)
    {
        if (held[i] != owed)
            Act(held[i]);
    }
}

// A Nova charging goes off once its button is let go, and by itself after a while
// (ChargingHotKey). Checked every frame, a panel open or the controls hidden too: the button is
// then let go of as far as the charge goes.
void ReleaseChargeLetGo()
{
    const int charging = GameLogic::Touch::ChargingHotKey();
    if (charging < 0)
        return;
    const bool open = g_shown && !g_View.GetModel().pickerOpen && !g_View.GetModel().socialOpen;
    bool held = false;
    for (int slot = 0; open && slot < SkillButtons; ++slot)
        held = held || (SlotHotKey(slot) == charging && IsHeld(FirstSkillControl + slot));
    if (!held)
        GameLogic::Touch::ReleaseCharge();
}

void UpdateButtons(ControlsModel& model)
{
    UpdateActions(model);
    if (TakePress(SkillEditControl))
        OpenPicker(model, SlotToSet());
    if (TakePress(SkillPageControl))
        FlipSkillPage(model);

    if (TakePress(AutoControl))
    {
        MUHelper::g_MuHelper.Toggle();
        PlayBuffer(SOUND_CLICK01);
    }

    // A monster in a crowd is hard to tap as it moves: the button goes through them by distance.
    if (TakePress(TargetControl) && GameLogic::Touch::NextFoe())
        PlayBuffer(SOUND_CLICK01);

    for (int button = 0; button < KeyButtonCount; ++button)
    {
        if (!TakePress(FirstKeyControl + button))
            continue;
        RestFingerPointer();
        if (KeyButtons[button].action != nullptr)
            KeyButtons[button].action();
        else
            Touch::TapKey(Core::Input::KeyBindings::Runtime::RemapDefaultKey(KeyButtons[button].key));
    }

    if (TakePress(SocialControl) && !IsDialogOpen())
        OpenSocial(model);

    UpdateMenu(model);

    SetField(model.helperOn, MUHelper::g_MuHelper.IsActive(), "helper_on");
    SetField(model.targetNone, !GameLogic::Touch::HasOtherFoe(), "target_none");
}

// Over every window while the menu or the skill picker is open (UI::RmlBridge::OpenTouchMenuDepth), so
// its panel is seen whole and takes the fingers; under them otherwise.
void SyncDepth(Rml::ElementDocument* document, bool panelOpen)
{
    const float depth = panelOpen ? UI::RmlBridge::OpenTouchMenuDepth : RestDepth();
    const Rml::Property* current = document->GetLocalProperty(Rml::PropertyId::ZIndex);
    if (current == nullptr || current->Get<float>() != depth)
        document->SetProperty(Rml::PropertyId::ZIndex, Rml::Property(depth, Rml::Unit::NUMBER));
}

// The controls' own panels, the screen they dim and the top row the panels open from: drawn over every
// window while a panel is open, as SyncDepth lifts them.
constexpr std::string_view PanelElements[] = {"tc_quick",           "tc_menu_backdrop", "tc_menu_panel",
                                              "tc_picker_backdrop", "tc_picker",        "tc_social_backdrop",
                                              "tc_social_panel"};
// How often an open panel looks again which controls the windows hide (a window may open or shut).
constexpr double UnderWindowCheckSeconds = 0.25;

// Whether the controls carry UnderWindowClass now, and when, for which document and with the picker open
// or not they were last looked under: another document (the theme's built anew) or the picker opening or
// shutting is looked under at once.
struct UnderWindowState
{
    bool marked = false;
    double at = 0.0;
    const Rml::ElementDocument* document = nullptr;
    bool picking = false;
};
UnderWindowState g_underWindow;

// Whether a window drawn over the controls at their own depth covers the point: what hides a control
// while no panel lifts them. The finger's rule (WindowOverAt), the controls themselves looked through.
bool IsUnderWindowAtRest(Rml::Context* context, Rml::ElementDocument* controls, Rml::Vector2f point)
{
    const std::optional<float> restDepth = RestDepth();
    Rml::Element* hit = context->GetElementAtPoint(point, controls);
    if (hit != nullptr && hit != hit->GetOwnerDocument() && IsDrawnOverAt(hit->GetOwnerDocument(), controls, restDepth))
        return true;
    return PlacedWindowAtDepth(context, controls, point, restDepth) != nullptr;
}

// Whether any window is drawn over the controls at their own depth: with none, nothing is looked under.
bool AnyWindowAboveRest(Rml::Context* context, Rml::ElementDocument* controls)
{
    const std::optional<float> restDepth = RestDepth();
    for (int index = 0; index < context->GetNumDocuments(); ++index)
    {
        Rml::ElementDocument* other = context->GetDocument(index);
        if (other != nullptr && other->IsVisible() && IsDrawnOverAt(other, controls, restDepth))
            return true;
    }
    return false;
}

// The element whose box a control is looked under by: the joystick's ring, not the wide area it stands
// in; null for the joystick with no ring shown (a finger on it).
Rml::Element* ProbedElement(Rml::Element* element)
{
    if (element->GetId() != "tc_stick")
        return element;
    return element->GetElementById("tc_stick_idle");
}

// Whether a window at rest covers any of an element's probes (UI/Mobile/TouchTarget): a part of it shows
// under no window, the rest would show over one.
bool IsElementUnderWindow(Rml::Context* context, Rml::ElementDocument* controls, Rml::Element* element)
{
    element = ProbedElement(element);
    if (element == nullptr)
        return false;
    const Rml::Vector2f offset = element->GetAbsoluteOffset(Rml::BoxArea::Border);
    const Rml::Vector2f size = element->GetBox().GetSize(Rml::BoxArea::Border);
    const UI::Mobile::TouchTarget::Box box{true, offset.x, offset.y, offset.x + size.x, offset.y + size.y};
    for (const UI::Mobile::TouchTarget::Point& probe : UI::Mobile::TouchTarget::Probes(box))
    {
        if (IsUnderWindowAtRest(context, controls, Rml::Vector2f(probe.x, probe.y)))
            return true;
    }
    return false;
}

// Whether an element of the controls shows whatever covers it while a panel is open: the panels, and the
// skill buttons the picker sets (lit over its dimmed screen).
bool ShowsOverWindows(Rml::Element* element, bool picking)
{
    const std::string_view id(element->GetId());
    if (std::find(std::begin(PanelElements), std::end(PanelElements), id) != std::end(PanelElements))
        return true;
    return picking && element->IsClassSet("tc-skill");
}

void MarkControlsUnderWindows(Rml::ElementDocument* document, bool picking)
{
    Rml::Context* context = RmlUiRuntime::Instance().GetContext();
    if (context == nullptr)
        return;
    const bool anyWindow = AnyWindowAboveRest(context, document);
    for (int index = 0; index < document->GetNumChildren(); ++index)
    {
        Rml::Element* element = document->GetChild(index);
        // Not shown at all (display: none), it is not looked under.
        const bool displayed = element->GetComputedValues().display() != Rml::Style::Display::None;
        const bool hidden = anyWindow && displayed && !ShowsOverWindows(element, picking) &&
                            IsElementUnderWindow(context, document, element);
        element->SetClass(UnderWindowClass, hidden);
    }
}

void ClearControlsUnderWindows(Rml::ElementDocument* document)
{
    for (int index = 0; index < document->GetNumChildren(); ++index)
        document->GetChild(index)->SetClass(UnderWindowClass, false);
}

// While a panel lifts the controls over every window (SyncDepth), the controls a window hid stay hidden:
// Attack and the buttons beside it do not show over the inventory under the Social panel. With no window
// open nothing is hidden.
void SyncUnderWindow(Rml::ElementDocument* document, bool panelOpen, bool picking)
{
    if (!panelOpen)
    {
        if (!g_underWindow.marked)
            return;
        ClearControlsUnderWindows(document);
        g_underWindow.marked = false;
        return;
    }
    const double now = Now();
    const bool same = g_underWindow.document == document && g_underWindow.picking == picking;
    if (g_underWindow.marked && same && now - g_underWindow.at < UnderWindowCheckSeconds)
        return;
    g_underWindow.marked = true;
    g_underWindow.at = now;
    g_underWindow.document = document;
    g_underWindow.picking = picking;
    MarkControlsUnderWindows(document, picking);
}

// Whether a control is laid out as the last frame left it, by its element's own flags: no box is read.
bool IsControlLaidOut(Rml::ElementDocument* document, int control)
{
    Rml::Element* element = FindElement(document, ControlElement(control));
    return element != nullptr && IsLaidOut(element);
}

constexpr std::array<int, 4> PotionControls{KeyButtonControl("tc_potion_q"), KeyButtonControl("tc_potion_w"),
                                            KeyButtonControl("tc_potion_e"), KeyButtonControl("tc_potion_r")};
constexpr int HeroFrameControl = KeyButtonControl("tc_hero");
static_assert(std::ranges::none_of(PotionControls, [](int control) { return control < 0; }) && HeroFrameControl >= 0);

// The potion buttons laid out, a bit each in PotionControls' order.
unsigned PotionsShown(Rml::ElementDocument* document)
{
    unsigned shown = 0;
    for (size_t potion = 0; potion < PotionControls.size(); ++potion)
    {
        if (IsControlLaidOut(document, PotionControls[potion]))
            shown |= 1u << potion;
    }
    return shown;
}

// The hero frame's width in whole pixels, 0 while it is not laid out: its box as the last frame laid it
// out (no layout is asked for).
int HeroWidth(Rml::ElementDocument* document)
{
    Rml::Element* element = FindElement(document, ControlElement(HeroFrameControl));
    if (element == nullptr || !IsLaidOut(element))
        return 0;
    return static_cast<int>(std::lround(element->GetBox().GetSize(Rml::BoxArea::Border).x));
}

// Round 34: the spare potion buttons E and R stand above Q and W where that row fits under the hero frame, with
// four units clear, else beside them (UI/Mobile/PotionKind.h, SpareRowFitsAbove): read off the boxes the last
// frame laid out, so a change of the Button size or the screen moves them a frame later. Only where fingers drive
// the phone's HUD, the one place the spare row shows (touch_controls.rcss).
void SyncSparePotions(Rml::ElementDocument* document, ControlsModel& model)
{
    if (!model.fingers || !UI::Mobile::ReplacesPcHud())
        return;
    const ControlBox hero = BoxOf(document, "tc_hero");
    const ControlBox q = BoxOf(document, "tc_potion_q");
    if (!hero.shown || !q.shown)
        return;
    constexpr float ClearUnits = 4.f;
    const float unit = UI::Mobile::TouchUnit::Pixels();
    const bool fits =
        UI::Mobile::SpareRowFitsAbove(hero.bottom, q.top, unit, UI::Mobile::TouchUnit::GetPercent(), ClearUnits * unit);
    SetField(model.potionsBeside, !fits, "potions_beside");
}

// Whether this frame measures the boxes (MeasureBoxesNow): every frame while a panel of the controls is
// open, on the frames after a change of the layout or the windows, else four times a second; between
// those a finger or the pad's A reads them fresh (EnsureBoxes). The quick equip chip showing, hiding or
// taking another offer, a potion button showing or hiding, the hero frame's width and a switch between
// fingers and the pad count as a change of the layout: the party's cards, the chat and the system messages
// move off them on the same frame (FollowNeighbours, which with fingers runs every frame anyway).
bool IsMeasureDue(Rml::ElementDocument* document, const ControlsModel& model)
{
    g_measure.lazy = !model.menuOpen && !model.pickerOpen && !model.socialOpen;
    const Rml::Vector2f screen = document->GetBox().GetSize(Rml::BoxArea::Border);
    const int skillSlots = ActiveSlots();
    // The chip's own element: besides offer_shown, the bind hint, the picker, the map and the pad's
    // layout hide it (touch_controls.rcss).
    const bool offerShown = IsControlLaidOut(document, OfferControl);
    // Another offer while the chip stays shown; the text is copied only when it changed.
    const bool offerTextChanged = model.offerText != g_measure.offerText;
    if (offerTextChanged)
        g_measure.offerText = model.offerText;
    const unsigned potionsShown = PotionsShown(document);
    const int heroWidth = HeroWidth(document);
    const bool layoutChanged = model.quickOpen != g_measure.quickOpen || screen.x != g_measure.screenWidth ||
                               screen.y != g_measure.screenHeight || skillSlots != g_measure.skillSlots ||
                               offerShown != g_measure.offerShown || (offerShown && offerTextChanged) ||
                               potionsShown != g_measure.potionsShown || heroWidth != g_measure.heroWidth ||
                               model.fingers != g_measure.fingers || model.potionsBeside != g_measure.potionsBeside ||
                               g_windowsChanged;
    g_measure.quickOpen = model.quickOpen;
    g_measure.screenWidth = screen.x;
    g_measure.screenHeight = screen.y;
    g_measure.skillSlots = skillSlots;
    g_measure.offerShown = offerShown;
    g_measure.potionsShown = potionsShown;
    g_measure.heroWidth = heroWidth;
    g_measure.fingers = model.fingers;
    g_measure.potionsBeside = model.potionsBeside;
    if (layoutChanged)
        g_measure.eagerFrames = EagerFramesAfterChange;
    const bool eager = g_measure.eagerFrames > 0;
    if (eager)
        --g_measure.eagerFrames;
    return !g_measure.lazy || eager || Now() - g_measure.at >= LazyMeasureSeconds;
}

// The panels open last frame. One opening now has its text walked again for faces to warm (the chat's
// letters into a name card's size before a name comes in): its lists fill in as it opens.
struct PanelsOpen
{
    bool menu = false;
    bool picker = false;
    bool social = false;
};
PanelsOpen g_panelsOpen;

void WarmOpenedPanels(Rml::ElementDocument* document, const ControlsModel& model)
{
    if (model.menuOpen && !g_panelsOpen.menu)
        UI::RmlBridge::RewalkFontFacesOf(document, "menu opened");
    if (model.pickerOpen && !g_panelsOpen.picker)
        UI::RmlBridge::RewalkFontFacesOf(document, "skill picker opened");
    if (model.socialOpen && !g_panelsOpen.social)
        UI::RmlBridge::RewalkFontFacesOf(document, "Social panel opened");
    g_panelsOpen = PanelsOpen{model.menuOpen, model.pickerOpen, model.socialOpen};
}

void Hide()
{
    ForgetCoveringWindows();
    if (!g_shown)
        return;
    g_shown = false;
    GameLogic::Touch::SetControlsShown(false);
    // A finger or the pad's stick still pushing waits to be let go: the walk does not go on through a
    // map change, a death or a window over the world.
    GameLogic::Touch::PauseSteering();
    g_follow.Drop();
    ControlsModel& model = g_View.GetModel();
    ClosePicker(model);
    CloseSocial(model);
    UI::Mobile::Social::Cancel();
    SetField(model.menuOpen, false, "menu_open");
    SetField(model.menuFocus, -1, "menu_focus");
    SetField(model.stickActive, false, "stick_active");
    SetField(model.knobX, 0.f, "knob_x");
    SetField(model.knobY, 0.f, "knob_y");
    g_boxes.fill(ControlBox{});
    g_measure = {};
    g_panelsOpen = {};
    UI::Mobile::PhoneHudLayout::Release();
    UI::RmlBridge::SyncDocumentVisibility(g_View.Document(), false);
}
} // namespace

namespace UI::HUD::TouchControls
{
void ShowSocialPanel()
{
    OpenSocialPanel();
}

void Update()
{
    // An NPC's click Attack started goes on a step a frame, however the controls went (round 34).
    UI::HUD::TouchTalk::Update(Core::Platform::GameWindow());
    // The MU Helper's stand-down for the action buttons runs out a second after they stop, however
    // the controls went (UpdateActions() renews it while they act).
    GameLogic::Touch::HoldHelperForButtons(false);
    ReleaseChargeLetGo();
    if (!UI::Mobile::ShowsControls())
    {
        SayNewSkills(false);
        // The PK switch belongs to these controls: with them gone (a mouse or a pad took over) a click
        // on a player must not attack them unasked.
        GameLogic::Touch::SetForceAttack(false);
        Hide();
        return;
    }

    const bool inWorld = SceneFlag == MAIN_SCENE && LoadingWorld < 30 && Hero != nullptr;
    if (!inWorld)
    {
        SayNewSkills(false);
        Hide();
        GameLogic::Touch::Reset();
        UI::Mobile::Social::Cancel();
        ForgetFingers();
        ForgetPad();
        g_binding = SkillBinding{};
        return;
    }
    if (!g_View.Ensure())
    {
        ForgetCoveringWindows();
        return;
    }

    Touch::SetHitTest(&HitTest);
    Touch::SetSlideQuery(&SlidesBetween);
    Rml::ElementDocument* document = g_View.Document();
    if (document == nullptr)
    {
        ForgetCoveringWindows();
        return;
    }
    // Sized for fingers on this screen before it is first laid out, and as the screen changes.
    UI::Mobile::TouchUnit::Apply(document);
    // Shown again after a theme switch rebuilt the document, too.
    if (!g_shown || !document->IsVisible())
    {
        g_shown = true;
        ForgetFingers();
        document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        // Two fingers zoom, and a phone has no F10 to lift the zoom lock (kept on a computer against
        // a stray wheel).
        if (CameraManager::Instance().IsZoomLocked())
            CameraManager::Instance().ToggleZoomLock();
    }

    GameLogic::Touch::SetControlsShown(true);
    ControlsModel& model = g_View.GetModel();
    g_upperSet = ChooseUpperSet();
    SyncSkillPageLabel(model);
    SayNewSkills(true);
    // The pad's pointer aims only while it plays the pointer (a window open); in the world the right
    // stick picks the target instead (UI/HUD/GamepadControls).
    const bool padInUse = UI::Mobile::IsGamepadInUse();
    GameLogic::Touch::SetPointerAims(padInUse && UI::HUD::GamepadControls::PlaysPointer());
    GameLogic::Touch::SetPadPlaysWorld(padInUse && !UI::HUD::GamepadControls::PlaysPointer());
    // A player the pointer or a tap went for stays the attack button's target.
    GameLogic::Touch::TrackAim();
    RestPointerUnderNewWindow();
    RestPointerAfterDialog();
    SyncLabels(model);
    SyncPotionKeys(model);
    SyncDevices(model);
    SyncSkills(model);
    UpdateBinding(model);
    const bool steering = GameLogic::Touch::IsSteering();
    // A walk the stick starts takes over from a tapped action, and one tapped while it walked (a
    // monster out of reach) is not walked to once the stick is let go. Fingers let go of by the page
    // (background, a turn of the phone) leave nothing owed either.
    const std::uint32_t touchResets = Touch::Resets();
    if (steering != g_wasSteering || touchResets != g_touchResetsSeen)
        g_follow.Drop();
    g_touchResetsSeen = touchResets;
    g_wasSteering = steering;
    // The buttons before the stick: a cast that stands the character holds this frame's walk off.
    if (model.pickerOpen)
        UpdatePicker(model);
    else if (model.socialOpen)
        UpdateSocial(model);
    else
        UpdateButtons(model);
    UpdateStick(model);
    // Zen the hero walks over is taken where it lies (Options -> Gameplay); not while a panel of these
    // controls or the pad's pointer is busy over a window.
    if (!model.menuOpen && !model.pickerOpen && !model.socialOpen &&
        !(padInUse && UI::HUD::GamepadControls::PlaysPointer()))
        GameLogic::Touch::TakeZenUnderfoot();
    // A walk to a player for an action of the Social panel; the stick takes over from it.
    UI::Mobile::Social::Update(GameLogic::Touch::IsSteering());
    SyncDepth(document, model.menuOpen || model.pickerOpen || model.socialOpen);
    SyncUnderWindow(document, model.menuOpen || model.pickerOpen || model.socialOpen, model.pickerOpen);
    WarmOpenedPanels(document, model);
    UI::Mobile::HeroFrame::Sync(model.hero, [](const char* field) { g_View.MarkDirty(field); });
    SyncSparePotions(document, model);
    const bool due = IsMeasureDue(document, model);

    // The pad lights the PC's pad row too: X held shows before the skill animates.
    SyncPressed(document, (model.fingers && UI::Mobile::ReplacesPcHud()) || padInUse, due);
    HintHoldOnce();
    HintDoubleTapOnce();
    // The boxes the next fingers are tested against: where this frame lays the controls out.
    if (due)
        MeasureBoxesNow();
    else
        g_measure.stale = true;
    if (model.pickerOpen)
        MeasurePickerPage(document);
    if (model.socialOpen)
        FitSocialPlayers(document);
    // With fingers the phone's HUD pieces follow every frame, as before round 29: the party's cards, the
    // buffs' lane, the notice board and the chat input change size on their own (a buff wrapping to a
    // second row, a member joining, a wider notice) and must not overlap the buffs or the controls for a
    // quarter second. The controls' own boxes stay lazy: they move only on a change IsMeasureDue sees.
    if (due || model.fingers)
        FollowNeighbours(document);
}

std::uint32_t TakeMeasureCount()
{
    const std::uint32_t count = g_measure.count;
    g_measure.count = 0;
    return count;
}

void SetPadAlt(bool skills, bool potions)
{
    g_padAlt = skills;
    g_padPotionAlt = potions;
}

void SetPadThird(bool skills)
{
    g_padThird = skills;
}

void SetPadHeld(PadButton button, bool held)
{
    HoldForPad(PadControl(button, held), held);
}

int ControlAt(float x, float y)
{
    const int control = HitTest(x, y);
    return control == StickControl ? Touch::NoControl : control;
}

void SetControlHeld(int control, bool held)
{
    HoldForPad(control, held);
}

int SkillButtonsInPlay()
{
    return ActiveSlots();
}

void ReleasePad()
{
    g_pad.held.fill(false);
}

bool IsMenuOpen()
{
    const ControlsModel& model = g_View.GetModel();
    return g_shown && (model.menuOpen || model.pickerOpen || model.socialOpen);
}

void CloseMenu()
{
    ControlsModel& model = g_View.GetModel();
    SetField(model.menuOpen, false, "menu_open");
    SetField(model.menuFocus, -1, "menu_focus");
    ClosePicker(model);
    CloseSocial(model);
}

void MoveMenuFocus(int dx, int dy)
{
    if (!IsMenuOpen())
        return;
    ControlsModel& model = g_View.GetModel();
    if (model.pickerOpen)
    {
        MovePickerFocus(model, dx, dy);
        return;
    }
    if (model.socialOpen)
    {
        MoveSocialFocus(model, dx, dy);
        return;
    }
    // The first item lights as the menu opens, without a click of its own: the menu's was heard.
    const bool first = model.menuFocus < 0;
    const int focus = first ? 0 : NextMenuItem(model.menuFocus, dx, dy);
    if (focus == model.menuFocus)
        return;
    if (!first)
        PlayBuffer(SOUND_CLICK01);
    SetField(model.menuFocus, focus, "menu_focus");
}

void ActivateMenuFocus()
{
    if (!IsMenuOpen())
        return;
    if (g_View.GetModel().pickerOpen)
    {
        if (g_picker.focus >= 0 && g_picker.focus < ControlCount)
            ++g_pad.presses[g_picker.focus];
        return;
    }
    if (g_View.GetModel().socialOpen)
    {
        if (g_social.focus >= 0 && g_social.focus < ControlCount)
            ++g_pad.presses[g_social.focus];
        return;
    }
    const int focus = g_View.GetModel().menuFocus;
    if (focus >= 0 && focus < MenuItemCount)
        ++g_pad.presses[FirstMenuItemControl + focus];
}

bool OfferNewSkill(int skillIndex, int skillType)
{
    if (!UI::Mobile::ShowsControls())
        return false;
    g_newSkills.push_back({skillIndex, skillType});
    return true;
}

bool OpenSkillPicker()
{
    if (!g_shown)
        return false;
    OpenPickerOnFreeButton();
    return true;
}

void PressBack()
{
    if (!g_shown)
        Touch::TapKey(VK_ESCAPE);
    else if (IsMenuOpen())
        CloseMenu();
    else
        Back();
}

void RestPointerOnLift()
{
    g_restOnLift = true;
}
} // namespace UI::HUD::TouchControls
