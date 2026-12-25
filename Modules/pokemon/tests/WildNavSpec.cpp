#include "systems/WildNav.hpp"

#include <gtest/gtest.h>

namespace
{
    WildNav::Route PlannedRoute()
    {
        WildNav::Route route;
        route.goal = {10.0f, 0.0f, 0.0f};
        WildNav::SetPath(route, {{0.0f, 0.0f, 0.0f}, {5.0f, 0.0f, 5.0f}, {10.0f, 0.0f, 0.0f}});
        return route;
    }
} // namespace

TEST(WildNav, WalksStraightWithoutAPath)
{
    WildNav::Route route;
    const auto heading = WildNav::Follow(route, {0.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 4.0f});

    EXPECT_FLOAT_EQ(heading.waypoint.x, 3.0f);
    EXPECT_FLOAT_EQ(heading.remaining, 5.0f);
    EXPECT_TRUE(route.wanted);
    EXPECT_TRUE(WildNav::NeedsPlan(route));
}

TEST(WildNav, HeadsToTheNextCornerAndMeasuresAlongThePath)
{
    auto route = PlannedRoute();
    const auto heading = WildNav::Follow(route, {0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f});

    EXPECT_FLOAT_EQ(heading.waypoint.z, 5.0f);
    EXPECT_NEAR(heading.remaining, 14.142f, 0.01f);
    EXPECT_FALSE(WildNav::NeedsPlan(route));
}

TEST(WildNav, AdvancesPastAReachedCorner)
{
    auto route = PlannedRoute();
    const auto heading = WildNav::Follow(route, {4.8f, 0.0f, 4.8f}, {10.0f, 0.0f, 0.0f});

    EXPECT_FLOAT_EQ(heading.waypoint.x, 10.0f);
    EXPECT_FLOAT_EQ(heading.waypoint.z, 0.0f);
}

TEST(WildNav, DropsAStalePathWhenTheGoalMoves)
{
    auto route = PlannedRoute();
    const auto heading = WildNav::Follow(route, {0.0f, 0.0f, 0.0f}, {-6.0f, 0.0f, 0.0f});

    EXPECT_FLOAT_EQ(heading.waypoint.x, -6.0f);
    EXPECT_TRUE(WildNav::NeedsPlan(route));
}
