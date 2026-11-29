// Round 34: the touch Attack button talks to an NPC where it has nothing to fight (UI/HUD/TouchControls). In a safe
// zone, or with no foe and no drop around, a finger's tap on Attack clicks the nearest NPC within NpcReach tiles,
// as a mouse's click on it does: the game walks there and talks on arrival. The pad's A does the same through its
// own pointer (UI/HUD/GamepadControls.cpp, PlayContextA and TalkToNpc); this is the fingers' copy of that small
// logic, clicking through the fingers' pointer as a tap (Core/Input/TouchPointer.h, ClickForControl). Pick up keeps
// its job.
#pragma once

struct SDL_Window;

namespace UI::HUD::TouchTalk
{
// How far away the NPC may stand, in tiles: the pad's reach (GamepadControls.cpp, NpcReach).
inline constexpr int NpcReach = 6;

// Whether Attack talks rather than fights: an NPC near, and the hero in a safe zone (where nothing is fought), or
// no foe and no drop around.
[[nodiscard]] constexpr bool Talks(bool safeZone, bool foeNear, bool dropNear, bool npcNear)
{
    return npcNear && (safeZone || (!foeNear && !dropNear));
}

// The NPC Attack would talk to as the world is now (an index in CharactersClient), -1 for none. `fresh` looks for
// the drops anew (a press); else the pickup's last search counts (the button's label, a few times a second).
// The caller rules out an open window or dialog.
[[nodiscard]] int NpcToTalkTo(bool fresh);

// Clicks that NPC: the pointer goes onto it now, the left button goes down and up on the next frames (the game
// reads the moved pointer first), then the pointer leaves the window. With a window, the chat or a party card over
// the NPC's spot the hero walks up to it instead, so the next tap clicks it. False with the NPC off the screen or
// while a finger plays the mouse: Attack attacks then, as before.
bool Start(SDL_Window* window, int npc);
// Once a frame: the click's next step.
void Update(SDL_Window* window);
// Whether a click is under way.
[[nodiscard]] bool IsClicking();
} // namespace UI::HUD::TouchTalk
