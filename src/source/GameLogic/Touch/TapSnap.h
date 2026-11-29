// A finger's tap on the world forgives a near miss (round 34, T7). A tap that hits no monster, player,
// NPC or drop goes to the one whose outline on the screen lies nearest it, within a finger's slack: on a
// phone a fingertip covers more than a monster's box, and a tap just beside it walked the hero into the
// pack. The sums only; Input/Selection reads the objects, sees their pick boxes on the window and keeps
// the engine's order of kinds (a monster within the slack beats a nearer player, NPC or drop).
#pragma once

#include <span>

namespace GameLogic::Touch::TapSnap
{
constexpr int NoKey = -1;

// A point on the window, in window pixels.
struct Point
{
    float x = 0.f;
    float y = 0.f;
};

// An upright box on the window, in window pixels.
struct Box
{
    float left = 0.f;
    float top = 0.f;
    float right = 0.f;
    float bottom = 0.f;
};

// The smallest box that holds all `points` (the corners of an object's pick box as the window shows
// them); an empty box at 0, 0 with no points.
[[nodiscard]] Box BoxAround(std::span<const Point> points);

// How far `point` lies outside `box`, in window pixels: 0 on its edge or inside it.
[[nodiscard]] float Gap(const Box& box, Point point);

// The point of `box` nearest `point`: `point` itself inside the box, else the spot on its edge the Gap
// is measured to. A window over that spot hides the object from the tap.
[[nodiscard]] Point NearestPoint(const Box& box, Point point);

// The box a tap goes to, of the boxes offered one by one: the one the tap lies closest to (Gap), within
// `slop` window pixels; of two as close (the tap inside both), the one whose centre is nearer, and of two
// alike the one offered first. A box that does not reach onto the window (0, 0 to its width and height)
// is never chosen: its object is off the screen.
class Nearest
{
public:
    Nearest(Point tap, float slop, float windowWidth, float windowHeight);

    // Whether Offer() may choose the box at all: it reaches onto the window and lies within the slop.
    // A caller can leave a costlier test of its own for these alone.
    [[nodiscard]] bool Reaches(const Box& box) const;

    void Offer(int key, const Box& box);

    // The key of the box chosen so far, NoKey while none lies within the slop.
    [[nodiscard]] int Key() const { return m_key; }

private:
    Point m_tap;
    float m_slop = 0.f;
    float m_windowWidth = 0.f;
    float m_windowHeight = 0.f;
    int m_key = NoKey;
    float m_gap = 0.f;
    float m_centreDistance = 0.f;
};
} // namespace GameLogic::Touch::TapSnap
