#include <doctest.h>

#include "GameLogic/Touch/TapSnap.h"

#include <array>

namespace TapSnap = GameLogic::Touch::TapSnap;
using TapSnap::Box;
using TapSnap::Nearest;
using TapSnap::Point;

namespace
{
constexpr float WindowWidth = 874.f;
constexpr float WindowHeight = 402.f;
constexpr float Slop = 8.f;

Nearest TapAt(float x, float y)
{
    return Nearest({x, y}, Slop, WindowWidth, WindowHeight);
}
} // namespace

TEST_CASE("the box around a pick box's corners holds them all [gamelogic][tap-snap]")
{
    const std::array<Point, 4> corners{Point{120.f, 80.f}, Point{100.f, 140.f}, Point{150.f, 95.f},
                                       Point{130.f, 60.f}};
    const Box box = TapSnap::BoxAround(corners);
    CHECK(box.left == doctest::Approx(100.f));
    CHECK(box.top == doctest::Approx(60.f));
    CHECK(box.right == doctest::Approx(150.f));
    CHECK(box.bottom == doctest::Approx(140.f));

    const Box none = TapSnap::BoxAround({});
    CHECK(none.left == 0.f);
    CHECK(none.bottom == 0.f);
}

TEST_CASE("the gap is 0 inside or on the box and the straight distance outside [gamelogic][tap-snap]")
{
    const Box box{100.f, 100.f, 140.f, 160.f};
    CHECK(TapSnap::Gap(box, {120.f, 130.f}) == 0.f);
    CHECK(TapSnap::Gap(box, {100.f, 160.f}) == 0.f);
    // Beside it, above it, off a corner.
    CHECK(TapSnap::Gap(box, {146.f, 130.f}) == doctest::Approx(6.f));
    CHECK(TapSnap::Gap(box, {120.f, 95.f}) == doctest::Approx(5.f));
    CHECK(TapSnap::Gap(box, {143.f, 164.f}) == doctest::Approx(5.f));
}

TEST_CASE("a tap just beside an object goes to it, a tap farther than the slop to none [gamelogic][tap-snap]")
{
    const Box monster{100.f, 100.f, 130.f, 150.f};

    Nearest beside = TapAt(136.f, 120.f);
    beside.Offer(7, monster);
    CHECK(beside.Key() == 7);

    // Right on the edge of the slop still counts.
    Nearest atSlop = TapAt(138.f, 120.f);
    atSlop.Offer(7, monster);
    CHECK(atSlop.Key() == 7);

    Nearest far = TapAt(139.f, 120.f);
    far.Offer(7, monster);
    CHECK(far.Key() == TapSnap::NoKey);

    Nearest nothing = TapAt(120.f, 120.f);
    CHECK(nothing.Key() == TapSnap::NoKey);
}

TEST_CASE("of two objects the tap goes to the one it nearly hit [gamelogic][tap-snap]")
{
    const Box left{100.f, 100.f, 130.f, 150.f};
    const Box right{140.f, 100.f, 170.f, 150.f};

    // 2 pixels off the left one, 6 off the right one: either order.
    Nearest leftFirst = TapAt(132.f, 120.f);
    leftFirst.Offer(1, left);
    leftFirst.Offer(2, right);
    CHECK(leftFirst.Key() == 1);

    Nearest rightFirst = TapAt(132.f, 120.f);
    rightFirst.Offer(2, right);
    rightFirst.Offer(1, left);
    CHECK(rightFirst.Key() == 1);

    Nearest nearerRight = TapAt(137.f, 120.f);
    nearerRight.Offer(1, left);
    nearerRight.Offer(2, right);
    CHECK(nearerRight.Key() == 2);
}

TEST_CASE("inside two boxes the nearer centre wins, alike the first offered [gamelogic][tap-snap]")
{
    // Overlapping outlines (a monster before another): the tap lies in both.
    const Box big{100.f, 100.f, 200.f, 200.f};
    const Box small{140.f, 140.f, 170.f, 170.f};

    // 14 pixels off the big one's centre, 7 off the small one's.
    Nearest overlap = TapAt(160.f, 160.f);
    overlap.Offer(1, big);
    overlap.Offer(2, small);
    CHECK(overlap.Key() == 2);

    Nearest alike = TapAt(150.f, 150.f);
    alike.Offer(3, big);
    alike.Offer(4, big);
    CHECK(alike.Key() == 3);
}

TEST_CASE("an object off the window is never chosen [gamelogic][tap-snap]")
{
    // Past the right edge, though within the slop of a tap at the edge.
    Nearest edge = TapAt(WindowWidth - 1.f, 200.f);
    edge.Offer(1, {WindowWidth + 2.f, 180.f, WindowWidth + 30.f, 220.f});
    CHECK(edge.Key() == TapSnap::NoKey);

    // One that reaches onto the window counts.
    edge.Offer(2, {WindowWidth - 4.f, 180.f, WindowWidth + 30.f, 220.f});
    CHECK(edge.Key() == 2);

    Nearest top = TapAt(300.f, 2.f);
    top.Offer(1, {290.f, -40.f, 320.f, -3.f});
    CHECK(top.Key() == TapSnap::NoKey);
}

TEST_CASE("no slop picks only what the tap is on [gamelogic][tap-snap]")
{
    Nearest exact({120.f, 120.f}, 0.f, WindowWidth, WindowHeight);
    exact.Offer(1, {121.f, 100.f, 150.f, 150.f});
    CHECK(exact.Key() == TapSnap::NoKey);
    exact.Offer(2, {100.f, 100.f, 120.f, 150.f});
    CHECK(exact.Key() == 2);
}

TEST_CASE("the nearest point of a box is the tap inside it and the edge spot outside [gamelogic][tap-snap]")
{
    const Box box{100.f, 100.f, 140.f, 160.f};

    const Point inside = TapSnap::NearestPoint(box, {120.f, 130.f});
    CHECK(inside.x == doctest::Approx(120.f));
    CHECK(inside.y == doctest::Approx(130.f));

    // Beside it: the same height on its right edge.
    const Point beside = TapSnap::NearestPoint(box, {146.f, 130.f});
    CHECK(beside.x == doctest::Approx(140.f));
    CHECK(beside.y == doctest::Approx(130.f));

    // Off a corner: the corner, as far as the gap says.
    const Point corner = TapSnap::NearestPoint(box, {143.f, 164.f});
    CHECK(corner.x == doctest::Approx(140.f));
    CHECK(corner.y == doctest::Approx(160.f));
    CHECK(TapSnap::Gap(box, {143.f, 164.f}) == doctest::Approx(5.f));
}

TEST_CASE("a box reaches the tap within the slop and on the window only [gamelogic][tap-snap]")
{
    const Nearest tap = TapAt(136.f, 120.f);
    CHECK(tap.Reaches({100.f, 100.f, 130.f, 150.f}));
    CHECK(tap.Reaches({100.f, 100.f, 128.f, 150.f}));
    CHECK_FALSE(tap.Reaches({100.f, 100.f, 127.f, 150.f}));

    const Nearest edge = TapAt(WindowWidth - 1.f, 200.f);
    CHECK_FALSE(edge.Reaches({WindowWidth + 2.f, 180.f, WindowWidth + 30.f, 220.f}));
    CHECK(edge.Reaches({WindowWidth - 4.f, 180.f, WindowWidth + 30.f, 220.f}));
}
