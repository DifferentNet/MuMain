#include "stdafx.h"
#include "UI/HUD/TouchTalk.h"

#include "Core/Input/TouchPointer.h"
#include "Core/Input/UiInputRouter.h"
#include "Engine/Object/ZzzCharacter.h"
#include "Engine/Object/ZzzInterface.h"
#include "GameLogic/Touch/TouchActions.h"
#include "Render/Textures/ZzzOpenglUtil.h"
#include "UI/Core/WindowSystem.h"
#include "UI/HUD/MainFrameWindow.h"

#include <SDL3/SDL.h>

namespace UI::HUD::TouchTalk
{
namespace
{
using Core::Input::Touch::Pointer::ClickForControl;
using Core::Input::Touch::Pointer::ControlClick;

// The click a frame at a time, as the pad's (GamepadControls.cpp, FollowNpcClick): the button goes down on the
// frame after the pointer moved, up on the next, and the pointer leaves the window after that.
enum class Step
{
    None,
    Press,
    Release,
    Leave,
};

struct Click
{
    Step step = Step::None;
    int npc = -1;
    // Where the NPC showed, in window pixels.
    float x = 0.f;
    float y = 0.f;
};
Click g_click;

// An NPC whose spot lies under a window is walked up to this near (the world's units, a tile is 100): beside it
// the hero stands at the middle of the screen, where the next tap clicks it.
constexpr float WalkUpDistance = 150.f;

// Whether a drop lies around: searched anew for a press, the pickup's last search for the label.
bool HasDropNear(bool fresh)
{
    return fresh ? GameLogic::Touch::HasDropToPick() : GameLogic::Touch::NearestDropToPick() >= 0;
}

// The pointer is on a window, the HUD's bar, a dialog or the UI's documents (the chat, the party cards): the four
// tests the world's own click uses before it picks a target, as the pad's (GamepadControls.cpp, IsPointerOverUi).
bool PointerOverUi()
{
    return MouseOnWindow || (g_pMainFrame != nullptr && g_pMainFrame->IsMouseOverHud()) ||
           g_pNewUISystem->CheckMouseUse() || Core::Input::IsMouseOverUI();
}
} // namespace

int NpcToTalkTo(bool fresh)
{
    if (Hero == nullptr)
        return -1;
    const int npc = GameLogic::Touch::NearestNpc(NpcReach);
    if (npc < 0)
        return -1;
    // In a safe zone nothing is fought: the foes and drops around are not asked about.
    const bool safeZone = Hero->SafeZone;
    const bool foeNear = !safeZone && GameLogic::Touch::HasFoeNear();
    const bool dropNear = !safeZone && !foeNear && HasDropNear(fresh);
    return Talks(safeZone, foeNear, dropNear, true) ? npc : -1;
}

bool Start(SDL_Window* window, int npc)
{
    float x = 0.f;
    float y = 0.f;
    if (window == nullptr || g_click.step != Step::None || !GameLogic::Touch::NpcOnScreen(npc, x, y) ||
        WindowWidth == 0 || WindowHeight == 0)
        return false;
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    // The camera's window pixels to the SDL window's, as the pad's pointer does (GamepadControls.cpp, TalkToNpc).
    const float windowX = x * static_cast<float>(width) / static_cast<float>(WindowWidth);
    const float windowY = y * static_cast<float>(height) / static_cast<float>(WindowHeight);
    if (windowX < 0.f || windowY < 0.f || windowX >= static_cast<float>(width) || windowY >= static_cast<float>(height))
        return false;
    // A finger on the world (a drag, a long press, a pinch) keeps the pointer: Attack attacks then.
    if (!ClickForControl(window, ControlClick::Point, windowX, windowY))
        return false;
    g_click = Click{Step::Press, npc, windowX, windowY};
    return true;
}

void Update(SDL_Window* window)
{
    if (g_click.step == Step::None)
        return;
    if (window == nullptr)
    {
        g_click = Click{};
        return;
    }
    switch (g_click.step)
    {
    case Step::Press:
        // The NPC shows under a window, the chat or a party card, which would take the click and leave the button a
        // dead "Talk": the hero walks up to the NPC instead, and the next tap talks.
        if (PointerOverUi())
        {
            (void)GameLogic::Touch::WalkUpTo(g_click.npc, WalkUpDistance);
            g_click.step = Step::Leave;
        }
        // A finger took the pointer since: it is that finger's, and nothing is clicked.
        else if (!ClickForControl(window, ControlClick::Press, g_click.x, g_click.y))
            g_click = Click{};
        else
            g_click.step = Step::Release;
        break;
    case Step::Release:
        (void)ClickForControl(window, ControlClick::Release, g_click.x, g_click.y);
        g_click.step = Step::Leave;
        break;
    case Step::Leave:
        (void)ClickForControl(window, ControlClick::Leave, g_click.x, g_click.y);
        g_click = Click{};
        break;
    case Step::None:
        break;
    }
}

bool IsClicking()
{
    return g_click.step != Step::None;
}
} // namespace UI::HUD::TouchTalk
