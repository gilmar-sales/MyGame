#include <gtest/gtest.h>
#include "components/PartyFollow.hpp"

using PartyFollow::Follow;
using PartyFollow::State;

TEST(PartyFollowSpec, StandsNearAndWalksWhenSlightlyBehind)
{
    State state;
    EXPECT_FLOAT_EQ(fra::Length(Follow(state, {0, 0}, {0, 2.1f}, .1f).heading), 0.f);
    const auto step = Follow(state, {0, 0}, {0, 2.4f}, .1f);
    EXPECT_FLOAT_EQ(step.heading.y, 1.f);
    EXPECT_FALSE(step.sprint);
    // Keeps going until it reaches the wanted distance.
    EXPECT_GT(fra::Length(Follow(state, {0, .3f}, {0, 2.4f}, .1f).heading), 0.f);
    EXPECT_FLOAT_EQ(fra::Length(Follow(state, {0, .5f}, {0, 2.4f}, .1f).heading), 0.f);
}

TEST(PartyFollowSpec, RunsFromHalfAMetreBeyondTheWantedDistance)
{
    State state;
    EXPECT_TRUE(Follow(state, {0, 0}, {0, 2.6f}, .1f).sprint);
    EXPECT_TRUE(Follow(state, {0, 0}, {0, 2.4f}, .1f).sprint);
    EXPECT_FALSE(Follow(state, {0, 0}, {0, 2.2f}, .1f).sprint);
}

TEST(PartyFollowSpec, SprintsWhenFarAndTeleportsWhenLost)
{
    State state;
    EXPECT_TRUE(Follow(state, {0, 0}, {0, 8}, .1f).sprint);
    EXPECT_TRUE(Follow(state, {0, 1}, {0, 40}, .1f).teleport);
}

TEST(PartyFollowSpec, TeleportsOnlyWhenItStopsGettingAnywhere)
{
    State state;
    // A leader running at the same speed keeps the gap without counting as stuck.
    for(int i = 0; i < 100; ++i)
        EXPECT_FALSE(Follow(state, {0, i * .7f}, {0, i * .7f + 8}, .1f).teleport);
    bool teleported = false;
    for(int i = 0; i < 30 && !teleported; ++i)
        teleported = Follow(state, {0, 0}, {0, 8}, .1f).teleport;
    EXPECT_TRUE(teleported);
}

TEST(PartyFollowSpec, FollowsTheRouteAroundAWall)
{
    State state;
    // One metre away in a straight line, eight along the route: it runs to the corner.
    const auto step = Follow(state, {0, 0}, {3, 0}, 8.f, .1f);
    EXPECT_FLOAT_EQ(step.heading.x, 1.f);
    EXPECT_TRUE(step.sprint);
}

TEST(PartyFollowSpec, ScrapingAlongAHedgeCountsAsStuck)
{
    State state;
    bool teleported = false;
    for(int i = 0; i < 30 && !teleported; ++i)
        teleported = Follow(state, {i * .04f, 0}, {0, 8}, .1f).teleport;
    EXPECT_TRUE(teleported);
}
