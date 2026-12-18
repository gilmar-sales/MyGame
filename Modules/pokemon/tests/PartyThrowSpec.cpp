#include <gtest/gtest.h>
#include "systems/PartyThrow.hpp"

TEST(PartyThrowSpec, ClockwiseFromTopWithNeutralCenter)
{
    PartyThrow shot;
    shot.point({1, 0});
    EXPECT_EQ(shot.slot, -1);
    const glm::vec2 directions[] = {{0,-1}, {1,-.5f}, {1,.5f}, {0,1}, {-1,.5f}, {-1,-.5f}};
    for(int i = 0; i < 6; ++i)
    {
        shot.point(directions[i] * 120.f);
        EXPECT_EQ(shot.slot, i);
        shot.point(-shot.cursor * 12.f);
        EXPECT_EQ(shot.slot, -1);
    }
}

TEST(PartyThrowSpec, FullChargeWaitsForReleaseAndArcEndsAtTarget)
{
    PartyThrow shot;
    shot.phase = PartyThrow::Phase::Charge;
    EXPECT_FLOAT_EQ(shot.range(), 2.f);
    shot.charge(.6f);
    EXPECT_FLOAT_EQ(shot.range(), 9.f);
    shot.charge(3.f);
    EXPECT_FLOAT_EQ(shot.range(), 16.f);
    EXPECT_TRUE(shot.aiming());
    shot.origin = {1, 2, 3};
    shot.landing = {1, 0, 19};
    EXPECT_EQ(shot.position(0), shot.origin);
    EXPECT_GT(shot.position(.5f).y, shot.origin.y);
    EXPECT_EQ(shot.position(1), shot.landing);
}

TEST(PartyThrowSpec, ReleaseUsesLastPalmPositionAndKeepsThePreviewTarget)
{
    PartyThrow shot;
    shot.phase = PartyThrow::Phase::Windup;
    shot.landing = {4, 0, 10};
    shot.origin = {1, 1.5f, 0};
    shot.advanceWindup(.1f, .1f);
    EXPECT_EQ(shot.phase, PartyThrow::Phase::Windup);
    shot.origin = {1.25f, 1.7f, .6f};
    shot.advanceWindup(.14f, .24f);
    EXPECT_EQ(shot.phase, PartyThrow::Phase::Flight);
    EXPECT_EQ(shot.position(shot.progress), shot.origin);
    EXPECT_EQ(shot.position(1.f), glm::vec3(4, 0, 10));
}

TEST(PartyThrowSpec, MissingReleaseClipCannotTrapTheThrow)
{
    PartyThrow shot;
    shot.phase = PartyThrow::Phase::Windup;
    shot.advanceWindup(.5f, 0.f);
    EXPECT_EQ(shot.phase, PartyThrow::Phase::Flight);
}
