#include "stdafx.h"
#include "Core/Input/KeyState.h"
#include "Input/Selection.h"
#include "Character/CharacterManager.h" // gCharacterManager

// Includes mirror ZzzInterface.cpp, the unit this was extracted from.
#include "Core/Platform/Imm.h"
#include "UI/Core/UIManager.h"
#include "Render/Textures/ZzzOpenglUtil.h"
#include "Render/Models/ZzzBMD.h"
#include "Render/Terrain/ZzzLodTerrain.h"
#include "Engine/Object/ZzzInfomation.h"
#include "Engine/Object/ZzzObject.h"
#include "Engine/Object/ZzzCharacter.h"
#include "Engine/Object/PlayerActionState.h"
#include "Render/Textures/ZzzTexture.h"
#include "Engine/AI/ZzzAI.h"
#include "Engine/Object/ZzzInterface.h"
#include "GameLogic/Combat/ClassAttack.h"
#include "Core/Input/ImeInput.h"
#include "Engine/Object/ZzzInventory.h"
#include "Engine/Object/ZzzOpenData.h"
#include "Render/Effects/ZzzEffect.h"
#include "Scenes/SceneCore.h"
#include "Engine/Pathing/ZzzPath.h"
#include "Audio/DSPlaySound.h"
#include "I18N/All.h"
#include "GameLogic/Events/MatchEvent.h"
#include "GameLogic/Items/PersonalShopTitleImp.h"
#include "GameLogic/Quests/CSQuest.h"
#include "GameLogic/Items/CSItemOption.h"
#include "GameLogic/NPCs/npcBreeder.h"
#include "GameLogic/Pets/GIPetManager.h"
#include "Character/CSParts.h"
#include "UI/HUD/UIMapName.h"	// rozy
#include "GameLogic/Events/Cinematic/CDirection.h"
#include "World/MapInfra/MapManager.h"
#include "GameLogic/Events/Event.h"
#include "UI/Core/WindowSystem.h"
#include "GameLogic/Events/w_CursedTemple.h"
#include "GameLogic/Social/PartyManager.h"
#include "UI/Dialogs/CommonMessageBox.h"
#include "GameLogic/Skills/SummonSystem.h"
#include "GameLogic/Skills/SkillManager.h"
#include "UI/Scaling/UITransform.h"
#include "World/MapInfra/w_MapHeaders.h"
#include "GameLogic/Combat/DuelMgr.h"
#include "GameLogic/Items/ChangeRingManager.h"
#include "UI/HUD/GensRanking.h"
#include "Core/Input/UiInputRouter.h"
#include "Camera/CameraProjection.h"
#include "Camera/CameraState.h"
#include "Core/Input/TouchInput.h"
#include "Core/Input/TouchPointer.h"
#include "GameLogic/Touch/TapSnap.h"
#include "UI/Mobile/TouchUnit.h"

#include <array>
#include <optional>
#include <utility>

// File-scope state still owned by ZzzInterface.cpp (no shared header yet).
extern int SelectedCharacter, SelectedNpc, SelectedItem, SelectedOperate;

#ifdef _EDITOR
// True while the MuEditor UI is open (implemented in MuEditor/Core/MuEditorCore.cpp).
extern "C" bool MuEditor_IsOpen();
#endif
extern int Attacking;

