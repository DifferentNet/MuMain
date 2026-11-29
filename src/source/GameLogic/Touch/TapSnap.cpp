#include "GameLogic/Touch/TapSnap.h"

#include <algorithm>
#include <cmath>

namespace GameLogic::Touch::TapSnap
{
namespace
{
bool ReachesWindow(const Box& box, float width, float height)
{
    return box.right >= 0.f && box.left <= width && box.bottom >= 0.f && box.top <= height;
}

float CentreDistance(const Box& box, Point point)
{
    const float centreX = (box.left + box.right) * 0.5f;
    const float centreY = (box.top + box.bottom) * 0.5f;
    return std::hypot(point.x - centreX, point.y - centreY);
}
} // namespace

Box BoxAround(std::span<const Point> points)
{
    if (points.empty())
        return {};

    Box box{points.front().x, points.front().y, points.front().x, points.front().y};
    for (const Point& point : points)
    {
        box.left = std::min(box.left, point.x);
        box.top = std::min(box.top, point.y);
        box.right = std::max(box.right, point.x);
        box.bottom = std::max(box.bottom, point.y);
    }
    return box;
}

float Gap(const Box& box, Point point)
{
    const float dx = std::max({box.left - point.x, 0.f, point.x - box.right});
    const float dy = std::max({box.top - point.y, 0.f, point.y - box.bottom});
    return std::hypot(dx, dy);
}

Point NearestPoint(const Box& box, Point point)
{
    return {std::clamp(point.x, box.left, box.right), std::clamp(point.y, box.top, box.bottom)};
}

Nearest::Nearest(Point tap, float slop, float windowWidth, float windowHeight)
    : m_tap(tap), m_slop(slop), m_windowWidth(windowWidth), m_windowHeight(windowHeight)
{
}

bool Nearest::Reaches(const Box& box) const
{
    return ReachesWindow(box, m_windowWidth, m_windowHeight) && Gap(box, m_tap) <= m_slop;
}

void Nearest::Offer(int key, const Box& box)
{
    if (key == NoKey || !Reaches(box))
        return;

    const float gap = Gap(box, m_tap);
    const float centreDistance = CentreDistance(box, m_tap);
    const bool closer = m_key == NoKey || gap < m_gap || (gap == m_gap && centreDistance < m_centreDistance);
    if (!closer)
        return;

    m_key = key;
    m_gap = gap;
    m_centreDistance = centreDistance;
}
} // namespace GameLogic::Touch::TapSnap
