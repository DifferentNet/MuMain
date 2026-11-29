// The finger that plays the mouse (TouchInput.h): a tap clicks, a long press clicks the right button,
// a moving finger drags with the left button held, and a second finger turns the pair into a pinch
// that turns the mouse wheel. A finger moving over a scrollable list of the UI scrolls it instead, as
// on a phone (Core::Input::BeginUiTouchScroll()): a flick glides on, and a tap on a gliding list only
// stops it.
#pragma once

#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_touch.h>

#include <cstdint>
#include <optional>

struct SDL_Window;

namespace Core::Input::Touch::Pointer
{
// A finger that landed on no control, at a window pixel. A second finger pinches with the first
// (Gesture::OnLanding()); one landing while another gesture is under way is ignored.
void Down(SDL_FingerID finger, float x, float y, SDL_Window* window);
void Move(SDL_FingerID finger, float x, float y, SDL_Window* window);
// `cancelled`: the system took the finger away (a gesture of the browser's): no click, no drop.
void Up(SDL_FingerID finger, float x, float y, bool cancelled, SDL_Window* window);

// Once a pass of the main loop, before its events: a drag's pointer catches up with the finger, and
// a finger held still long enough turns into the right button, unless the mouse carries an item.
void Tick(SDL_Window* window, bool carryingItem, bool overWorld = false);

// Releases the buttons the finger holds and forgets the gesture.
void Reset(SDL_Window* window);

// Takes the pointer a lifted finger left behind off the window, so nothing shows a hover for it: a
// window opening where the last tap was shows no tooltip of its own. False while a finger still plays
// the mouse: call again once it lifts. A pointer the mouse or the pad pressed with since is theirs and
// stays.
bool Rest(SDL_Window* window);

// The mouse or the pad's pointer pressed a button: the pointer is no longer where a finger left it,
// and the buttons are no longer a finger's (LastLeftPress()).
void ForgetFinger();

// A finger landed on the window (on the game or on a touch control).
void FingerLanded();
// Whether a finger landed after the last press of the mouse or the pad: the game draws no pointer
// then (RenderCursor), since on a phone it would only stand where the last tap was. True before
// anything pressed, so a phone shows none from the start.
[[nodiscard]] bool FingerHasPointer();

[[nodiscard]] bool IsButtonHeld(int sdlButton);

// Where the finger is that, lifted now, would tap (a left click there): one that landed and has not
// moved off, been held long or stopped a gliding list since. Window pixels.
[[nodiscard]] std::optional<SDL_FPoint> TapPoint();

// How the last press of the left button came: a window that takes a mouse's click at once can ask a
// finger to tap twice, or let a finger's drag that only scrolled the view do nothing.
enum class LeftPress : std::uint8_t
{
    // The mouse or the pad pressed it last, or no finger has.
    NotFinger,
    // A finger tapped: pressed and let go where it lifted.
    Tap,
    // A finger moved off where it landed: pressed there, let go where it lifts.
    Drag,
};
[[nodiscard]] LeftPress LastLeftPress();
// The last left press was a tap that came soon after another tap close to it (a double tap): its
// press and release carry two clicks.
[[nodiscard]] bool LastTapIsDouble();

// How far the finger playing the mouse is from where it landed, in window pixels: which way a drag
// set off when it began.
[[nodiscard]] SDL_FPoint MoveFromLanding();

// A left click a touch control makes in a finger's stead (Attack talking to an NPC, UI/HUD/TouchTalk),
// a step a frame, so the game reads the moved pointer before the button: Point puts the pointer at a
// window pixel, Press and Release push the left button there as a finger's tap (LastLeftPress() says
// Tap), and Leave takes the pointer off the window again. Point and Press do nothing and say false while
// a finger plays the mouse (a gesture under way or a button held: the click would break it); Leave then
// leaves the pointer to that finger. Release always lets go: its press went out.
enum class ControlClick : std::uint8_t
{
    Point,
    Press,
    Release,
    Leave,
};
bool ClickForControl(SDL_Window* window, ControlClick step, float x, float y);
} // namespace Core::Input::Touch::Pointer
