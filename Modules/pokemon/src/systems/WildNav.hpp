#pragma once

// Navmesh route following for wild Pokémon. Pure (no registry / navigation access): the
// AI system plans the paths serially and the parallel phase only walks them.

#include <Freya/Math/Math.hpp>

#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace WildNav
{
    /// A corner closer than this counts as passed.
    inline constexpr float kCornerRadius = 0.6f;
    /// A goal that moved further than this needs a new path right away.
    inline constexpr float kRepathDistance = 1.0f;
    inline constexpr float kRepathSeconds  = 0.6f;

    struct Route
    {
        /// Destination asked for on the last AI tick; `wanted` is false when it did not move.
        fra::Vec3 goal {};
        bool      wanted = false;

        /// Goal the current path was planned for.
        fra::Vec3              plannedGoal {};
        float                  age = 0.0f;
        bool                   planned = false;
        /// Start, corners and end. Empty when there is no path (walk straight instead).
        std::vector<fra::Vec3> points;
        std::size_t            next = 0;
    };

    /// Where to walk this tick.
    struct Heading
    {
        fra::Vec3 waypoint {};
        /// Effective destination: the goal, or the walkable point closest to it.
        fra::Vec3 end {};
        /// Distance left along the path.
        float remaining = 0.0f;
    };

    [[nodiscard]] inline float FlatDistance(const fra::Vec3 &a, const fra::Vec3 &b)
    {
        const float dx = a.x - b.x;
        const float dz = a.z - b.z;
        return std::sqrt(dx * dx + dz * dz);
    }

    [[nodiscard]] inline bool NeedsPlan(const Route &route)
    {
        return !route.planned || route.age >= kRepathSeconds ||
               FlatDistance(route.goal, route.plannedGoal) > kRepathDistance;
    }

    inline void SetPath(Route &route, std::vector<fra::Vec3> points)
    {
        route.points      = std::move(points);
        route.next        = route.points.size() > 1 ? 1 : 0;
        route.plannedGoal = route.goal;
        route.planned     = true;
        route.age         = 0.0f;
    }

    /// Records the goal and returns the next corner towards it, straight to the goal when the
    /// route has no path for it.
    [[nodiscard]] inline Heading Follow(Route &route, const fra::Vec3 &position,
                                        const fra::Vec3 &goal)
    {
        route.goal   = goal;
        route.wanted = true;

        if(route.points.empty() || FlatDistance(goal, route.plannedGoal) > kRepathDistance)
        {
            return {goal, goal, FlatDistance(position, goal)};
        }

        while(route.next + 1 < route.points.size() &&
              FlatDistance(position, route.points[route.next]) < kCornerRadius)
        {
            ++route.next;
        }

        Heading heading;
        heading.waypoint  = route.points[route.next];
        heading.end       = route.points.back();
        heading.remaining = FlatDistance(position, heading.waypoint);
        for(std::size_t i = route.next + 1; i < route.points.size(); ++i)
        {
            heading.remaining += FlatDistance(route.points[i - 1], route.points[i]);
        }
        return heading;
    }
} // namespace WildNav
