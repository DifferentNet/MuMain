#pragma once

// Mouse picking: each frame this resolves what the cursor is over (monster,
// player, NPC, item, operable object) and updates the Selected* globals that
// the rest of the client reads. Extracted from ZzzInterface.cpp.
namespace Input::Selection
{
    void SelectObjects();

    // A finger's tap on the world that the pick found nothing under goes to the monster, player, NPC
    // or drop just beside it, as the pick's order has them (round 34, T7; GameLogic/Touch/TapSnap).
    // The mouse and the pad pick as before. Call once a frame, after the windows had the click and
    // before MoveHero() takes it.
    void ApplyFingerTapSnap();
}