namespace Input::Selection
{
namespace
{
namespace TapSnap = GameLogic::Touch::TapSnap;

// How far beside a monster, player, NPC or drop a finger's tap may land and still pick it, in finger
// units at 100 % (UI::Mobile::TouchUnit::FullPixels()); the touch controls' buttons take a finger 6
// units off (TouchSlopUnits).
constexpr float TapSnapUnits = 8.f;

// What a finger's tap the pick found nothing under goes to instead (RememberTapSnap()); the tap's
// click takes it (ApplyFingerTapSnap()).
enum class SnapKind
{
    None,
    Character,
    Npc,
    Item,
};

struct SnapTarget
{
    SnapKind kind = SnapKind::None;
    int index = -1;
};

SnapTarget g_tapSnap;

// Alive and shown: a character a pick may find.
bool IsPickableCharacter(CHARACTER* c)
{
    OBJECT* o = &c->Object;
    return o->Live && o->Visible && o->Alpha > 0.f && c->Dead == 0 && !g_isCharacterBuff(o, eBuff_CrywolfNPCHide);
}

// The original's tile rule for Lorencia and Devias (only Devias's half ever refuses): a character on
// tile 3 of Devias's first terrain layer is picked only by a hero on tile 3 or 11.
bool CanTalkTo(const OBJECT* o)
{
    if (gMapManager.WorldActive != WD_0LORENCIA && gMapManager.WorldActive != WD_2DEVIAS)
        return true;

    int Index = ((int)o->Position[1] / (int)TERRAIN_SCALE) * 256 + ((int)o->Position[0] / (int)TERRAIN_SCALE);
    if ((gMapManager.WorldActive == WD_0LORENCIA && TerrainMappingLayer1[Index] == 4) ||
        (gMapManager.WorldActive == WD_2DEVIAS && TerrainMappingLayer1[Index] == 3))
    {
        if (TerrainMappingLayer1[Index] != HeroTile && (gMapManager.WorldActive == WD_2DEVIAS && HeroTile != 11))
            return false;
    }
    return true;
}

// The box the window shows a pick box in; false while a corner of it lies behind the camera.
bool WindowBox(const OBB_t& obb, TapSnap::Box& box)
{
    constexpr int CornerCount = 8;
    std::array<TapSnap::Point, CornerCount> corners;
    for (int i = 0; i < CornerCount; ++i)
    {
        vec3_t corner;
        VectorCopy(obb.StartPos, corner);
        if (i & 1)
            VectorAdd(corner, obb.XAxis, corner);
        if (i & 2)
            VectorAdd(corner, obb.YAxis, corner);
        if (i & 4)
            VectorAdd(corner, obb.ZAxis, corner);
        if (!CameraProjection::WorldToWindowPixel(g_Camera, corner, &corners[i].x, &corners[i].y))
            return false;
    }
    box = TapSnap::BoxAround(corners);
    return true;
}

TapSnap::Nearest NearestToTap(SDL_FPoint tap)
{
    const float slop = TapSnapUnits * UI::Mobile::TouchUnit::FullPixels();
    return TapSnap::Nearest({tap.x, tap.y}, slop, static_cast<float>(WindowWidth), static_cast<float>(WindowHeight));
}

// Whether a window, the HUD or a touch control covers a window pixel: what keeps a tap there from the
// world (ApplyFingerTapSnap()'s gate asks the same of the pointer).
bool IsUiAt(TapSnap::Point point)
{
    return Core::Input::IsUiAt(point.x, point.y) || g_pNewUISystem->IsPointOnWindow(point.x, point.y) ||
           Core::Input::Touch::ControlAt(point.x, point.y) != Core::Input::Touch::NoControl;
}

// Whether a box within the tap's reach shows its object to it: the part of it nearest the tap lies on
// the world, not under a window or a HUD control, which would hide the object there.
bool ShowsToTap(const TapSnap::Box& box, SDL_FPoint tap)
{
    return !IsUiAt(TapSnap::NearestPoint(box, {tap.x, tap.y}));
}

// The character of `Kind` SelectCharacter() would pick for a tap beside it rather than on it.
int SnapCharacter(BYTE Kind, SDL_FPoint tap)
{
    TapSnap::Nearest nearest = NearestToTap(tap);
    for (int i = 0; i < CharacterSlotEnd(); i++)
    {
        CHARACTER* c = &CharactersClient[i];
        OBJECT* o = &c->Object;
        if (c == Hero || !IsPickableCharacter(c) || !c->m_bIsSelected || (Kind & o->Kind) != o->Kind)
            continue;

        // The cheap tests first: most characters lie far from the tap.
        TapSnap::Box box;
        if (!WindowBox(o->OBB, box) || !nearest.Reaches(box) || !CanTalkTo(o) || !ShowsToTap(box, tap))
            continue;
        nearest.Offer(i, box);
    }
    return nearest.Key();
}

// The drop SelectItem() would pick for a tap beside it rather than on it.
int SnapItem(SDL_FPoint tap)
{
    TapSnap::Nearest nearest = NearestToTap(tap);
    for (const int i : GroundItemCandidates())
    {
        OBJECT* o = &Items[i].Object;
        TapSnap::Box box;
        if (!o->Live || !o->Visible || !WindowBox(o->OBB, box) || !nearest.Reaches(box) || !ShowsToTap(box, tap))
            continue;
        nearest.Offer(i, box);
    }
    return nearest.Key();
}

// A finger that would tap where the pick found nothing: what the tap goes to instead, in the pick's
// own order (the characters of `firstKind`, then of `secondKind`, NPCs, drops).
void RememberTapSnap(BYTE firstKind, BYTE secondKind)
{
    const std::optional<SDL_FPoint> tap = Core::Input::Touch::TapPoint();
    if (!tap)
        return;

    // In a safe zone a click on a player only walks there (MoveHero() attacks only outside one): the
    // snap leaves players out, so an NPC or a drop beside one still gets it. Monsters keep their place.
    const BYTE leftOut = Hero->SafeZone ? KIND_PLAYER : 0;

    for (const BYTE pickKind : {firstKind, secondKind})
    {
        const auto kind = static_cast<BYTE>(pickKind & ~leftOut);
        if (kind == 0)
            continue;

        const int character = SnapCharacter(kind, *tap);
        if (character != TapSnap::NoKey)
        {
            g_tapSnap = {SnapKind::Character, character};
            return;
        }
    }

    const int npc = SnapCharacter(KIND_NPC, *tap);
    if (npc != TapSnap::NoKey)
    {
        g_tapSnap = {SnapKind::Npc, npc};
        return;
    }

    if (mu::ui::window::CInventoryCtrl::GetPickedItem() != NULL)
        return;
    const int item = SnapItem(*tap);
    if (item != TapSnap::NoKey)
        g_tapSnap = {SnapKind::Item, item};
}
} // namespace

int SelectItem()
{
    for (const int i : GroundItemCandidates())
    {
        OBJECT* o = &Items[i].Object;
        if (o->Live && o->Visible)
        {
            o->LightEnable = true;
            Vector(0.2f, 0.2f, 0.2f, o->Light);
        }
    }
    float Luminosity = 1.5f;

    for (const int i : GroundItemCandidates())
    {
        OBJECT* o = &Items[i].Object;
        if (o->Live && o->Visible)
        {
            if (CollisionDetectLineToOBB(MousePosition, MouseTarget, o->OBB))
            {
                {
                    o->LightEnable = false;
                    Vector(Luminosity, Luminosity, Luminosity, o->Light);
                    return i;
                }
            }
        }
    }
    return -1;
}

int SelectCharacter(BYTE Kind)
{
    bool Main = true;
    if (SceneFlag == CHARACTER_SCENE)
        Main = false;

    for (int i = 0; i < CharacterSlotEnd(); i++)
    {
        CHARACTER* c = &CharactersClient[i];
        OBJECT* o = &c->Object;
        if ((Kind & o->Kind) == o->Kind && o->Live && o->Visible && o->Alpha > 0.f)
        {
            o->LightEnable = true;
            switch (c->Level)
            {
            case 0:Vector(0.2f, 0.2f, 0.2f, o->Light); break;
            case 1:Vector(-0.4f, -0.4f, -0.4f, o->Light); break;
            case 2:Vector(0.2f, -0.6f, -0.6f, o->Light); break;
            case 3:Vector(1.5f, 1.5f, 1.5f, o->Light); break;
            case 4:Vector(0.3f, 0.2f, -0.5f, o->Light); break;
            }
            if (c->PK >= PVP_MURDERER2)
            {
                Vector(-0.4f, -0.4f, -0.4f, o->Light);
            }
        }
    }
    vec3_t Light;
    Vector(0.8f, 0.8f, 0.8f, Light);
    int iSelected = -1;
    float fNearestDist = 1000000000000.0f;
    for (int i = 0; i < CharacterSlotEnd(); i++)
    {
        CHARACTER* c = &CharactersClient[i];
        OBJECT* o = &c->Object;

        if (IsPickableCharacter(c))
        {
            if (o->Kind == KIND_PLAYER)		//. bug fixed by soyaviper
            {
                for (int j = 0; j < PartyNumber; ++j)
                {
                    PARTY_t* p = &Party[j];

                    if (p->index != -2) continue;
                    if (p->index > -1) continue;

                    int length = std::max<int>(wcslen(p->Name), std::max<int>(1, wcslen(c->ID)));

                    if (!wcsncmp(p->Name, c->ID, length))
                    {
                        p->index = i;
                        break;
                    }
                }
            }

            if (Main && c == Hero)
            {
                continue;
            }

            if (c->m_bIsSelected == false)
            {
                continue;
            }

            if ((Kind & o->Kind) == o->Kind)
            {
                if (o->Type == MODEL_SMELTING_NPC)
                {
                    o->OBB.StartPos[2] += 300.0f;
                }
                else if (o->Type == MODEL_MAYA_HAND_LEFT || o->Type == MODEL_MAYA_HAND_RIGHT)
                {
                    o->OBB.StartPos[2] += 200.0f;
                }
                else if (o->Type == MODEL_KANTURU2ND_ENTER_NPC)
                {
                    o->OBB.StartPos[0] -= 100.f;
                    o->OBB.StartPos[2] += 100.0f;
                    o->OBB.XAxis[0] += 100.f;
                    o->OBB.ZAxis[2] += 100.f;
                }

                // Character scene uses a generous synthesized box (model OBB is too
                // tight at the steep camera angle). Main scene uses the model OBB.
                OBB_t pickOBB;
                if (!Main)
                    BuildCharacterScenePickOBB(o, pickOBB);
                else
                    pickOBB = o->OBB;

                if (CollisionDetectLineToOBB(MousePosition, MouseTarget, pickOBB))
                {
                    vec3_t vSub;
                    VectorSubtract(o->Position, g_Camera.Position, vSub);

                    float fNewDist = VectorDotProduct(vSub, vSub);

                    if (fNewDist < fNearestDist && CanTalkTo(o))
                    {
                        iSelected = i;
                        fNearestDist = fNewDist;
                    }
                }
            }
        }
    }

    for (int j = 0; j < PartyNumber; ++j)
    {
        PARTY_t* p = &Party[j];

        if (p->index >= 0) continue;

        int length = std::max<int>(wcslen(p->Name), std::max<int>(1, wcslen(Hero->ID)));

        if (!wcsncmp(p->Name, Hero->ID, length))
        {
            p->index = -3;
        }
        else
        {
            p->index = -1;
        }
    }

    return iSelected;
}

int SelectOperate()
{
    for (int i = 0; i < MAX_OPERATES; i++)
    {
        OPERATE* n = &Operates[i];
        OBJECT* o = n->Owner;
        if (n->Live && o->Visible && o->HiddenMesh == -1)
        {
            float* Light = &o->Light[0];
            Vector(0.2f, 0.2f, 0.2f, Light);
        }
    }
    if (IsBattleCastleStart() && gMapManager.WorldActive == WD_30BATTLECASTLE)
        return -1;

    for (int i = 0; i < MAX_OPERATES; i++)
    {
        OPERATE* n = &Operates[i];
        OBJECT* o = n->Owner;
        if (n->Live && o->Visible)
        {
            float* Light = &o->Light[0];
            if (CollisionDetectLineToOBB(MousePosition, MouseTarget, o->OBB))
            {
                Vector(1.5f, 1.5f, 1.5f, Light);
                return i;
            }
        }
    }
    return -1;
}

void SelectObjects()
{
    BYTE CKind_1, CKind_2;

    g_tapSnap = {};

    if (SceneFlag == CHARACTER_SCENE)
    {
        SelectedCharacter = SelectCharacter(KIND_PLAYER);
        SelectedItem = -1;
        SelectedNpc = -1;
        SelectedOperate = -1;
        Attacking = -1;
        return;
    }

    if (g_pOption->IsAutoAttack() && gMapManager.WorldActive != WD_6STADIUM && gMapManager.InChaosCastle() == false)
    {
        if (SelectedCharacter < 0 || SelectedCharacter >= MAX_CHARACTERS_CLIENT + 1)
        {
            SelectedCharacter = -1;
            Attacking = -1;
        }
        else
        {
            CHARACTER* sc = &CharactersClient[SelectedCharacter];

            if (sc->Dead > 0 || sc->Object.Kind != KIND_MONSTER)
            {
                SelectedCharacter = -1;
                Attacking = -1;
            }

            if (Attacking != -1)
            {
                if (MouseLButton || MouseLButtonPush || MouseRButton || MouseRButtonPush || Hero->Dead > 0)
                {
                    SelectedCharacter = -1;
                }
            }
            else
            {
                SelectedCharacter = -1;
            }
        }
    }
    else
    {
        SelectedCharacter = -1;
        Attacking = -1;
    }

    SelectedItem = -1;
    SelectedNpc = -1;
    SelectedOperate = -1;

    const bool mouseOnHud = g_pMainFrame != nullptr && g_pMainFrame->IsMouseOverHud();
    // Core::Input::IsMouseOverUI() added as a 4th gate --
    // none of the other three flags know about RmlUi-rendered content (CSysMenuWin, already
    // reachable from gameplay via the ESC menu, plus any RmlUi-migrated NewUI-tier HUD
    // element). Routes to whichever UI framework is registered as the active input consumer
    // (UiInputRouter.h -- RmlUiRuntime today), so it stays correct regardless of how any
    // individual migrated element's legacy CObject bookkeeping is positioned -- see
    // CalculateFixedAnchorLayout()'s own comment for why "authoritative state, not a shadow rect"
    // matters here.
    if (!MouseOnWindow && !mouseOnHud && !g_pNewUISystem->CheckMouseUse() && !Core::Input::IsMouseOverUI())
    {
        if (Core::Input::IsKeyDown(VK_MENU))
        {
            if (mu::ui::window::CInventoryCtrl::GetPickedItem() == NULL)
                SelectedItem = SelectItem();

            if (SelectedItem == -1)
            {
                SelectedNpc = SelectCharacter(KIND_NPC);
                if (SelectedNpc == -1)
                {
                    SelectedCharacter = SelectCharacter(KIND_MONSTER | KIND_EDIT);
                    if (SelectedCharacter == -1)
                    {
                        SelectedCharacter = SelectCharacter(KIND_PLAYER);
                        if (SelectedCharacter == -1)
                        {
                            SelectedOperate = SelectOperate();
                        }
                    }
                }
            }
            else
            {
                g_pPartyManager->SearchPartyMember();
            }
        }
        else
        {
            CKind_1 = KIND_MONSTER | KIND_EDIT;
            CKind_2 = KIND_PLAYER;

            if (gCharacterManager.GetBaseClass(Hero->Class) == CLASS_ELF || gCharacterManager.GetBaseClass(Hero->Class) == CLASS_WIZARD)
            {
                auto Skill = CharacterAttribute->Skill[Hero->CurrentSkill];

                if (Skill == AT_SKILL_HEALING
                    || Skill == AT_SKILL_HEALING_STR
                    || Skill == AT_SKILL_DEFENSE
                    || Skill == AT_SKILL_DEFENSE_STR
                    || Skill == AT_SKILL_DEFENSE_MASTERY
                    || Skill == AT_SKILL_ATTACK
                    || Skill == AT_SKILL_ATTACK_STR
                    || Skill == AT_SKILL_ATTACK_MASTERY
                    || Skill == AT_SKILL_TELEPORT_ALLY
                    || Skill == AT_SKILL_SOUL_BARRIER
                    || Skill == AT_SKILL_SOUL_BARRIER_STR
                    || Skill == AT_SKILL_SOUL_BARRIER_PROFICIENCY
                    )
                {
                    CKind_1 = KIND_PLAYER;
                    CKind_2 = KIND_MONSTER | KIND_EDIT;
                }
            }

            if (g_pPartyListWindow && g_pPartyListWindow->GetSelectedCharacter() != -1)
            {
                g_pPartyManager->SearchPartyMember();
            }
            else
            {
                if (SelectedCharacter == -1)
                {
                    SelectedCharacter = SelectCharacter(CKind_1);
                }
                if (SelectedCharacter == -1)
                {
                    SelectedCharacter = SelectCharacter(CKind_2);
                    if (SelectedCharacter == -1)
                    {
                        SelectedNpc = SelectCharacter(KIND_NPC);
                        if (SelectedNpc == -1)
                        {
                            if (mu::ui::window::CInventoryCtrl::GetPickedItem() == NULL)
                            {
                                SelectedItem = SelectItem();
                            }
                            if (SelectedItem == -1)
                            {
                                SelectedOperate = SelectOperate();
                            }
                        }
                    }
                }
                else if (Attacking != -1)
                {
                    g_pPartyManager->SearchPartyMember();
                }

                if (SelectedCharacter == -1 && SelectedNpc == -1 && SelectedItem == -1 && SelectedOperate == -1)
                {
                    RememberTapSnap(CKind_1, CKind_2);
                }
            }
        }
    }
    else
    {
        g_pPartyManager->SearchPartyMember();
    }

#ifdef _EDITOR
    // While the editor UI is up it consumes world clicks (painting, placing...).
    // If the "interactable" pick (pose box / chair / lever) stays alive, the game
    // shows the sit-down cursor and reroutes clicks into "walk to that object"
    // instead of normal movement - and because the editor eats those clicks, the
    // state can never be worked off, so it sticks until you relog.
    // Suppress the pick while the editor is open; normal play is unaffected.
    if (MuEditor_IsOpen())
    {
        SelectedOperate = -1;
    }
#endif

    if (SelectedCharacter == -1)
    {
        Attacking = -1;
    }

    if (g_pPartyListWindow)
    {
        g_pPartyListWindow->SetListBGColor();
    }
}

void ApplyFingerTapSnap()
{
    const SnapTarget snap = std::exchange(g_tapSnap, SnapTarget{});
    if (snap.kind == SnapKind::None || !MouseLButtonPush)
        return;

    namespace Finger = Core::Input::Touch::Pointer;
    if (Finger::LastLeftPress() != Finger::LeftPress::Tap)
        return;
    // As MoveHero() takes a click: not one a window has.
    if (MouseOnWindow || g_pNewUISystem->CheckMouseUse() || Core::Input::IsMouseOverUI())
        return;
    if (SelectedCharacter != -1 || SelectedNpc != -1 || SelectedItem != -1 || SelectedOperate != -1)
        return;

    switch (snap.kind)
    {
    case SnapKind::Character:
    case SnapKind::Npc:
        if (!IsPickableCharacter(&CharactersClient[snap.index]))
            return;
        if (snap.kind == SnapKind::Character)
            SelectedCharacter = snap.index;
        else
            SelectedNpc = snap.index;
        return;
    case SnapKind::Item:
        if (Items[snap.index].Object.Live && Items[snap.index].Object.Visible)
            SelectedItem = snap.index;
        return;
    default:
        return;
    }
}
}
